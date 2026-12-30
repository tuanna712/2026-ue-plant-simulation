#if WITH_DEV_AUTOMATION_TESTS

#include "SimTestWorld.h"
#include "Components/StaticMeshComponent.h"
#include "LeafRegistryLibrary.h"
#include "Misc/AutomationTest.h"
#include "PlantConfig.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"
#include "TomatoPlant.h"

using namespace GreenhouseSimTests;

namespace
{
	constexpr int32 LeafIdStride = UPlantIdentityComponent::MaxLeafletsPerPlant;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantGeometryNotSavedTest, "GreenhouseSim.Plants.GeometryNotSaved", TestFlags)
bool FTomatoPlantGeometryNotSavedTest::RunTest(const FString& Parameters)
{
	// The level saves only the plant's settings: every generated component is transient, and a plant that was
	// loaded (or duplicated, as for Play) rebuilds them when its components are registered.
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(2);
	TestTrue(TEXT("stem transient"), Plant->Stem && Plant->Stem->HasAnyFlags(RF_Transient));
	for (const UProceduralMeshComponent* Leaflet : Plant->Leaflets)
	{
		if (!Leaflet->HasAnyFlags(RF_Transient))
		{
			AddError(TEXT("a leaflet is not transient"));
			break;
		}
	}
	for (const UStaticMeshComponent* Part : Plant->Parts)
	{
		TestTrue(TEXT("fruit or string transient"), Part->HasAnyFlags(RF_Transient));
	}
	const TArray<FLeafletInfo> Before = Plant->Identity->Leaflets;
	const UProceduralMeshComponent* OldStem = Plant->Stem;

	Plant->PostDuplicate(false);
	Plant->UnregisterAllComponents();
	Plant->RegisterAllComponents();
	TestTrue(TEXT("rebuilt on register: new stem"), Plant->Stem && Plant->Stem != OldStem && Plant->Stem->IsRegistered());
	TestEqual(TEXT("same leaflet count"), Plant->Identity->Leaflets.Num(), Before.Num());
	for (int32 Index = 0; Index < FMath::Min(Before.Num(), Plant->Identity->Leaflets.Num()); ++Index)
	{
		if (Plant->Identity->Leaflets[Index].LeafId != Before[Index].LeafId || !Plant->Identity->Leaflets[Index].Component->IsRegistered())
		{
			AddError(FString::Printf(TEXT("leaflet %d: id or registration differs after the rebuild"), Index));
			break;
		}
	}

	// A plain re-register (no load) keeps the components.
	const UProceduralMeshComponent* Stem = Plant->Stem;
	Plant->UnregisterAllComponents();
	Plant->RegisterAllComponents();
	TestTrue(TEXT("no rebuild without a load"), Plant->Stem == Stem);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantLeafIdsTest, "GreenhouseSim.Plants.LeafIdsAndStencil", TestFlags)
bool FTomatoPlantLeafIdsTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(2);
	const int32 Count = Plant->Leaflets.Num();
	Note(*this, FString::Printf(TEXT("plant 2: %d leaves, %d leaflets, %d fruits"), Plant->NumLeaves, Count, Plant->NumFruits));
	TestTrue(TEXT("a realistic leaflet count (100..400)"), Count >= 100 && Count <= LeafIdStride);
	TestEqual(TEXT("identity count"), Plant->Identity->Leaflets.Num(), Count);
	TestEqual(TEXT("one placement per leaflet"), Plant->Placements.Num(), Count);
	for (int32 Index = 0; Index < Plant->Identity->Leaflets.Num(); ++Index)
	{
		const FLeafletInfo& Info = Plant->Identity->Leaflets[Index];
		TestEqual(TEXT("leaf id = PlantId * 400 + index + 1"), Info.LeafId, 2 * LeafIdStride + Index + 1);
		TestTrue(TEXT("custom depth on"), Info.Component->bRenderCustomDepth);
		TestEqual(TEXT("stencil = low byte of the leaf id"), Info.Component->CustomDepthStencilValue, Info.LeafId & 0xFF);
		TestEqual(TEXT("FindLeafId"), Plant->Identity->FindLeafId(Info.Component), Info.LeafId);
		TestEqual(TEXT("LeafletIndex"), Plant->LeafletIndex(Info.LeafId), Index);
	}
	TestEqual(TEXT("stem is not a leaflet"), Plant->Identity->FindLeafId(Plant->Stem), 0);
	for (const UStaticMeshComponent* Part : Plant->Parts)
	{
		TestEqual(TEXT("fruit or string is not a leaflet"), Plant->Identity->FindLeafId(Part), 0);
		TestFalse(TEXT("fruit or string has no custom depth"), Part->bRenderCustomDepth);
	}
	TestEqual(TEXT("unknown leaf"), Plant->LeafletIndex(1), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantRebuildTest, "GreenhouseSim.Plants.RebuildIsDeterministic", TestFlags)
bool FTomatoPlantRebuildTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	const int32 Count = Plant->Leaflets.Num();
	const int32 Parts = Plant->Parts.Num();
	const FTransform First = Plant->Leaflets[5]->GetComponentTransform();
	Plant->RebuildPlant();
	TestEqual(TEXT("no leftover leaflets"), Plant->Leaflets.Num(), Count);
	TestEqual(TEXT("no leftover parts"), Plant->Parts.Num(), Parts);
	TestTrue(TEXT("same layout after rebuild"), Plant->Leaflets[5]->GetComponentTransform().Equals(First, 1e-4));

	ATomatoPlant* Other = TestWorld.SpawnPlant(1);
	TestFalse(TEXT("other plant has another layout"),
		Other->Leaflets[5]->GetRelativeTransform().Equals(Plant->Leaflets[5]->GetRelativeTransform(), 1e-3));
	return true;
}

/** B1b.5: leaves, leaflets, fruit and stem are where a greenhouse tomato has them, and each leaflet's mesh can be
 * rebuilt from its saved placement (game worlds load the components without re-running the layout). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantStructureTest, "GreenhouseSim.Plants.Structure", TestFlags)
bool FTomatoPlantStructureTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	const UPlantConfig& Cfg = Plant->GetConfig();
	TestEqual(TEXT("leaves"), Plant->NumLeaves, Cfg.LeafCount);
	TestTrue(TEXT("fruit trusses"), Plant->NumFruits >= Cfg.FruitsPerTrussMin * 3);

	int32 Kinds[3] = {0, 0, 0};
	TArray<double> LengthByLeaf;
	TArray<int32> CountByLeaf;
	LengthByLeaf.Init(0.0, Cfg.LeafCount);
	CountByLeaf.Init(0, Cfg.LeafCount);
	double MaxReach = 0.0, MinZ = 1e9, MaxZ = -1e9;
	int32 Centred = 0, Corner = 0, MeshMatches = 0, ScaleMatches = 0;
	for (int32 Index = 0; Index < Plant->Leaflets.Num(); ++Index)
	{
		const FLeafletPlacement& P = Plant->Placements[Index];
		++Kinds[FMath::Clamp(P.Kind, 0, 2)];
		if (P.Kind != 2)
		{
			LengthByLeaf[P.LeafIndex] += P.LengthMm;
			++CountByLeaf[P.LeafIndex];
		}
		const FVector Base = Plant->Leaflets[Index]->GetRelativeLocation();
		MaxReach = FMath::Max(MaxReach, FVector2D(Base.X, Base.Y).Size());
		MinZ = FMath::Min(MinZ, Base.Z);
		MaxZ = FMath::Max(MaxZ, Base.Z);

		const int32 LeafId = Plant->Identity->Leaflets[Index].LeafId;
		const FLeafletShape Shape = Plant->LeafletShape(P.OutlineIndex, P.LengthMm);
		FVector Point;
		Centred += Plant->LeafletWorldPoint(LeafId, (Shape.TipUv + Shape.BaseUv) / 2, Point) ? 1 : 0;
		Corner += Plant->LeafletWorldPoint(LeafId, FVector2D(0.002, 0.002), Point) ? 1 : 0;

		// The mesh rebuilt from the placement is the mesh in the component.
		const FLeafletMeshData Rebuilt = FLeafletMesh::Build(Shape, P.Bend(), P.Seed);
		const FProcMeshSection* Section = Plant->Leaflets[Index]->GetProcMeshSection(0);
		MeshMatches += Section && Section->ProcVertexBuffer.Num() == Rebuilt.Vertices.Num() && Rebuilt.Vertices.Num() > 0
			&& Section->ProcVertexBuffer.Last().Position.Equals(Rebuilt.Vertices.Last(), 1e-4) ? 1 : 0;
		const FVector2D MmPerUv = Plant->LeafletMmPerUv(LeafId);
		ScaleMatches += FMath::IsNearlyEqual(MmPerUv.X, Shape.MmPerU(), 1e-6) && FMath::IsNearlyEqual(MmPerUv.Y, Shape.MmPerV(), 1e-6) ? 1 : 0;
	}
	const int32 N = Plant->Leaflets.Num();
	Note(*this, FString::Printf(TEXT("%d leaflets: %d lateral, %d terminal, %d intercalary; reach %.0f cm, leaflet bases at %.0f..%.0f cm"),
		N, Kinds[0], Kinds[1], Kinds[2], MaxReach, MinZ, MaxZ));
	TestEqual(TEXT("one terminal leaflet per leaf"), Kinds[1], Cfg.LeafCount);
	TestTrue(TEXT("lateral pairs in range"), Kinds[0] >= 2 * Cfg.LeafletPairsMin * Cfg.LeafCount && Kinds[0] <= 2 * Cfg.LeafletPairsMax * Cfg.LeafCount);
	TestTrue(TEXT("intercalary leaflets come in pairs"), Kinds[2] % 2 == 0 && Kinds[2] > 0);
	TestTrue(TEXT("leaves reach 20..60 cm from the stem"), MaxReach > 20.0 && MaxReach < 60.0);
	TestTrue(TEXT("leaflets between the floor and the head"), MinZ > 0.0 && MaxZ < Cfg.StemHeightCm() + 30.0);
	const double OldMean = LengthByLeaf[2] / FMath::Max(1, CountByLeaf[2]);
	const double YoungMean = LengthByLeaf.Last() / FMath::Max(1, CountByLeaf.Last());
	TestTrue(FString::Printf(TEXT("young leaflets smaller (%.0f mm vs %.0f mm)"), YoungMean, OldMean), YoungMean < 0.6 * OldMean);
	TestEqual(TEXT("leaflet centre is on the leaflet"), Centred, N);
	TestEqual(TEXT("UV corner is off the leaflet"), Corner, 0);
	TestEqual(TEXT("meshes rebuild from placements"), MeshMatches, N);
	TestEqual(TEXT("mm per UV from the outline and length"), ScaleMatches, N);
	TestEqual(TEXT("other plant's leaf"), Plant->LeafletMmPerUv(LeafIdStride + 1), FVector2D::ZeroVector);
	return true;
}

/** B1b.7: each leaflet uses its outline's material on both sections, the sections carry their side in vertex colour
 * (white front, black back) and tangents for the normal map, and the shade data makes the head's leaflets young. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantMaterialsTest, "GreenhouseSim.Plants.Materials", TestFlags)
bool FTomatoPlantMaterialsTest::RunTest(const FString& Parameters)
{
	UPlantConfig* Config = NewObject<UPlantConfig>();
	const TCHAR* Paths[] = {TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"), TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial")};
	for (int32 I = 0; I < 2; ++I)
	{
		const FLeafletShape Shape = FLeafletShape::Generated(I);
		FLeafletOutline& Outline = Config->LeafletOutlines.AddDefaulted_GetRef();
		Outline.Outline = Shape.Outline;
		Outline.TipUv = Shape.TipUv;
		Outline.BaseUv = Shape.BaseUv;
		Outline.Margin = Shape.Margin;
		Outline.WidthToLength = Shape.WidthToLength;
		Outline.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(Paths[I]));
	}
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.World->SpawnActorDeferred<ATomatoPlant>(ATomatoPlant::StaticClass(), FTransform::Identity);
	Plant->Config = Config;
	Plant->FinishSpawning(FTransform::Identity);

	int32 RightMaterial = 0, Sides = 0, WithTangents = 0;
	double TopYouth = 0.0, BottomYouth = 1.0, MinBrightness = 1.0, MaxBrightness = -1.0;
	const int32 N = Plant->Leaflets.Num();
	for (int32 Index = 0; Index < N; ++Index)
	{
		UProceduralMeshComponent* Leaflet = Plant->Leaflets[Index];
		const FLeafletPlacement& P = Plant->Placements[Index];
		const UMaterialInterface* Expected = Config->LeafletOutlines[P.OutlineIndex % 2].Material.Get();
		RightMaterial += Expected && Leaflet->GetMaterial(0) == Expected && Leaflet->GetMaterial(1) == Expected ? 1 : 0;
		const FProcMeshSection* Front = Leaflet->GetProcMeshSection(0);
		const FProcMeshSection* Back = Leaflet->GetProcMeshSection(1);
		Sides += Front && Back && Front->ProcVertexBuffer.Num() > 0 && Front->ProcVertexBuffer[0].Color == FColor::White
			&& Back->ProcVertexBuffer[0].Color == FColor::Black ? 1 : 0;
		// Tangents follow +u, which is the leaflet's local +Y; the back has the same tangent with the binormal flipped.
		if (Front && Back && Front->ProcVertexBuffer.Num() == Back->ProcVertexBuffer.Num())
		{
			double Along = 0.0;
			bool bFlipped = true;
			for (int32 V = 0; V < Front->ProcVertexBuffer.Num(); ++V)
			{
				Along += FVector::DotProduct(Front->ProcVertexBuffer[V].Tangent.TangentX, FVector::YAxisVector);
				bFlipped &= Back->ProcVertexBuffer[V].Tangent.bFlipTangentY != Front->ProcVertexBuffer[V].Tangent.bFlipTangentY;
			}
			WithTangents += Along / Front->ProcVertexBuffer.Num() > 0.9 && bFlipped ? 1 : 0;
		}
		const TArray<float>& Data = Leaflet->GetCustomPrimitiveData().Data;
		if (Data.Num() > ATomatoPlant::LeafletYouthData)
		{
			const double Youth = Data[ATomatoPlant::LeafletYouthData];
			if (P.LeafIndex == Config->LeafCount - 1) { TopYouth = FMath::Max(TopYouth, Youth); }
			if (P.LeafIndex == 0) { BottomYouth = FMath::Min(BottomYouth, Youth); }
			MinBrightness = FMath::Min(MinBrightness, double(Data[ATomatoPlant::LeafletBrightnessData]));
			MaxBrightness = FMath::Max(MaxBrightness, double(Data[ATomatoPlant::LeafletBrightnessData]));
		}
	}
	Note(*this, FString::Printf(TEXT("%d leaflets: youth top %.2f bottom %.2f, brightness %.2f..%.2f"), N, TopYouth, BottomYouth, MinBrightness, MaxBrightness));
	TestEqual(TEXT("each leaflet uses its outline's material on both sections"), RightMaterial, N);
	TestEqual(TEXT("front section white, back black"), Sides, N);
	TestEqual(TEXT("tangents along the leaflet, back flipped"), WithTangents, N);
	TestTrue(TEXT("leaflets at the head are young"), TopYouth > 0.9);
	TestEqual(TEXT("leaflets at the bottom are not"), BottomYouth, 0.0);
	TestTrue(TEXT("brightness varies a little"), MinBrightness < -0.02 && MaxBrightness > 0.02 && MinBrightness > -0.25 && MaxBrightness < 0.1);

	// The project's plant config (make_plant_assets.py) wires the generated leaflets and the plant materials.
	const UPlantConfig* Project = LoadObject<UPlantConfig>(nullptr, TEXT("/Game/GreenhouseSim/Core/DA_PlantConfig.DA_PlantConfig"));
	if (TestNotNull(TEXT("DA_PlantConfig"), Project))
	{
		TestTrue(TEXT("leaflet outlines"), Project->LeafletOutlines.Num() >= 8);
		int32 Loaded = 0;
		for (const FLeafletOutline& Outline : Project->LeafletOutlines)
		{
			Loaded += Outline.Material.LoadSynchronous() != nullptr ? 1 : 0;
		}
		TestEqual(TEXT("every outline has its material"), Loaded, Project->LeafletOutlines.Num());
		TestNotNull(TEXT("M_Leaf"), Project->LeafletMaterial.LoadSynchronous());
		TestNotNull(TEXT("M_Stem"), Project->StemMaterial.LoadSynchronous());
		TestNotNull(TEXT("M_Fruit"), Project->FruitMaterial.LoadSynchronous());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafRegistryTest, "GreenhouseSim.Plants.LeafRegistry", TestFlags)
bool FLeafRegistryTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	const ATomatoPlant* Second = TestWorld.SpawnPlant(1, FVector(50, 0, 0));
	const ATomatoPlant* First = TestWorld.SpawnPlant(0, FVector(0, 0, 0));

	TArray<FLeafRecord> Records;
	FString Error;
	const double Start = FPlatformTime::Seconds();
	if (!TestTrue(TEXT("registry builds"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error)))
	{
		AddError(Error);
		return false;
	}
	Note(*this, FString::Printf(TEXT("%d records in %.2f s"), Records.Num(), FPlatformTime::Seconds() - Start));
	TestEqual(TEXT("records"), Records.Num(), First->Leaflets.Num() + Second->Leaflets.Num());
	TMap<int32, const FLeafRecord*> ById;
	for (int32 Index = 0; Index < Records.Num(); ++Index)
	{
		const int32 Expected = Index < First->Leaflets.Num() ? Index + 1 : LeafIdStride + 1 + Index - First->Leaflets.Num();
		TestEqual(TEXT("sorted, plant 0 then plant 1"), Records[Index].LeafId, Expected);
		ById.Add(Records[Index].LeafId, &Records[Index]);
	}
	int32 WithNeighbours = 0;
	for (const FLeafRecord& Record : Records)
	{
		TestEqual(TEXT("plant from id"), Record.PlantId, (Record.LeafId - 1) / LeafIdStride);
		TestTrue(TEXT("outline"), Record.Outline.Num() >= 3);
		TestEqual(TEXT("mm_per_uv = sqrt(mm_per_u * mm_per_v)"), Record.MmPerUv, FMath::Sqrt(Record.MmPerU * Record.MmPerV), 1e-9);
		TestTrue(TEXT("narrower than long"), Record.MmPerU < Record.MmPerV);
		// Area = outline area in UV times mm per u and per v.
		double UvArea = 0.0;
		for (int32 I = 0; I < Record.Outline.Num(); ++I)
		{
			const FVector2D& A = Record.Outline[I];
			const FVector2D& B = Record.Outline[(I + 1) % Record.Outline.Num()];
			UvArea += 0.5 * (A.X * B.Y - B.X * A.Y);
		}
		TestEqual(TEXT("area from the outline"), Record.AreaMm2, UvArea * Record.MmPerU * Record.MmPerV, Record.AreaMm2 * 1e-3);
		WithNeighbours += Record.Neighbours.IsEmpty() ? 0 : 1;
		for (int32 N : Record.Neighbours)
		{
			const FLeafRecord* Other = ById.FindRef(N);
			TestTrue(TEXT("neighbour exists"), Other != nullptr);
			if (Other)
			{
				TestEqual(TEXT("neighbour on the same plant"), Other->PlantId, Record.PlantId);
				TestTrue(TEXT("neighbours are symmetric"), Other->Neighbours.Contains(Record.LeafId));
			}
		}
	}
	TestTrue(TEXT("most leaflets have a neighbour"), WithNeighbours >= Records.Num() / 2);

	const FString Json = ULeafRegistryLibrary::ToJson(Records);
	TestTrue(TEXT("json has leaves and outlines"), Json.Contains(TEXT("\"leaves\"")) && Json.Contains(TEXT("\"outlines\""))
		&& Json.Contains(TEXT("\"mm_per_u\"")) && Json.Contains(TEXT("\"mm_per_v\"")) && Json.Contains(TEXT("\"mm_per_uv\"")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafRegistryRejectsTest, "GreenhouseSim.Plants.LeafRegistryRejectsBadIds", TestFlags)
bool FLeafRegistryRejectsTest::RunTest(const FString& Parameters)
{
	TArray<FLeafRecord> Records;
	FString Error;
	{
		FTestWorld TestWorld;
		TestWorld.SpawnPlant(3);
		TestWorld.SpawnPlant(3, FVector(50, 0, 0));
		TestFalse(TEXT("duplicate PlantId rejected"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
		TestTrue(TEXT("reason names the PlantId"), Error.Contains(TEXT("PlantId 3")));
	}
	{
		FTestWorld TestWorld;
		AddExpectedError(TEXT("outside 1..65535"), EAutomationExpectedErrorFlags::Contains, 0);
		ATomatoPlant* Plant = TestWorld.SpawnPlant(164); // ids from 65601
		TestEqual(TEXT("out-of-range id gets stencil 0"), Plant->Leaflets[0]->CustomDepthStencilValue, 0);
		TestFalse(TEXT("ids above 65535 rejected"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	}
	{
		FTestWorld TestWorld;
		TestWorld.SpawnPlant(1); // ids from 401
		TestTrue(TEXT("ids above 255 accepted"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	}
	{
		FTestWorld TestWorld;
		TestFalse(TEXT("empty level rejected"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlantStencilBytesTest, "GreenhouseSim.Plants.StencilBytes", TestFlags)
bool FPlantStencilBytesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("low byte of 256"), UPlantIdentityComponent::StencilByte(256, 0), 0);
	TestEqual(TEXT("high byte of 256"), UPlantIdentityComponent::StencilByte(256, 1), 1);
	TestEqual(TEXT("bytes of 65535"), UPlantIdentityComponent::StencilByte(65535, 0) + UPlantIdentityComponent::StencilByte(65535, 1), 510);
	TestEqual(TEXT("out of range is 0"), UPlantIdentityComponent::StencilByte(65536, 0) + UPlantIdentityComponent::StencilByte(0, 1), 0);

	FTestWorld TestWorld;
	ATomatoPlant* Low = TestWorld.SpawnPlant(0); // ids from 1
	ATomatoPlant* High = TestWorld.SpawnPlant(1, FVector(50, 0, 0)); // ids from 401 (0x191); 512 (0x200) is leaflet 111
	if (!TestTrue(TEXT("plant 1 has a leaflet with id 512"), High->Leaflets.Num() > 111 && Low->Leaflets.Num() > 0))
	{
		return false;
	}
	const int32 MaxId = LeafIdStride + High->Leaflets.Num();
	TestEqual(TEXT("max leaf id in the world"), UPlantIdentityComponent::MaxLeafIdInWorld(TestWorld.World), MaxId);
	TestEqual(TEXT("switching returns the max id"), UPlantIdentityComponent::SetStencilByteInWorld(TestWorld.World, 1), MaxId);
	TestEqual(TEXT("high byte: id 1"), Low->Leaflets[0]->CustomDepthStencilValue, 0);
	TestEqual(TEXT("high byte: id 401"), High->Leaflets[0]->CustomDepthStencilValue, 1);
	TestEqual(TEXT("high byte: id 512"), High->Leaflets[111]->CustomDepthStencilValue, 2);
	UPlantIdentityComponent::SetStencilByteInWorld(TestWorld.World, 0);
	TestEqual(TEXT("back to low byte: id 1"), Low->Leaflets[0]->CustomDepthStencilValue, 1);
	TestEqual(TEXT("back to low byte: id 401"), High->Leaflets[0]->CustomDepthStencilValue, 0x91);
	TestEqual(TEXT("back to low byte: id 512"), High->Leaflets[111]->CustomDepthStencilValue, 0);
	return true;
}

#endif
