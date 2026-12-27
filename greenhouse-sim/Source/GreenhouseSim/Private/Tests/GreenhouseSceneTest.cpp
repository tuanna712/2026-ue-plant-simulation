#if WITH_DEV_AUTOMATION_TESTS

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "GreenhouseScene.h"
#include "LeafRegistryLibrary.h"
#include "PlantIdentityComponent.h"
#include "ProceduralMeshComponent.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	ATomatoPlant* SpawnBackgroundPlant(UWorld* World, int32 PlantId, const FVector& Location)
	{
		FActorSpawnParameters Params;
		Params.bDeferConstruction = true;
		ATomatoPlant* Plant = World->SpawnActor<ATomatoPlant>(Location, FRotator::ZeroRotator, Params);
		Plant->bBackground = true;
		Plant->FinishSpawning(FTransform(Location));
		Plant->SetPlantId(PlantId);
		return Plant;
	}

	struct FSceneRig
	{
		AGreenhouseScene* Scene = nullptr;
		ATomatoPlant* Plant = nullptr;
		ATomatoPlant* Background = nullptr;

		explicit FSceneRig(UWorld* World)
		{
			ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-50.0, 30.0, 0.0));
			Sun->GetLightComponent()->SetIntensity(6.f);
			ASkyLight* Sky = World->SpawnActor<ASkyLight>();
			Plant = World->SpawnActor<ATomatoPlant>(FVector::ZeroVector, FRotator::ZeroRotator);
			Plant->SetPlantId(1);
			Background = SpawnBackgroundPlant(World, 1000, FVector(0.0, 200.0, 0.0));
			Scene = World->SpawnActor<AGreenhouseScene>();
			Scene->Sun = Sun;
			Scene->SkyLight = Sky;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGreenhouseSceneSeedTest, "GreenhouseSim.Scene.SameSeedSameScene", TestFlags)
bool FGreenhouseSceneSeedTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	FSceneRig Rig(TestWorld.World);
	Rig.Scene->ApplySeed(0);
	const FString Baseline = Rig.Scene->Describe();
	const FTransform PlantXf = Rig.Plant->GetActorTransform();
	const float Droop0 = Rig.Background->DroopScale;

	Rig.Scene->ApplySeed(42);
	const FString First = Rig.Scene->Describe();
	TArray<FVector> Leaflets42;
	for (const UProceduralMeshComponent* Leaflet : Rig.Plant->Leaflets)
	{
		Leaflets42.Add(Leaflet->GetComponentLocation());
	}
	const float Droop42 = Rig.Background->DroopScale;
	Rig.Scene->ApplySeed(7);
	const FString Other = Rig.Scene->Describe();
	Rig.Scene->ApplySeed(42);
	const FString Again = Rig.Scene->Describe();
	Note(*this, First);
	Note(*this, Other);

	TestEqual(TEXT("same seed, same scene"), Again, First);
	TestNotEqual(TEXT("another seed, another scene"), Other, First);
	TestNotEqual(TEXT("seed 42 varies the level"), First, Baseline);
	TestTrue(TEXT("background plant droop varied"), Rig.Background->DroopScale != Droop0 && Rig.Background->DroopScale == Droop42);
	bool bSameLeaflets = Leaflets42.Num() == Rig.Plant->Leaflets.Num();
	for (int32 I = 0; bSameLeaflets && I < Leaflets42.Num(); ++I)
	{
		bSameLeaflets = Leaflets42[I].Equals(Rig.Plant->Leaflets[I]->GetComponentLocation(), 1e-3);
	}
	TestTrue(TEXT("same seed, same leaflet positions"), bSameLeaflets);
	const FVector Moved = Rig.Plant->GetActorLocation() - PlantXf.GetLocation();
	TestTrue(FString::Printf(TEXT("placement jitter within 3 cm (%.2f, %.2f)"), Moved.X, Moved.Y),
		FMath::Abs(Moved.X) <= 3.0 && FMath::Abs(Moved.Y) <= 3.0 && Moved.Z == 0.0);
	const float Elevation = -Rig.Scene->Sun->GetActorRotation().Pitch;
	TestTrue(FString::Printf(TEXT("sun elevation %.1f in 25..65"), Elevation), Elevation >= 25.f && Elevation <= 65.f);

	Rig.Scene->ApplySeed(0);
	TestEqual(TEXT("seed 0 restores the level as built"), Rig.Scene->Describe(), Baseline);
	TestTrue(TEXT("seed 0 restores the plant transform"), Rig.Plant->GetActorTransform().Equals(PlantXf, 1e-4));
	TestEqual(TEXT("seed 0 restores the droop"), Rig.Background->DroopScale, Droop0);
	TestEqual(TEXT("seed 0 restores the sun intensity"), Rig.Scene->Sun->GetLightComponent()->Intensity, 6.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGreenhouseSceneShadeTest, "GreenhouseSim.Scene.ShadeKeepsGeometry", TestFlags)
