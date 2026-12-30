#include "TomatoPlant.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "KismetProceduralMeshLibrary.h"
#include "LeafRegistryLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PlantConfig.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogTomatoPlant, Log, All);

namespace
{
	const TCHAR* CylinderMesh = TEXT("/Engine/BasicShapes/Cylinder.Cylinder"); // 100 cm tall and wide, pivot at the centre
	const TCHAR* SphereMesh = TEXT("/Engine/BasicShapes/Sphere.Sphere");       // 100 cm wide, pivot at the centre
	const TCHAR* DefaultMaterial = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FLinearColor LeafGreen(0.08f, 0.32f, 0.06f);
	const FLinearColor StemGreen(0.16f, 0.30f, 0.08f);
	const FLinearColor StringColor(0.75f, 0.72f, 0.62f);
	// Ripening (linear colour): green, yellow-orange (breaker), orange-red, red. Four stops, so half-ripe fruit is not
	// the olive brown a straight green-to-orange blend gives.
	const FLinearColor FruitGreen(0.14f, 0.36f, 0.05f);
	const FLinearColor FruitBreaker(0.62f, 0.42f, 0.05f);
	const FLinearColor FruitOrange(0.78f, 0.16f, 0.03f);
	const FLinearColor FruitRed(0.55f, 0.03f, 0.02f);
	constexpr int32 TubeSides = 6;
	constexpr int32 RachisSegments = 10;
	constexpr double StringDiameterCm = 0.3;
	constexpr double StemNodeSkip = 1e-3;

