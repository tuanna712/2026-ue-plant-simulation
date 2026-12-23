#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "LeafRegistryLibrary.h"
#include "Misc/AutomationTest.h"
#include "PlantConfig.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"
#include "TomatoPlant.h"

namespace
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** A throwaway game world for one test. */
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
		}

		~FTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		ATomatoPlant* SpawnPlant(int32 PlantId, const FVector& Location = FVector::ZeroVector)
		{
			ATomatoPlant* Plant = World->SpawnActor<ATomatoPlant>(Location, FRotator::ZeroRotator);
			Plant->SetPlantId(PlantId);
			return Plant;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantLeafIdsTest, "GreenhouseSim.Plants.LeafIdsAndStencil", TestFlags)
bool FTomatoPlantLeafIdsTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	const int32 PerPlant = GetDefault<UPlantConfig>()->LeafletsPerPlant;
	TestEqual(TEXT("default leaflets per plant"), PerPlant, 20);

	ATomatoPlant* Plant = TestWorld.SpawnPlant(2);
	TestEqual(TEXT("leaflet count"), Plant->Leaflets.Num(), PerPlant);
	TestEqual(TEXT("identity count"), Plant->Identity->Leaflets.Num(), PerPlant);
	for (int32 Index = 0; Index < Plant->Identity->Leaflets.Num(); ++Index)
	{
		const FLeafletInfo& Info = Plant->Identity->Leaflets[Index];
		TestEqual(TEXT("leaf id"), Info.LeafId, 2 * PerPlant + Index + 1);
		TestTrue(TEXT("custom depth on"), Info.Component->bRenderCustomDepth);
		TestEqual(TEXT("stencil = leaf id"), Info.Component->CustomDepthStencilValue, Info.LeafId);
		TestEqual(TEXT("FindLeafId"), Plant->Identity->FindLeafId(Info.Component), Info.LeafId);
	}
	TestEqual(TEXT("stem is not a leaflet"), Plant->Identity->FindLeafId(Plant->Stem), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTomatoPlantRebuildTest, "GreenhouseSim.Plants.RebuildIsDeterministic", TestFlags)
bool FTomatoPlantRebuildTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	const FTransform First = Plant->Leaflets[5]->GetComponentTransform();
	Plant->RebuildPlant();
	TestEqual(TEXT("no leftover leaflets"), Plant->Leaflets.Num(), 20);
	TestTrue(TEXT("same layout after rebuild"), Plant->Leaflets[5]->GetComponentTransform().Equals(First, 1e-4));

	ATomatoPlant* Other = TestWorld.SpawnPlant(1);
	TestFalse(TEXT("other plant has another layout"),
		Other->Leaflets[5]->GetRelativeTransform().Equals(Plant->Leaflets[5]->GetRelativeTransform(), 1e-3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafRegistryTest, "GreenhouseSim.Plants.LeafRegistry", TestFlags)
bool FLeafRegistryTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	TestWorld.SpawnPlant(1, FVector(50, 0, 0));
	TestWorld.SpawnPlant(0, FVector(0, 0, 0));

	TArray<FLeafRecord> Records;
	FString Error;
	if (!TestTrue(TEXT("registry builds"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("records"), Records.Num(), 40);
	TMap<int32, const FLeafRecord*> ById;
	for (int32 Index = 0; Index < Records.Num(); ++Index)
	{
		TestEqual(TEXT("sorted, ids 1..40"), Records[Index].LeafId, Index + 1);
		ById.Add(Records[Index].LeafId, &Records[Index]);
	}
	int32 WithNeighbours = 0;
	for (const FLeafRecord& Record : Records)
	{
		TestEqual(TEXT("plant from id"), Record.PlantId, (Record.LeafId - 1) / 20);
		// 60 x 35 mm, a little more because it is curved.
		TestTrue(TEXT("area near 2100 mm2"), Record.AreaMm2 > 2100.0 && Record.AreaMm2 < 2100.0 * 1.05);
		TestEqual(TEXT("mm_per_uv = sqrt(area)"), Record.MmPerUv, FMath::Sqrt(Record.AreaMm2), 1e-6);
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
	TestTrue(TEXT("json has leaves"), Json.Contains(TEXT("\"leaves\"")) && Json.Contains(TEXT("\"mm_per_uv\"")));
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
		AddExpectedError(TEXT("outside 1..255"), EAutomationExpectedErrorFlags::Contains, 0);
		ATomatoPlant* Plant = TestWorld.SpawnPlant(13); // ids 261..280
		TestEqual(TEXT("out-of-range id gets stencil 0"), Plant->Leaflets[0]->CustomDepthStencilValue, 0);
		TestFalse(TEXT("ids above 255 rejected"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	}
	{
		FTestWorld TestWorld;
		TestFalse(TEXT("empty level rejected"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	}
	return true;
}

#endif
