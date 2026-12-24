#include "TomatoPlant.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "LeafRegistryLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PlantConfig.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogTomatoPlant, Log, All);

namespace
{
	constexpr int32 GridU = 10; // vertices along the leaflet (petiole to tip)
	constexpr int32 GridV = 6;  // vertices across
	constexpr float GoldenAngleDeg = 137.5f;
	const TCHAR* DefaultStemMesh = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	const TCHAR* DefaultMaterial = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FLinearColor LeafGreen(0.08f, 0.32f, 0.06f);
	const FLinearColor StemGreen(0.18f, 0.35f, 0.10f);

	UMaterialInterface* LoadOrTint(UObject* Outer, const TSoftObjectPtr<UMaterialInterface>& Override, const FLinearColor& Tint)
	{
		if (UMaterialInterface* Material = Override.LoadSynchronous())
		{
			return Material;
		}
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, DefaultMaterial);
		if (!Base)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Base, Outer);
		Instance->SetVectorParameterValue(TEXT("Color"), Tint);
		return Instance;
	}

	double TriangleAreaSum(const TArray<FVector>& Vertices, const TArray<int32>& Triangles)
	{
		double Area = 0.0;
		for (int32 T = 0; T + 2 < Triangles.Num(); T += 3)
		{
			const FVector& A = Vertices[Triangles[T]];
			Area += 0.5 * FVector::CrossProduct(Vertices[Triangles[T + 1]] - A, Vertices[Triangles[T + 2]] - A).Size();
		}
		return Area;
	}
}

ATomatoPlant::ATomatoPlant()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Stem = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Stem"));
	Stem->SetupAttachment(Root);
	Stem->SetMobility(EComponentMobility::Movable); // the root is movable; a static child of it is not allowed

	Identity = CreateDefaultSubobject<UPlantIdentityComponent>(TEXT("Identity"));
}

const UPlantConfig& ATomatoPlant::GetConfig() const
{
	return Config ? *Config : *GetDefault<UPlantConfig>();
}

int32 ATomatoPlant::GetPlantId() const
{
	return Identity ? Identity->PlantId : 0;
}

void ATomatoPlant::SetPlantId(int32 NewPlantId)
{
	Identity->PlantId = FMath::Max(0, NewPlantId);
	RebuildPlant();
}

void ATomatoPlant::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildPlant();
}

void ATomatoPlant::ClearLeaflets()
{
	for (UProceduralMeshComponent* Leaflet : Leaflets)
	{
		if (IsValid(Leaflet))
		{
			Leaflet->DestroyComponent();
		}
	}
	Leaflets.Reset();
	for (UStaticMeshComponent* Rachis : Rachises)
	{
		if (IsValid(Rachis))
		{
			Rachis->DestroyComponent();
		}
	}
	Rachises.Reset();
}

FVector ATomatoPlant::LeafletLocalPoint(const UPlantConfig& InConfig, double U, double V, FVector* OutNormal)
{
	const double Length = InConfig.LeafletLengthMm / 10.0; // cm
	const double Width = InConfig.LeafletWidthMm / 10.0;
	const double Cup = 0.08 * Width;    // edges rise this much above the midrib
	const double Droop = 0.10 * Length; // tip sinks this much
	const double Across = V - 0.5;
	if (OutNormal)
	{
		const double DzDx = -2.0 * Droop * U / Length;
		const double DzDy = 8.0 * Cup * Across / Width;
		*OutNormal = FVector(-DzDx, -DzDy, 1.0).GetSafeNormal();
	}
	return FVector(U * Length, Across * Width, Cup * 4.0 * Across * Across - Droop * U * U);
}