	UMaterialInterface* LoadOrTint(UObject* Outer, const TSoftObjectPtr<UMaterialInterface>& Override, const FLinearColor& Tint, bool bTintOverride = false)
	{
		UMaterialInterface* Base = Override.LoadSynchronous();
		if (Base && !bTintOverride)
		{
			return Base;
		}
		if (!Base)
		{
			Base = LoadObject<UMaterialInterface>(nullptr, DefaultMaterial);
		}
		if (!Base)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Base, Outer);
		Instance->SetVectorParameterValue(TEXT("Color"), Tint);
		return Instance;
	}

	FLinearColor RipeColor(double Ripeness)
	{
		const FLinearColor Stops[] = {FruitGreen, FruitBreaker, FruitOrange, FruitRed};
		const double T = FMath::Clamp(Ripeness, 0.0, 1.0) * 3.0;
		const int32 I = FMath::Min(2, int32(T));
		return FMath::Lerp(Stops[I], Stops[I + 1], float(T - I));
	}

	/** Woody parts in one mesh section: open tubes along polylines. */
	struct FTubeMesh
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<int32> Triangles;

		void Add(const TArray<FVector>& Points, const TArray<double>& Radii)
		{
			const int32 N = Points.Num();
			if (N < 2 || Radii.Num() != N)
			{
				return;
			}
			const int32 First = Vertices.Num();
			FVector Normal = FVector::ZeroVector;
			for (int32 K = 0; K < N; ++K)
			{
				const FVector Tangent = (Points[FMath::Min(K + 1, N - 1)] - Points[FMath::Max(K - 1, 0)]).GetSafeNormal();
				if (K == 0)
				{
					Normal = FVector::CrossProduct(Tangent, FMath::Abs(Tangent.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
				}
				else
				{
					Normal = (Normal - Tangent * FVector::DotProduct(Normal, Tangent)).GetSafeNormal(); // parallel transport: no twist
				}
				const FVector Binormal = FVector::CrossProduct(Tangent, Normal);
				for (int32 S = 0; S < TubeSides; ++S)
				{
					const double Angle = 2.0 * UE_DOUBLE_PI * S / TubeSides;
					const FVector Out = Normal * FMath::Cos(Angle) + Binormal * FMath::Sin(Angle);
					Vertices.Add(Points[K] + Out * Radii[K]);
					Normals.Add(Out);
					UVs.Add(FVector2D(double(S) / TubeSides, double(K)));
				}
			}
			for (int32 K = 0; K + 1 < N; ++K)
			{
				for (int32 S = 0; S < TubeSides; ++S)
				{
					const int32 A = First + K * TubeSides + S;
					const int32 B = First + K * TubeSides + (S + 1) % TubeSides;
					const int32 C = A + TubeSides;
					const int32 D = B + TubeSides;
					AddFacing(A, C, B);
					AddFacing(B, C, D);
				}
			}
		}

		/** Adds the triangle wound so its engine face normal, -(B - A) x (C - A), points along the vertex normals. */
		void AddFacing(int32 A, int32 B, int32 C)
		{
			const FVector Face = -FVector::CrossProduct(Vertices[B] - Vertices[A], Vertices[C] - Vertices[A]);
			if (FVector::DotProduct(Face, Normals[A] + Normals[B] + Normals[C]) >= 0.0)
			{
				Triangles.Append({A, B, C});
			}
			else
			{
				Triangles.Append({A, C, B});
			}
		}
	};

	/** A rachis as a polyline from its base (s = 0) to its tip (s = 1). */
	struct FRachis
	{
		TArray<FVector> Points;

		void At(double S, FVector& OutPoint, FVector& OutTangent) const
		{
			const double F = FMath::Clamp(S, 0.0, 1.0) * (Points.Num() - 1);
			const int32 I = FMath::Min(int32(F), Points.Num() - 2);
			OutTangent = (Points[I + 1] - Points[I]).GetSafeNormal();
			OutPoint = FMath::Lerp(Points[I], Points[I + 1], F - I);
		}
	};

	/** Rotation of a leaflet whose midrib points along Dir, with its front facing as close to Up as it can, rolled by RollDeg. */
	FQuat LeafletRotation(const FVector& Dir, const FVector& Up, double RollDeg)
	{
		const FQuat Facing = FRotationMatrix::MakeFromXZ(Dir, Up).ToQuat();
		return FQuat(Dir.GetSafeNormal(), FMath::DegreesToRadians(RollDeg)) * Facing;
	}

	/** The outline with about Points points (tip and base kept), for background leaflets. */
	FLeafletShape CoarseShape(const FLeafletShape& Shape, int32 Points)
	{
		const int32 N = Shape.Outline.Num();
		if (N <= Points)
		{
			return Shape;
		}
		int32 Tip = 0, Base = 0;
		for (int32 I = 1; I < N; ++I)
		{
			Tip = Shape.Outline[I].Y < Shape.Outline[Tip].Y ? I : Tip;
			Base = Shape.Outline[I].Y > Shape.Outline[Base].Y ? I : Base;
		}
		const int32 Step = FMath::DivideAndRoundUp(N, Points);
		FLeafletShape Out = Shape;
		Out.Outline.Reset();
		for (int32 I = 0; I < N; ++I)
		{
			if (I % Step == 0 || I == Tip || I == Base)
			{
				Out.Outline.Add(Shape.Outline[I]);
			}
		}
		return Out;
	}

	/** Leaflets of a background plant that share a material, in actor space. */
	struct FCanopySection
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FColor> Colors;
		TArray<FProcMeshTangent> Tangents;
		TArray<int32> Triangles;

		void Append(const FTransform& Xf, const TArray<FVector>& V, const TArray<FVector>& N, const TArray<FVector2D>& Uv,
			const TArray<FProcMeshTangent>& T, const TArray<int32>& Tri, const FColor& Color)
		{
			const int32 First = Vertices.Num();
			for (int32 I = 0; I < V.Num(); ++I)
			{
				Vertices.Add(Xf.TransformPosition(V[I]));
				Normals.Add(Xf.TransformVectorNoScale(N[I]));
				UVs.Add(Uv[I]);
				Colors.Add(Color);
				FProcMeshTangent Tangent = T.IsValidIndex(I) ? T[I] : FProcMeshTangent();
				Tangent.TangentX = Xf.TransformVectorNoScale(Tangent.TangentX);
				Tangents.Add(Tangent);
			}
			for (const int32 Index : Tri)
			{
				Triangles.Add(First + Index);
			}
		}
	};

	/** Background plants still hide leaflets on screen, so they block the ground-truth (visibility) traces, and
	 * nothing else: no physics, no other queries. */
	void BlockVisibilityOnly(UPrimitiveComponent* Component)
	{
		Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Component->SetCollisionResponseToAllChannels(ECR_Ignore);
		Component->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	UStaticMeshComponent* AddPart(ATomatoPlant* Plant, const FString& Name, UStaticMesh* Mesh, UMaterialInterface* Material,
		const FVector& Location, const FQuat& Rotation, const FVector& Scale)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Plant, *Name, RF_Transient);
		Part->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetupAttachment(Plant->Root);
		Part->SetStaticMesh(Mesh);
		Part->SetMaterial(0, Material);
		// Queries only: anything drawn in front of a leaflet must also block the ground-truth traces.
		Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Part->SetCollisionResponseToAllChannels(ECR_Block);
		if (Plant->bBackground)
		{
			BlockVisibilityOnly(Part);
		}
		Part->SetRelativeTransform(FTransform(Rotation, Location, Scale));
		Part->RegisterComponent();
		Plant->Parts.Add(Part);
		return Part;
	}
}

ATomatoPlant::ATomatoPlant()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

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

void ATomatoPlant::PostLoad()
{
	Super::PostLoad();
	bRebuildOnRegister = !IsTemplate();
}

void ATomatoPlant::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
	bRebuildOnRegister = !IsTemplate();
}

void ATomatoPlant::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (bRebuildOnRegister && GetWorld())
	{
		bRebuildOnRegister = false;
		RebuildPlant();
	}
}

