#include "PointCloudExporter.h"

#include "Algo/BinarySearch.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "LeafletMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"
#include "SimFrame.h"
#include "TomatoPlant.h"

static_assert(PLATFORM_LITTLE_ENDIAN, "WritePly writes the host byte order and labels it little-endian");

namespace
{
	/** One leaflet's front triangles in world space (cm), with UVs and normals for interpolation. */
	struct FLeafletSurface
	{
		int32 LeafId = 0;
		const FLeafletMeshData* Mesh = nullptr;
		FTransform Xf;
		TArray<double> CumulativeArea; // cm², one per triangle
		double Area() const { return CumulativeArea.Num() ? CumulativeArea.Last() : 0.0; }
	};

	TArray<FLeafletSurface> LeafletSurfaces(const ATomatoPlant& Plant)
	{
		TArray<FLeafletSurface> Surfaces;
		for (const FLeafletInfo& Info : Plant.Identity->Leaflets)
		{
			const int32 Index = Plant.LeafletIndex(Info.LeafId);
			const FLeafletMeshData* Mesh = Plant.LeafletMesh(Index);
			if (Info.LeafId <= 0 || !Mesh || !Plant.Leaflets.IsValidIndex(Index) || !Plant.Leaflets[Index])
			{
				continue;
			}
			FLeafletSurface& S = Surfaces.AddDefaulted_GetRef();
			S.LeafId = Info.LeafId;
			S.Mesh = Mesh;
			S.Xf = Plant.Leaflets[Index]->GetComponentTransform();
			double Sum = 0.0;
			for (int32 T = 0; T + 2 < Mesh->Triangles.Num(); T += 3)
			{
				const FVector A = S.Xf.TransformPosition(Mesh->Vertices[Mesh->Triangles[T]]);
				const FVector B = S.Xf.TransformPosition(Mesh->Vertices[Mesh->Triangles[T + 1]]);
				const FVector C = S.Xf.TransformPosition(Mesh->Vertices[Mesh->Triangles[T + 2]]);
				Sum += 0.5 * FVector::CrossProduct(B - A, C - A).Size();
				S.CumulativeArea.Add(Sum);
			}
		}
		return Surfaces;
	}

	/** Largest-remainder split of Total over Weights. */
	TArray<int32> Apportion(const TArray<double>& Weights, int32 Total)
	{
		double Sum = 0.0;
		for (double W : Weights)
		{
			Sum += W;
		}
		TArray<int32> Counts;
		Counts.Init(0, Weights.Num());
		if (Sum <= 0.0 || Total <= 0)
		{
			return Counts;
		}
		TArray<TPair<double, int32>> Remainders;
		int32 Given = 0;
		for (int32 I = 0; I < Weights.Num(); ++I)
		{
			const double Exact = Total * Weights[I] / Sum;
			Counts[I] = int32(FMath::FloorToDouble(Exact));
			Given += Counts[I];
			Remainders.Add({Exact - Counts[I], I});
		}
		Remainders.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B)
			{ return A.Key != B.Key ? A.Key > B.Key : A.Value < B.Value; });
		for (int32 K = 0; Given < Total && K < Remainders.Num(); ++K, ++Given)
		{
			++Counts[Remainders[K].Value];
		}
		return Counts;
	}

	int32 LesionAt(const TArray<const FLesionState*>& Lesions, const FVector2D& Uv, const FVector2D& MmPerUv)
	{
		int32 Best = 0;
		double BestDistance = TNumericLimits<double>::Max();
		for (const FLesionState* Lesion : Lesions)
		{
			const double Distance = FVector2D((Uv.X - Lesion->Uv.X) * MmPerUv.X, (Uv.Y - Lesion->Uv.Y) * MmPerUv.Y).Size();
			if (Distance <= Lesion->RadiusMm && Distance < BestDistance)
			{
				Best = Lesion->LesionId;
				BestDistance = Distance;
			}
		}
		return Best;
	}

	template <typename T>
	void Append(TArray<uint8>& Bytes, T Value)
	{
		const int32 At = Bytes.AddUninitialized(sizeof(T));
		FMemory::Memcpy(Bytes.GetData() + At, &Value, sizeof(T));
	}
}