void ATomatoPlant::BuildLeafletGrid(const UPlantConfig& InConfig, TArray<FVector>& OutVertices, TArray<FVector>& OutNormals,
	TArray<FVector2D>& OutUVs, TArray<int32>& OutTriangles)
{
	OutVertices.Reset();
	OutNormals.Reset();
	OutUVs.Reset();
	OutTriangles.Reset();
	for (int32 IU = 0; IU < GridU; ++IU)
	{
		const double U = double(IU) / (GridU - 1);
		for (int32 IV = 0; IV < GridV; ++IV)
		{
			const double V = double(IV) / (GridV - 1);
			FVector Normal;
			OutVertices.Add(LeafletLocalPoint(InConfig, U, V, &Normal));
			OutNormals.Add(Normal);
			OutUVs.Add(FVector2D(U, V));
		}
	}
	auto Index = [](int32 IU, int32 IV) { return IU * GridV + IV; };
	for (int32 IU = 0; IU + 1 < GridU; ++IU)
	{
		for (int32 IV = 0; IV + 1 < GridV; ++IV)
		{
			const int32 A = Index(IU, IV), B = Index(IU, IV + 1), C = Index(IU + 1, IV), D = Index(IU + 1, IV + 1);
			OutTriangles.Append({A, B, C, C, B, D}); // front face (+Z), same winding as the engine's grid helper
		}
	}
}