void ATomatoPlant::ClearParts()
{
	// Move the old components out of the way first: the rebuilt ones reuse their names, and a new object must not
	// replace one whose render resources are still being released.
	auto Retire = [](UPrimitiveComponent* Component)
	{
		if (IsValid(Component))
		{
			Component->Rename(nullptr, nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
			Component->DestroyComponent();
		}
	};
	for (UProceduralMeshComponent* Leaflet : Leaflets)
	{
		Retire(Leaflet);
	}
	Leaflets.Reset();
	for (UStaticMeshComponent* Part : Parts)
	{
		Retire(Part);
	}
	Parts.Reset();
	Retire(Canopy);
	Canopy = nullptr;
	Retire(Stem);
	Stem = nullptr;
	Placements.Reset();
	MeshCache.Reset();
	NumLeaves = 0;
	NumFruits = 0;
}

int32 ATomatoPlant::NumOutlines() const
{
	const int32 FromConfig = GetConfig().LeafletOutlines.Num();
	return FromConfig > 0 ? FromConfig : GeneratedOutlines;
}

FLeafletShape ATomatoPlant::LeafletShape(int32 OutlineIndex, double LengthMm) const
{
	const TArray<FLeafletOutline>& Outlines = GetConfig().LeafletOutlines;
	FLeafletShape Shape;
	if (Outlines.Num() > 0)
	{
		const FLeafletOutline& Source = Outlines[((OutlineIndex % Outlines.Num()) + Outlines.Num()) % Outlines.Num()];
		Shape.Outline = Source.Outline;
		Shape.TipUv = Source.TipUv;
		Shape.BaseUv = Source.BaseUv;
		Shape.Margin = Source.Margin;
		Shape.WidthToLength = Source.WidthToLength;
	}
	else
	{
		Shape = FLeafletShape::Generated(((OutlineIndex % GeneratedOutlines) + GeneratedOutlines) % GeneratedOutlines);
	}
	Shape.LengthMm = LengthMm;
	return Shape;
}

const FLeafletMeshData* ATomatoPlant::LeafletMesh(int32 Index) const
{
	if (!Placements.IsValidIndex(Index))
	{
		return nullptr;
	}
	if (MeshCache.Num() != Placements.Num())
	{
		MeshCache.Reset();
		MeshCache.SetNum(Placements.Num());
	}
	if (!MeshCache[Index])
	{
		const FLeafletPlacement& P = Placements[Index];
		MeshCache[Index] = MakeShared<FLeafletMeshData>(FLeafletMesh::Build(LeafletShape(P.OutlineIndex, P.LengthMm), P.Bend(), P.Seed));
	}
	return MeshCache[Index].Get();
}

void ATomatoPlant::ShadeLeaflet(UPrimitiveComponent* Leaflet, const FLeafletPlacement& Placement) const
{
	const int32 LeafCount = FMath::Max(1, GetConfig().LeafCount);
	FRandomStream Shade(Placement.Seed ^ 0x2545F491);
	const double LeafAge = LeafCount > 1 ? double(LeafCount - 1 - Placement.LeafIndex) / (LeafCount - 1) : 1.0;
	const double Brightness = Shade.FRandRange(-0.08f, 0.08f) - 0.12 * FMath::Max(0.0, LeafAge - 0.7) / 0.3 + ShadeOffset;
	const double Youth = FMath::Clamp(1.0 - LeafAge * 4.0 + YouthOffset, 0.0, 1.0);
	Leaflet->SetCustomPrimitiveDataFloat(LeafletBrightnessData, float(Brightness));
	Leaflet->SetCustomPrimitiveDataFloat(LeafletYouthData, float(Youth));
}

void ATomatoPlant::ApplyShade()
{
	for (int32 I = 0; I < Leaflets.Num() && I < Placements.Num(); ++I)
	{
		if (Leaflets[I])
		{
			ShadeLeaflet(Leaflets[I], Placements[I]);
		}
	}
	if (Canopy)
	{
		Canopy->SetCustomPrimitiveDataFloat(LeafletBrightnessData, ShadeOffset);
		Canopy->SetCustomPrimitiveDataFloat(LeafletYouthData, FMath::Clamp(YouthOffset, 0.f, 1.f));
	}
}

void ATomatoPlant::RebuildPlant()
{
	ClearParts();
	const UPlantConfig& Cfg = GetConfig();
	const int32 PlantId = GetPlantId();
	FRandomStream Random(Cfg.RandomSeed * 7919 + PlantId);

	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, CylinderMesh);
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SphereMesh);
	UMaterialInterface* StemMaterial = LoadOrTint(this, Cfg.StemMaterial, StemGreen);
	UMaterialInterface* LeafMaterial = LoadOrTint(this, Cfg.LeafletMaterial, LeafGreen);

	const int32 LeafCount = FMath::Max(1, Cfg.LeafCount);
	const double StemHeight = Cfg.StemHeightCm();
	auto StemRadiusAt = [&](double Z) { return 0.5 * FMath::Lerp(Cfg.StemDiameterBaseCm, Cfg.StemDiameterTopCm, FMath::Clamp(Z / StemHeight, 0.0, 1.0)); };

	// Nodes: each leaf's height and yaw; the stem steps away from each leaf (sympodial zigzag).
	TArray<double> NodeZ, NodeYaw;
	TArray<FVector> StemPoints = {FVector::ZeroVector};
	TArray<double> StemRadii = {StemRadiusAt(0.0)};
	for (int32 I = 0; I < LeafCount; ++I)
	{
		NodeZ.Add(Cfg.FirstLeafHeightCm + I * Cfg.InternodeCm + Random.FRandRange(-0.1f, 0.1f) * Cfg.InternodeCm);
		NodeYaw.Add(I * Cfg.PhyllotaxisDeg + Random.FRandRange(-8.f, 8.f));
		const FVector Away = -FRotator(0, NodeYaw[I], 0).Vector() * (0.5 * Cfg.StemZigzagCm * (I % 2 == 0 ? 1.0 : 0.7));
		StemPoints.Add(FVector(Away.X, Away.Y, FMath::Max(NodeZ[I], StemPoints.Last().Z + StemNodeSkip)));
		StemRadii.Add(StemRadiusAt(NodeZ[I]));
	}
	StemPoints.Add(FVector(StemPoints.Last().X * 0.5, StemPoints.Last().Y * 0.5, FMath::Max(StemHeight, StemPoints.Last().Z + 1.0)));
	StemRadii.Add(StemRadiusAt(StemHeight) * 0.6);

	FTubeMesh Wood;
	Wood.Add(StemPoints, StemRadii);

	TArray<UPrimitiveComponent*> Created;
	TArray<FString> Names;
	bool bCapped = false;
	const int32 MaxLeaflets = UPlantIdentityComponent::MaxLeafletsPerPlant;

	// Material per outline (its textures), loaded once; the plant-wide leaflet material where an outline has none.
	TArray<UMaterialInterface*> OutlineMaterials;
	for (const FLeafletOutline& Outline : Cfg.LeafletOutlines)
	{
		UMaterialInterface* Material = Outline.Material.LoadSynchronous();
		OutlineMaterials.Add(Material ? Material : LeafMaterial);
	}
	auto OutlineMaterial = [&](int32 OutlineIndex)
	{
		return OutlineMaterials.IsEmpty() ? LeafMaterial : OutlineMaterials[((OutlineIndex % OutlineMaterials.Num()) + OutlineMaterials.Num()) % OutlineMaterials.Num()];
	};

	// Background plant: leaflets go into one section per outline, coarse, without collision.
	TArray<FCanopySection> CanopySections;
	CanopySections.SetNum(FMath::Max(1, OutlineMaterials.Num()));
	auto AddBackgroundLeaflet = [&](const FLeafletPlacement& Placement, const FTransform& Xf)
	{
		const FLeafletMeshData Mesh = FLeafletMesh::Build(CoarseShape(LeafletShape(Placement.OutlineIndex, Placement.LengthMm), BackgroundOutlinePoints),
			Placement.Bend(), Placement.Seed, BackgroundSpacingMm);
		TArray<FVector> UnusedNormals, BackNormals;
		TArray<FProcMeshTangent> Tangents;
		UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Mesh.Vertices, Mesh.Triangles, Mesh.UVs, UnusedNormals, Tangents);
		TArray<FProcMeshTangent> BackTangents = Tangents;
		for (FProcMeshTangent& Tangent : BackTangents)
		{
			Tangent.bFlipTangentY = !Tangent.bFlipTangentY;
		}
		TArray<int32> BackTriangles;
		for (int32 T = 0; T + 2 < Mesh.Triangles.Num(); T += 3)
		{
			BackTriangles.Append({Mesh.Triangles[T], Mesh.Triangles[T + 2], Mesh.Triangles[T + 1]});
		}
		for (const FVector& N : Mesh.Normals)
		{
			BackNormals.Add(-N);
		}
		const int32 Num = CanopySections.Num();
		FCanopySection& Section = CanopySections[((Placement.OutlineIndex % Num) + Num) % Num];
		Section.Append(Xf, Mesh.Vertices, Mesh.Normals, Mesh.UVs, Tangents, Mesh.Triangles, FColor::White);
		Section.Append(Xf, Mesh.Vertices, BackNormals, Mesh.UVs, BackTangents, BackTriangles, FColor::Black);
	};

	auto AddLeaflet = [&](const FLeafletPlacement& Placement, const FVector& Base, const FQuat& Rotation)
	{
		if (bBackground)
		{
			AddBackgroundLeaflet(Placement, FTransform(Rotation, Base));
			return;
		}
		if (Placements.Num() >= MaxLeaflets)
		{
			bCapped = true;
			return;
		}
		const int32 Index = Placements.Num();
		Placements.Add(Placement);
		TSharedPtr<FLeafletMeshData> Mesh = MakeShared<FLeafletMeshData>(
			FLeafletMesh::Build(LeafletShape(Placement.OutlineIndex, Placement.LengthMm), Placement.Bend(), Placement.Seed));
		MeshCache.Add(Mesh);

		// Back face: same vertices and UVs, flipped normals and winding, so the leaflet is visible from below.
		// Vertex colour marks the side for M_Leaf (white front, black back), which picks the front or back texture.
		TArray<FVector> BackNormals;
		BackNormals.Reserve(Mesh->Normals.Num());
		for (const FVector& N : Mesh->Normals)
		{
			BackNormals.Add(-N);
		}
		TArray<int32> BackTriangles;
		BackTriangles.Reserve(Mesh->Triangles.Num());
		for (int32 T = 0; T + 2 < Mesh->Triangles.Num(); T += 3)
		{
			BackTriangles.Append({Mesh->Triangles[T], Mesh->Triangles[T + 2], Mesh->Triangles[T + 1]});
		}
		// Tangents along +u for the normal map; the back keeps the same u and v directions on the leaflet, so its
		// binormal (normal x tangent) flips with the normal and is turned back.
		TArray<FVector> UnusedNormals;
		TArray<FProcMeshTangent> FrontTangents;
		UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Mesh->Vertices, Mesh->Triangles, Mesh->UVs, UnusedNormals, FrontTangents);
		TArray<FProcMeshTangent> BackTangents = FrontTangents;
		for (FProcMeshTangent& Tangent : BackTangents)
		{
			Tangent.bFlipTangentY = !Tangent.bFlipTangentY;
		}
		TArray<FColor> FrontColors, BackColors;
		FrontColors.Init(FColor::White, Mesh->Vertices.Num());
		BackColors.Init(FColor::Black, Mesh->Vertices.Num());

		const FString Name = FString::Printf(TEXT("Plant%02d_Leaflet%03d"), PlantId, Index);
		UProceduralMeshComponent* Leaflet = NewObject<UProceduralMeshComponent>(this, *Name, RF_Transient);
		Leaflet->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Leaflet->SetupAttachment(Root);
		Leaflet->bUseComplexAsSimpleCollision = true;
		Leaflet->CreateMeshSection(0, Mesh->Vertices, Mesh->Triangles, Mesh->Normals, Mesh->UVs, FrontColors, FrontTangents, true);
		Leaflet->CreateMeshSection(1, Mesh->Vertices, BackTriangles, BackNormals, Mesh->UVs, BackColors, BackTangents, true);
		UMaterialInterface* Material = OutlineMaterial(Placement.OutlineIndex);
		Leaflet->SetMaterial(0, Material);
		Leaflet->SetMaterial(1, Material);
		// Per-leaflet colour for M_Leaf (custom primitive data): 0 = brightness offset, 1 = youth (lighter, yellower
		// green at the head). Drawn from the leaflet's own seed so the layout's random sequence is untouched.
		ShadeLeaflet(Leaflet, Placement);
		Leaflet->SetCollisionProfileName(TEXT("BlockAll"));
		Leaflet->SetRelativeLocationAndRotation(Base, Rotation);
		Leaflet->RegisterComponent();
		Leaflets.Add(Leaflet);
		Created.Add(Leaflet);
		Names.Add(Name);
	};

	auto MakePlacement = [&](int32 Kind, int32 LeafIndex, double LengthMm, double Age)
	{
		FLeafletPlacement P;
		P.Kind = Kind;
		P.LeafIndex = LeafIndex;
		P.OutlineIndex = Random.RandHelper(NumOutlines());
		P.LengthMm = float(LengthMm);
		// Bends scale with size so a small leaflet is not crumpled; old leaflets are flatter and droop more.
		const double K = LengthMm / 60.0;
		P.MidribFoldDeg = float(FMath::Lerp(18.0, 8.0, Age) + Random.FRandRange(-3.f, 3.f));
		P.ArchMm = float(3.0 * K * Random.FRandRange(0.6f, 1.2f));
		P.TipDroopMm = float((3.0 + 4.0 * Age) * K * Random.FRandRange(0.7f, 1.2f));
		P.EdgeWaveMm = float(0.8 * K * Random.FRandRange(0.5f, 1.f));
		P.EdgeWaves = 3.f;
		P.TwistDeg = Random.FRandRange(-10.f, 10.f);
		P.Seed = Random.RandHelper(1000000);
		return P;
	};

	for (int32 I = 0; I < LeafCount; ++I)
	{
		const double Age = LeafCount > 1 ? double(LeafCount - 1 - I) / (LeafCount - 1) : 1.0; // 1 = lowest, oldest
		const double Scale = FMath::Min(1.0, Cfg.YoungLeafScale + Age * 2.5) * Random.FRandRange(0.92f, 1.08f);
		const double Length = Cfg.LeafLengthCm * Scale;
		const double Rise = FMath::Lerp(Cfg.LeafRiseYoungDeg, Cfg.LeafRiseOldDeg, float(Age)) + Random.FRandRange(-5.f, 5.f);
		const double Droop = (FMath::Lerp(Cfg.RachisDroopYoungDeg, Cfg.RachisDroopOldDeg, float(Age)) + Random.FRandRange(-8.f, 8.f)) * DroopScale;
		const FVector Out = FRotator(0, NodeYaw[I], 0).Vector();
		const FVector StemAt = StemPoints[I + 1];

		// Rachis: rises at Rise where it leaves the stem and bends down by Droop towards its tip.
		FRachis Rachis;
		Rachis.Points.Add(StemAt + Out * (StemRadiusAt(StemAt.Z) * 0.8));
		for (int32 K = 0; K < RachisSegments; ++K)
		{
			const double S = (K + 0.5) / RachisSegments;
			const double Pitch = FMath::DegreesToRadians(Rise - Droop * FMath::Pow(S, 1.2));
			Rachis.Points.Add(Rachis.Points.Last() + (Out * FMath::Cos(Pitch) + FVector::UpVector * FMath::Sin(Pitch)) * (Length / RachisSegments));
		}
		TArray<double> RachisRadii;
		for (int32 K = 0; K < Rachis.Points.Num(); ++K)
		{
			RachisRadii.Add(0.5 * Cfg.RachisDiameterCm * FMath::Sqrt(Scale) * FMath::Lerp(1.0, 0.4, double(K) / RachisSegments));
		}
		Wood.Add(Rachis.Points, RachisRadii);

		const double Terminal = Cfg.TerminalLeafletLengthMm * Scale;
		const double StalkRadius = 0.08 * FMath::Sqrt(Scale);
		// A leaflet on the rachis at S: midrib Angle degrees off the rachis on side Sign, tilted down, front facing up.
		auto PlaceOnRachis = [&](int32 Kind, double S, double Sign, double AngleDeg, double LengthMm, double StalkCm)
		{
			FVector At, Tangent;
			Rachis.At(S, At, Tangent);
			FVector Up = FVector::UpVector - Tangent * Tangent.Z;
			Up = Up.IsNearlyZero() ? FVector::CrossProduct(Tangent, FVector::RightVector).GetSafeNormal() : Up.GetSafeNormal();
			const FVector Side = FVector::CrossProduct(Up, Tangent).GetSafeNormal();
			const double Angle = FMath::DegreesToRadians(AngleDeg);
			// Leaflets hang below the rachis, older ones more, so from the aisle many show their faces.
			const double Tilt = FMath::DegreesToRadians(Random.FRandRange(10.f, 25.f) + 25.0 * Age);
			const FVector Flat = (Tangent * FMath::Cos(Angle) + Side * (Sign * FMath::Sin(Angle))).GetSafeNormal();
			const FVector Dir = (Flat * FMath::Cos(Tilt) - Up * FMath::Sin(Tilt)).GetSafeNormal();
			const FVector Base = At + Dir * StalkCm;
			if (StalkCm > 0.05)
			{
				Wood.Add({At, Base}, {StalkRadius, StalkRadius * 0.8});
			}
			// Leaflets turn their faces towards the light, but mostly follow the rachis: two thirds its up, a third the sky.
			const FVector Facing = (2.0 * Up + FVector::UpVector).GetSafeNormal();
			AddLeaflet(MakePlacement(Kind, I, LengthMm, Age), Base, LeafletRotation(Dir, Facing, Random.FRandRange(-15.f, 15.f)));
		};

		const int32 Pairs = Random.RandRange(FMath::Min(Cfg.LeafletPairsMin, Cfg.LeafletPairsMax), FMath::Max(Cfg.LeafletPairsMin, Cfg.LeafletPairsMax));
		const double Step = (1.0 - Cfg.PetioleFraction) / Pairs;
		for (int32 J = 0; J < Pairs; ++J)
		{
			const double S = Cfg.PetioleFraction + J * Step;
			const double Fraction = Pairs > 1 ? FMath::Lerp(0.7, 1.0, double(J) / (Pairs - 1)) : 0.85;
			for (const double Sign : {1.0, -1.0})
			{
				const double LengthMm = Terminal * Fraction * Random.FRandRange(0.9f, 1.1f);
				const double Stalk = Cfg.PetioluleLengthMm / 10.0 * LengthMm / FMath::Max(1.0, double(Cfg.TerminalLeafletLengthMm));
				PlaceOnRachis(0, S + Random.FRandRange(-0.015f, 0.015f), Sign, Cfg.LeafletAngleDeg + Random.FRandRange(-8.f, 8.f), LengthMm, Stalk);
			}
			if (Random.FRand() < Cfg.IntercalaryChance)
			{
				for (const double Sign : {1.0, -1.0})
				{
					const double LengthMm = Terminal * Cfg.IntercalaryScale * Random.FRandRange(0.8f, 1.2f);
					PlaceOnRachis(2, S + 0.5 * Step, Sign, 75.0 + Random.FRandRange(-10.f, 10.f), LengthMm, 0.1);
				}
			}
		}
		{
			FVector Tip, Tangent;
			Rachis.At(1.0, Tip, Tangent);
			const double LengthMm = Terminal * Random.FRandRange(0.92f, 1.08f);
			const FVector Dir = (Tangent - FVector::UpVector * 0.15).GetSafeNormal();
			const FVector Base = Tip + Dir * (Cfg.PetioluleLengthMm / 10.0 * Scale);
			Wood.Add({Tip, Base}, {StalkRadius, StalkRadius * 0.8});
			AddLeaflet(MakePlacement(1, I, LengthMm, Age), Base, LeafletRotation(Dir, FVector::UpVector, Random.FRandRange(-10.f, 10.f)));
		}
		++NumLeaves;

		// Fruit truss above every TrussEveryLeaves-th leaf, not in the young head.
		if (Cfg.TrussEveryLeaves > 0 && I % Cfg.TrussEveryLeaves == Cfg.TrussEveryLeaves - 1 && I < LeafCount - 3 && Sphere)
		{
			const double Z = NodeZ[I] + 0.5 * Cfg.InternodeCm;
			const FVector TrussOut = FRotator(0, NodeYaw[I] + 180.0 + Random.FRandRange(-40.f, 40.f), 0).Vector();
			const FVector TrussSide = FVector::CrossProduct(FVector::UpVector, TrussOut);
			const double Ripeness = FMath::Clamp((Age - 0.4) / 0.5, 0.0, 1.0);
			const double Growth = FMath::Clamp(0.45 + Age * 1.2, 0.45, 1.0);
			const int32 Count = Random.RandRange(FMath::Min(Cfg.FruitsPerTrussMin, Cfg.FruitsPerTrussMax), FMath::Max(Cfg.FruitsPerTrussMin, Cfg.FruitsPerTrussMax));
			const double D0 = Cfg.FruitDiameterCm * Growth;
			const FVector Start = FVector(0, 0, Z) + TrussOut * (StemRadiusAt(Z) + 1.0);
			TArray<FVector> Peduncle = {FVector(0, 0, Z), Start + TrussOut * 2.0 + FVector(0, 0, 1.0)};
			for (int32 F = 0; F < Count; ++F)
			{
				const double Diameter = D0 * Random.FRandRange(0.88f, 1.05f) * (1.0 - 0.04 * F);
				const double Sway = (F % 2 == 0 ? 1.0 : -1.0) * 0.45 * D0;
				const FVector Hang = Start + TrussOut * (2.0 + F * 0.4 * D0) + FVector(0, 0, -(0.4 + 0.3 * F) * D0);
				const FVector Centre = Hang + TrussSide * Sway + FVector(0, 0, -0.5 * Diameter);
				Peduncle.Add(Hang);
				const double Ripe = FMath::Clamp(Ripeness + 0.2 * (1.0 - double(F) / Count) - 0.1 + Random.FRandRange(-0.05f, 0.05f), 0.0, 1.0);
				UMaterialInterface* FruitMaterial = LoadOrTint(this, Cfg.FruitMaterial, RipeColor(Ripe), /*bTintOverride=*/true);
				const FVector Size(Diameter / 100.0, Diameter / 100.0, Diameter * 0.9 / 100.0); // a little flattened
				AddPart(this, FString::Printf(TEXT("Plant%02d_Fruit%02d"), PlantId, NumFruits), Sphere, FruitMaterial, Centre, FQuat::Identity, Size);
				++NumFruits;
			}
			TArray<double> PeduncleRadii;
			PeduncleRadii.Init(0.18, Peduncle.Num());
			Wood.Add(Peduncle, PeduncleRadii);
		}
	}
	if (bCapped)
	{
		UE_LOG(LogTomatoPlant, Error, TEXT("Plant %d: more than %d leaflets; the rest are left out (leaf ids would overlap the next plant's)"), PlantId, MaxLeaflets);
	}

	Stem = NewObject<UProceduralMeshComponent>(this, *FString::Printf(TEXT("Plant%02d_Stem"), PlantId), RF_Transient);
	Stem->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	Stem->SetupAttachment(Root);
	Stem->bUseComplexAsSimpleCollision = true;
	Stem->SetCollisionProfileName(TEXT("BlockAll"));
	Stem->CreateMeshSection(0, Wood.Vertices, Wood.Triangles, Wood.Normals, Wood.UVs, {}, {}, true);
	Stem->SetMaterial(0, StemMaterial);
	Stem->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (bBackground)
	{
		BlockVisibilityOnly(Stem);
	}
	Stem->RegisterComponent();

	if (bBackground)
	{
		Canopy = NewObject<UProceduralMeshComponent>(this, *FString::Printf(TEXT("Plant%02d_Canopy"), PlantId), RF_Transient);
		Canopy->CreationMethod = EComponentCreationMethod::UserConstructionScript;
		Canopy->SetupAttachment(Root);
		Canopy->bUseComplexAsSimpleCollision = true;
		BlockVisibilityOnly(Canopy);
		for (int32 I = 0; I < CanopySections.Num(); ++I)
		{
			const FCanopySection& Section = CanopySections[I];
			Canopy->CreateMeshSection(I, Section.Vertices, Section.Triangles, Section.Normals, Section.UVs, Section.Colors, Section.Tangents, true);
			Canopy->SetMaterial(I, OutlineMaterial(I));
		}
		Canopy->SetCustomPrimitiveDataFloat(LeafletBrightnessData, ShadeOffset);
		Canopy->SetCustomPrimitiveDataFloat(LeafletYouthData, FMath::Clamp(YouthOffset, 0.f, 1.f));
		Canopy->RegisterComponent();
	}

	// Support string from the floor up past the head, beside the stem.
	if (Cylinder)
	{
		const double Height = StemHeight + 60.0;
		AddPart(this, FString::Printf(TEXT("Plant%02d_String"), PlantId), Cylinder, LoadOrTint(this, TSoftObjectPtr<UMaterialInterface>(), StringColor),
			FVector(0.9, 0.0, Height / 2), FQuat::Identity, FVector(StringDiameterCm / 100.0, StringDiameterCm / 100.0, Height / 100.0));
	}

	if (bBackground)
	{
		Identity->Leaflets.Reset(); // no leaf ids: never in the stencil, the registry or the lesion manager
	}
	else
	{
		Identity->AssignLeafIds(Created, Names, MaxLeaflets);
	}
}