TArray<FCloudPoint> FPointCloudExporter::SamplePlant(const ATomatoPlant& Plant, int32 NumPoints, int32 Seed, const FDayStateMsg* DayState)
{
	TArray<FCloudPoint> Points;
	if (!Plant.Identity)
	{
		return Points;
	}
	const TArray<FLeafletSurface> Surfaces = LeafletSurfaces(Plant);
	TArray<double> Areas;
	for (const FLeafletSurface& S : Surfaces)
	{
		Areas.Add(S.Area());
	}
	const TArray<int32> Counts = Apportion(Areas, NumPoints);

	TMap<int32, TArray<const FLesionState*>> LesionsByLeaf;
	if (DayState)
	{
		for (const FLesionState& Lesion : DayState->Lesions)
		{
			if (Lesion.IsVisible())
			{
				LesionsByLeaf.FindOrAdd(Lesion.LeafId).Add(&Lesion);
			}
		}
	}

	FRandomStream Random(Seed);
	Points.Reserve(NumPoints);
	for (int32 L = 0; L < Surfaces.Num(); ++L)
	{
		const FLeafletSurface& S = Surfaces[L];
		const FLeafletMeshData& Mesh = *S.Mesh;
		const TArray<const FLesionState*>* Lesions = LesionsByLeaf.Find(S.LeafId);
		for (int32 K = 0; K < Counts[L]; ++K)
		{
			const double Pick = Random.FRand() * S.Area();
			const int32 Tri = FMath::Min(int32(Algo::UpperBound(S.CumulativeArea, Pick)), S.CumulativeArea.Num() - 1);
			const int32 I0 = Mesh.Triangles[3 * Tri], I1 = Mesh.Triangles[3 * Tri + 1], I2 = Mesh.Triangles[3 * Tri + 2];
			// Uniform point in the triangle: barycentric (1 - sqrt(a), sqrt(a) (1 - b), sqrt(a) b).
			const double R = FMath::Sqrt(double(Random.FRand()));
			const double B = Random.FRand();
			const double W0 = 1.0 - R, W1 = R * (1.0 - B), W2 = R * B;
			const FVector Local = W0 * Mesh.Vertices[I0] + W1 * Mesh.Vertices[I1] + W2 * Mesh.Vertices[I2];
			const FVector LocalNormal = (W0 * Mesh.Normals[I0] + W1 * Mesh.Normals[I1] + W2 * Mesh.Normals[I2]).GetSafeNormal();
			const FVector2D Uv = W0 * Mesh.UVs[I0] + W1 * Mesh.UVs[I1] + W2 * Mesh.UVs[I2];

			FCloudPoint& P = Points.AddDefaulted_GetRef();
			P.Position = FVector3f(SimFrame::UnrealToRosPosition(S.Xf.TransformPosition(Local)));
			P.Normal = FVector3f(SimFrame::UnrealToRosDirection(S.Xf.TransformVectorNoScale(LocalNormal)).GetSafeNormal());
			P.Uv = FVector2f(Uv);
			P.PlantId = Plant.Identity->PlantId;
			P.LeafId = S.LeafId;
			P.LesionId = Lesions ? LesionAt(*Lesions, Uv, Mesh.MmPerUv) : 0;
		}
	}
	return Points;
}

bool FPointCloudExporter::WritePly(const FString& Path, const TArray<FCloudPoint>& Points, const TArray<FString>& Comments, FString& OutError)
{
	FString Header = TEXT("ply\nformat binary_little_endian 1.0\n");
	for (const FString& Comment : Comments)
	{
		Header += TEXT("comment ") + Comment.Replace(TEXT("\n"), TEXT(" ")) + TEXT("\n");
	}
	Header += FString::Printf(TEXT("element vertex %d\n"), Points.Num());
	for (const TCHAR* Name : {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("nx"), TEXT("ny"), TEXT("nz"), TEXT("u"), TEXT("v")})
	{
		Header += FString::Printf(TEXT("property float %s\n"), Name);
	}
	for (const TCHAR* Name : {TEXT("plant_id"), TEXT("leaf_id"), TEXT("lesion_id")})
	{
		Header += FString::Printf(TEXT("property int %s\n"), Name);
	}
	Header += TEXT("end_header\n");

	TArray<uint8> Bytes;
	const FTCHARToUTF8 Utf8(*Header);
	Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Bytes.Reserve(Bytes.Num() + Points.Num() * 44);
	for (const FCloudPoint& P : Points)
	{
		for (float F : {P.Position.X, P.Position.Y, P.Position.Z, P.Normal.X, P.Normal.Y, P.Normal.Z, P.Uv.X, P.Uv.Y})
		{
			Append(Bytes, F);
		}
		Append(Bytes, P.PlantId);
		Append(Bytes, P.LeafId);
		Append(Bytes, P.LesionId);
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	if (!FFileHelper::SaveArrayToFile(Bytes, *Path))
	{
		OutError = FString::Printf(TEXT("could not write %s"), *Path);
		return false;
	}
	return true;
}

int32 FPointCloudExporter::ExportDay(UWorld* World, const FString& Dir, const FDayStateMsg& DayState, int32 PointsPerPlant, FString& OutError)
{
	int32 Written = 0;
	if (!World)
	{
		OutError = TEXT("no world");
		return 0;
	}
	for (TActorIterator<ATomatoPlant> It(World); It; ++It)
	{
		const int32 PlantId = It->Identity ? It->Identity->PlantId : 0;
		const TArray<FCloudPoint> Points = SamplePlant(**It, PointsPerPlant, DaySeed(DayState.SimDay, PlantId), &DayState);
		if (Points.IsEmpty())
		{
			continue; // background plants: no leaflet has a leaf id
		}
		const TArray<FString> Comments = {
			TEXT("greenhouse-sim leaflet point cloud (ground truth for re-ID)"),
			TEXT("frame ROS world (x forward along the row, y left, z up), metres; normals of the leaflet's front side"),
			TEXT("u v: leaflet UV (u across, v along, tip at small v); lesion_id 0 = healthy"),
			FString::Printf(TEXT("sim_day %d"), DayState.SimDay),
			FString::Printf(TEXT("plant_id %d"), PlantId),
		};
		if (WritePly(FPaths::Combine(Dir, FileName(DayState.SimDay, PlantId)), Points, Comments, OutError))
		{
			++Written;
		}
	}
	return Written;
}

FString FPointCloudExporter::FileName(int32 SimDay, int32 PlantId)
{
	return FString::Printf(TEXT("day_%02d_plant_%d.ply"), SimDay, PlantId);
}