void ATomatoPlant::RebuildPlant()
{
	ClearLeaflets();
	const UPlantConfig& Cfg = GetConfig();

	// Stem: engine cylinder is 100 cm tall, 100 cm wide, pivot at its center.
	UStaticMesh* StemMesh = Cfg.StemMesh.LoadSynchronous();
	if (!StemMesh)
	{
		StemMesh = LoadObject<UStaticMesh>(nullptr, DefaultStemMesh);
	}
	Stem->SetStaticMesh(StemMesh);
	Stem->SetRelativeLocation(FVector(0, 0, Cfg.PlantHeightCm / 2));
	Stem->SetRelativeScale3D(FVector(Cfg.StemDiameterCm / 100.0, Cfg.StemDiameterCm / 100.0, Cfg.PlantHeightCm / 100.0));
	Stem->SetMaterial(0, LoadOrTint(this, Cfg.StemMaterial, StemGreen));

	TArray<FVector> Vertices, Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;
	BuildLeafletGrid(Cfg, Vertices, Normals, UVs, Triangles);

	// Back face: same vertices and UVs, flipped normals and winding, so the leaflet is visible from below.
	TArray<FVector> BackNormals;
	for (const FVector& N : Normals)
	{
		BackNormals.Add(-N);
	}
	TArray<int32> BackTriangles;
	for (int32 T = 0; T + 2 < Triangles.Num(); T += 3)
	{
		BackTriangles.Append({Triangles[T], Triangles[T + 2], Triangles[T + 1]});
	}

	UMaterialInterface* LeafMaterial = LoadOrTint(this, Cfg.LeafletMaterial, LeafGreen);
	const int32 PlantId = GetPlantId();
	FRandomStream Random(Cfg.RandomSeed * 7919 + PlantId);
	const int32 Count = Cfg.LeafletsPerPlant;

	const int32 PerLeaf = FMath::Max(1, Cfg.LeafletsPerLeaf);
	const int32 NumLeaves = FMath::DivideAndRoundUp(Count, PerLeaf);
	const double StemRadius = Cfg.StemDiameterCm / 2;
	const double RachisDiameterCm = FMath::Max(0.2, Cfg.StemDiameterCm / 3);

	TArray<UPrimitiveComponent*> Created;
	TArray<FString> Names;
	for (int32 LeafIndex = 0; LeafIndex < NumLeaves; ++LeafIndex)
	{
		// Compound leaf: from 25 % to 85 % of the height, golden-angle yaw, rachis drooping a little.
		const double HeightT = NumLeaves > 1 ? double(LeafIndex) / (NumLeaves - 1) : 0.5;
		const double Height = Cfg.PlantHeightCm * (0.25 + 0.60 * HeightT) + Random.FRandRange(-2.f, 2.f);
		const double LeafYaw = LeafIndex * GoldenAngleDeg + Random.FRandRange(-10.f, 10.f);
		const double RachisPitch = -Random.FRandRange(5.f, 20.f);
		const FVector Origin = FRotator(0, LeafYaw, 0).RotateVector(FVector(StemRadius, 0, Height));
		const FVector Along = FRotator(RachisPitch, LeafYaw, 0).Vector();
		const FVector Side = FRotator(0, LeafYaw + 90, 0).Vector();
		const double RachisLength = Cfg.RachisLengthCm;

		UStaticMeshComponent* Rachis = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Plant%02d_Rachis%02d"), PlantId, LeafIndex));
		Rachis->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Rachis->SetMobility(EComponentMobility::Movable);
		Rachis->SetupAttachment(Root);
		Rachis->SetStaticMesh(StemMesh);
		Rachis->SetMaterial(0, Stem->GetMaterial(0));
		Rachis->SetRelativeLocationAndRotation(Origin + Along * (RachisLength / 2), FRotationMatrix::MakeFromZ(Along).Rotator());
		Rachis->SetRelativeScale3D(FVector(RachisDiameterCm / 100.0, RachisDiameterCm / 100.0, RachisLength / 100.0));
		Rachis->RegisterComponent();
		Rachises.Add(Rachis);

		// Leaflets on this leaf: pairs along the rachis, the last one at the tip.
		const int32 OnLeaf = FMath::Min(PerLeaf, Count - LeafIndex * PerLeaf);
		const int32 NumPairs = FMath::DivideAndRoundUp(OnLeaf - 1, 2);
		for (int32 Position = 0; Position < OnLeaf; ++Position)
		{
			const int32 Index = LeafIndex * PerLeaf + Position;
			const bool bTerminal = Position == OnLeaf - 1;
			FVector Base;
			FRotator Rotation;
			if (bTerminal)
			{
				Base = Origin + Along * RachisLength;
				Rotation = FRotator(RachisPitch - Random.FRandRange(5.f, 15.f), LeafYaw + Random.FRandRange(-8.f, 8.f), Random.FRandRange(-10.f, 10.f));
			}
			else
			{
				const double SideSign = (Position % 2 == 0) ? 1.0 : -1.0;
				const double T = RachisLength * double(Position / 2 + 1) / (NumPairs + 1);
				Base = Origin + Along * T + Side * (SideSign * Cfg.PetioleLengthCm);
				Rotation = FRotator(RachisPitch - Random.FRandRange(5.f, 20.f),
					LeafYaw + SideSign * Cfg.LeafletAngleDeg + Random.FRandRange(-8.f, 8.f),
					SideSign * Random.FRandRange(5.f, 20.f));
			}

			const FString Name = FString::Printf(TEXT("Plant%02d_Leaflet%02d"), PlantId, Index);
			UProceduralMeshComponent* Leaflet = NewObject<UProceduralMeshComponent>(this, *Name);
			Leaflet->CreationMethod = EComponentCreationMethod::UserConstructionScript;
			Leaflet->SetupAttachment(Root);
			Leaflet->bUseComplexAsSimpleCollision = true;
			Leaflet->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, {}, {}, true);
			Leaflet->CreateMeshSection(1, Vertices, BackTriangles, BackNormals, UVs, {}, {}, true);
			Leaflet->SetMaterial(0, LeafMaterial);
			Leaflet->SetMaterial(1, LeafMaterial);
			Leaflet->SetCollisionProfileName(TEXT("BlockAll"));
			Leaflet->SetRelativeLocationAndRotation(Base, Rotation);
			Leaflet->RegisterComponent();

			Leaflets.Add(Leaflet);
			Created.Add(Leaflet);
			Names.Add(Name);
		}
	}
	Identity->AssignLeafIds(Created, Names, Count);
}