bool FGreenhouseSceneShadeTest::RunTest(const FString& Parameters)
{
	// Plants with leaf ids only change colour and pose: their registry (shapes, neighbours) must not change.
	FTestWorld TestWorld;
	FSceneRig Rig(TestWorld.World);
	TArray<FLeafRecord> Before, After;
	Rig.Plant->DescribeLeaflets(Before);
	const float Brightness0 = Rig.Plant->Leaflets[0]->GetCustomPrimitiveData().Data[ATomatoPlant::LeafletBrightnessData];
	Rig.Scene->ApplySeed(3);
	Rig.Plant->DescribeLeaflets(After);
	const float Brightness3 = Rig.Plant->Leaflets[0]->GetCustomPrimitiveData().Data[ATomatoPlant::LeafletBrightnessData];
	TestTrue(TEXT("leaflet shade changed"), !FMath::IsNearlyEqual(Brightness0, Brightness3));
	TestNearlyEqual(TEXT("brightness moved by the plant's shade offset"), Brightness3 - Brightness0, Rig.Plant->ShadeOffset, 1e-5f);
	bool bSame = Before.Num() == After.Num();
	for (int32 I = 0; bSame && I < Before.Num(); ++I)
	{
		bSame = Before[I].LeafId == After[I].LeafId && Before[I].AreaMm2 == After[I].AreaMm2 && Before[I].Neighbours == After[I].Neighbours;
	}
	TestTrue(FString::Printf(TEXT("registry unchanged (%d leaflets)"), After.Num()), bSame && After.Num() > 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBackgroundPlantTest, "GreenhouseSim.Plants.Background", TestFlags)
bool FBackgroundPlantTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(1);
	ATomatoPlant* Background = SpawnBackgroundPlant(TestWorld.World, 1001, FVector(0.0, 300.0, 0.0));

	TestEqual(TEXT("background: no leaflets with ids"), Background->Identity->Leaflets.Num(), 0);
	TestEqual(TEXT("background: no leaflet components"), Background->Leaflets.Num(), 0);
	TestNotNull(TEXT("background: merged canopy"), Background->Canopy.Get());
	if (Background->Canopy)
	{
		TestTrue(FString::Printf(TEXT("canopy has a section per outline material (%d)"), Background->Canopy->GetNumSections()),
			Background->Canopy->GetNumSections() >= 1);
		TestFalse(TEXT("canopy: no custom depth (stencil 0)"), Background->Canopy->bRenderCustomDepth);
		int32 Triangles = 0;
		for (int32 S = 0; S < Background->Canopy->GetNumSections(); ++S)
		{
			Triangles += Background->Canopy->GetProcMeshSection(S)->ProcIndexBuffer.Num() / 3;
		}
		Note(*this, FString::Printf(TEXT("background canopy: %d triangles for %d leaves"), Triangles, Background->NumLeaves));
		TestTrue(TEXT("canopy has leaflets"), Triangles > 1000);
	}
	TArray<UPrimitiveComponent*> Primitives;
	Background->GetComponents(Primitives);
	TestFalse(TEXT("background: no part renders custom depth"),
		Primitives.ContainsByPredicate([](const UPrimitiveComponent* P) { return P->bRenderCustomDepth; }));
	// It still hides leaflets on screen, so it must block the ground-truth (visibility) traces, and nothing else.
	TestFalse(TEXT("background: parts block visibility traces only"),
		Primitives.ContainsByPredicate([](const UPrimitiveComponent* P)
		{
			return P->GetCollisionEnabled() != ECollisionEnabled::QueryOnly || P->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block ||
				P->GetCollisionResponseToChannel(ECC_WorldStatic) != ECR_Ignore;
		}));
	FHitResult Hit;
	const FVector Top = Background->GetActorLocation() + FVector(0.0, -100.0, 60.0);
	const bool bHit = TestWorld.World->LineTraceSingleByChannel(Hit, Top, Top + FVector(0.0, 200.0, 0.0), ECC_Visibility);
	TestTrue(TEXT("a visibility trace through the canopy hits it"), bHit && Hit.GetActor() == Background);

	TArray<FLeafRecord> Records;
	FString Error;
	TestTrue(TEXT("registry builds"), ULeafRegistryLibrary::BuildLeafRegistry(TestWorld.World, Records, Error));
	TestTrue(TEXT("registry holds the id plant only"), Records.Num() == Plant->Identity->Leaflets.Num() &&
		!Records.ContainsByPredicate([](const FLeafRecord& R) { return R.PlantId == 1001; }));
	return true;
}

#endif