int32 ATomatoPlant::LeafletIndex(int32 LeafId) const
{
	for (int32 Index = 0; Index < Identity->Leaflets.Num(); ++Index)
	{
		if (Identity->Leaflets[Index].LeafId == LeafId)
		{
			return Leaflets.IsValidIndex(Index) && Leaflets[Index] == Identity->Leaflets[Index].Component ? Index : Leaflets.IndexOfByKey(Identity->Leaflets[Index].Component);
		}
	}
	return INDEX_NONE;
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
	const int32 Index = LeafletIndex(LeafId);
	const FLeafletMeshData* Mesh = LeafletMesh(Index);
	if (!Mesh || !Leaflets[Index])
	{
		return false;
	}
	FVector Local, LocalNormal;
	if (!Mesh->PointAtUv(Uv, Local, LocalNormal))
	{
		return false;
	}
	const FTransform& Xf = Leaflets[Index]->GetComponentTransform();
	OutPoint = Xf.TransformPosition(Local);
	if (OutNormal)
	{
		*OutNormal = Xf.TransformVectorNoScale(LocalNormal).GetSafeNormal();
	}
	return true;
}

FVector2D ATomatoPlant::LeafletMmPerUv(int32 LeafId) const
{
	const FLeafletMeshData* Mesh = LeafletMesh(LeafletIndex(LeafId));
	return Mesh ? Mesh->MmPerUv : FVector2D::ZeroVector;
}