UPrimitiveComponent* ATomatoPlant::FindLeaflet(int32 LeafId) const
{
	for (const FLeafletInfo& Info : Identity->Leaflets)
	{
		if (Info.LeafId == LeafId)
		{
			return Info.Component;
		}
	}
	return nullptr;
}

bool ATomatoPlant::LeafletWorldPoint(int32 LeafId, const FVector2D& Uv, FVector& OutPoint, FVector* OutNormal) const
{
	const UPrimitiveComponent* Leaflet = FindLeaflet(LeafId);
	if (!Leaflet)
	{
		return false;
	}
	FVector LocalNormal;
	const FVector Local = LeafletLocalPoint(GetConfig(), FMath::Clamp(Uv.X, 0.0, 1.0), FMath::Clamp(Uv.Y, 0.0, 1.0), &LocalNormal);
	const FTransform& Xf = Leaflet->GetComponentTransform();
	OutPoint = Xf.TransformPosition(Local);
	if (OutNormal)
	{
		*OutNormal = Xf.TransformVectorNoScale(LocalNormal).GetSafeNormal();
	}
	return true;
}

FVector2D ATomatoPlant::LeafletSizeMm() const
{
	return FVector2D(GetConfig().LeafletLengthMm, GetConfig().LeafletWidthMm);
}

void ATomatoPlant::DescribeLeaflets(TArray<FLeafRecord>& OutRecords) const
{
	const UPlantConfig& Cfg = GetConfig();
	TArray<FVector> Local, Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;
	BuildLeafletGrid(Cfg, Local, Normals, UVs, Triangles);

	struct FWorldLeaflet
	{
		const FLeafletInfo* Info;
		TArray<FVector> Vertices;
	};
	TArray<FWorldLeaflet> World;
	for (const FLeafletInfo& Info : Identity->Leaflets)
	{
		if (!Info.Component)
		{
			continue;
		}
		FWorldLeaflet& Entry = World.AddDefaulted_GetRef();
		Entry.Info = &Info;
		const FTransform& Xf = Info.Component->GetComponentTransform();
		for (const FVector& P : Local)
		{
			Entry.Vertices.Add(Xf.TransformPosition(P));
		}
	}

	const double NeighbourCm = Cfg.NeighbourDistanceMm / 10.0;
	for (const FWorldLeaflet& Leaf : World)
	{
		FLeafRecord& Record = OutRecords.AddDefaulted_GetRef();
		Record.LeafId = Leaf.Info->LeafId;
		Record.PlantId = GetPlantId();
		Record.Name = Leaf.Info->Name;
		Record.AreaMm2 = TriangleAreaSum(Leaf.Vertices, Triangles) * 100.0; // cm^2 -> mm^2
		Record.MmPerUv = FMath::Sqrt(Record.AreaMm2);
		for (const FWorldLeaflet& Other : World)
		{
			if (&Other == &Leaf)
			{
				continue;
			}
			double MinSq = TNumericLimits<double>::Max();
			for (const FVector& P : Leaf.Vertices)
			{
				for (const FVector& Q : Other.Vertices)
				{
					MinSq = FMath::Min(MinSq, FVector::DistSquared(P, Q));
				}
			}
			if (MinSq <= NeighbourCm * NeighbourCm)
			{
				Record.Neighbours.Add(Other.Info->LeafId);
			}
		}
		Record.Neighbours.Sort();
	}
}

#if WITH_EDITOR
void ATomatoPlant::ExportLeafRegistry()
{
	FString Error;
	int32 Count = 0;
	const FString Path = ULeafRegistryLibrary::DefaultExportPath();
	if (ULeafRegistryLibrary::ExportLeafRegistry(this, Path, Error, Count))
	{
		UE_LOG(LogTomatoPlant, Display, TEXT("Wrote %d leaflets to %s"), Count, *Path);
	}
	else
	{
		UE_LOG(LogTomatoPlant, Error, TEXT("Leaf registry export failed: %s"), *Error);
	}
}
#endif