void ATomatoPlant::DescribeLeaflets(TArray<FLeafRecord>& OutRecords) const
{
	struct FWorldLeaflet
	{
		const FLeafletInfo* Info = nullptr;
		const FLeafletMeshData* Mesh = nullptr;
		int32 Index = INDEX_NONE;
		TArray<FVector> Vertices;
		FBox Box = FBox(ForceInit);
	};
	TArray<FWorldLeaflet> World;
	for (const FLeafletInfo& Info : Identity->Leaflets)
	{
		const int32 Index = Info.Component ? Leaflets.IndexOfByKey(Info.Component) : INDEX_NONE;
		const FLeafletMeshData* Mesh = LeafletMesh(Index);
		if (!Mesh)
		{
			continue;
		}
		FWorldLeaflet& Entry = World.AddDefaulted_GetRef();
		Entry.Info = &Info;
		Entry.Mesh = Mesh;
		Entry.Index = Index;
		const FTransform& Xf = Info.Component->GetComponentTransform();
		for (const FVector& P : Mesh->Vertices)
		{
			Entry.Vertices.Add(Xf.TransformPosition(P));
			Entry.Box += Entry.Vertices.Last();
		}
	}

	const double NeighbourCm = GetConfig().NeighbourDistanceMm / 10.0;
	const double NeighbourSq = NeighbourCm * NeighbourCm;
	for (const FWorldLeaflet& Leaf : World)
	{
		const FLeafletPlacement& Placement = Placements[Leaf.Index];
		FLeafRecord& Record = OutRecords.AddDefaulted_GetRef();
		Record.LeafId = Leaf.Info->LeafId;
		Record.PlantId = GetPlantId();
		Record.Name = Leaf.Info->Name;
		Record.AreaMm2 = Leaf.Mesh->AreaMm2;
		Record.MmPerU = Leaf.Mesh->MmPerUv.X;
		Record.MmPerV = Leaf.Mesh->MmPerUv.Y;
		Record.MmPerUv = FMath::Sqrt(Record.MmPerU * Record.MmPerV);
		Record.Outline = LeafletShape(Placement.OutlineIndex, Placement.LengthMm).Outline;
		const FBox Near = Leaf.Box.ExpandBy(NeighbourCm);
		for (const FWorldLeaflet& Other : World)
		{
			if (&Other == &Leaf || !Near.Intersect(Other.Box))
			{
				continue;
			}
			bool bNear = false;
			for (int32 P = 0; P < Leaf.Vertices.Num() && !bNear; ++P)
			{
				for (const FVector& Q : Other.Vertices)
				{
					if (FVector::DistSquared(Leaf.Vertices[P], Q) <= NeighbourSq)
					{
						bNear = true;
						break;
					}
				}
			}
			if (bNear)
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
