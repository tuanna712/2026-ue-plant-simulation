#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "LesionManager.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	FLesionState MakeLesion(int32 LesionId, int32 PlantId, int32 LeafId, ELesionStage Stage, float RadiusMm = 5.f, FVector2D Uv = FVector2D(0.5, 0.5))
	{
		FLesionState Lesion;
		Lesion.LesionId = LesionId;
		Lesion.PlantId = PlantId;
		Lesion.LeafId = LeafId;
		Lesion.Uv = Uv;
		Lesion.RadiusMm = RadiusMm;
		Lesion.Stage = Stage;
		return Lesion;
	}

	/** Camera DistanceCm in front of a lesion point along the leaflet's front normal, looking at it. */
	FGroundTruthView LookAt(const ATomatoPlant* Plant, int32 LeafId, const FVector2D& Uv, double DistanceCm, FVector& OutPoint)
	{
		FVector Normal;
		Plant->LeafletWorldPoint(LeafId, Uv, OutPoint, &Normal);
		const FVector Camera = OutPoint + Normal * DistanceCm;
		FGroundTruthView View;
		View.Pose = FTransform(FRotationMatrix::MakeFromX(OutPoint - Camera).Rotator(), Camera);
		return View; // defaults: 69 deg HFOV, 848 x 480
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLesionScheduleTest, "GreenhouseSim.Lesions.LoadScheduleDay", TestFlags)
bool FLesionScheduleTest::RunTest(const FString& Parameters)
{
	FDayStateMsg Day;
	FString Error;
	if (!TestTrue(TEXT("day 0 loads"), ALesionManager::LoadScheduleDay(ALesionManager::DefaultSchedulePath(), 0, Day, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("day 0 lesions"), Day.Lesions.Num(), 2);
	TestEqual(TEXT("lesion 1 leaf"), Day.Lesions[0].LeafId, 929);
	TestEqual(TEXT("lesion 1 active"), Day.Lesions[0].Stage, ELesionStage::Active);
	TestEqual(TEXT("lesion 1 uv"), Day.Lesions[0].Uv, FVector2D(0.42, 0.55));
	TestEqual(TEXT("lesion 2 latent"), Day.Lesions[1].Stage, ELesionStage::Latent);
	TestFalse(TEXT("latent is not visible"), Day.Lesions[1].IsVisible());

	TestTrue(TEXT("unlisted day loads"), ALesionManager::LoadScheduleDay(ALesionManager::DefaultSchedulePath(), 7, Day, Error));
	TestEqual(TEXT("day 7 keeps its number"), Day.SimDay, 7);
	TestEqual(TEXT("day 7 reuses day 2"), Day.Lesions.Num(), 3);

	TestFalse(TEXT("missing file"), ALesionManager::LoadScheduleDay(TEXT("/nonexistent/schedule.json"), 0, Day, Error));
	TestTrue(TEXT("error names the file"), Error.Contains(TEXT("nonexistent")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLesionStampingTest, "GreenhouseSim.Lesions.ApplyDayStateStampsLeaflets", TestFlags)
bool FLesionStampingTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	TestWorld.SpawnPlant(0);
	TestWorld.SpawnPlant(1, FVector(50, 0, 0));
	ALesionManager* Manager = TestWorld.World->SpawnActor<ALesionManager>();

	FDayStateMsg Day;
	Day.Lesions = {MakeLesion(1, 0, 3, ELesionStage::Active), MakeLesion(2, 1, 407, ELesionStage::Latent)};
	Manager->ApplyDayState(Day);
	TestEqual(TEXT("only the visible lesion's leaflet"), Manager->GetStampedLeafIds(), TArray<int32>{3});
	TestNotNull(TEXT("render target for leaf 3"), Manager->GetLeafletRenderTarget(3));

	Day.Lesions[1].Stage = ELesionStage::Active;
	Day.Lesions.Add(MakeLesion(3, 0, 3, ELesionStage::Controlled, 2.f, FVector2D(0.2, 0.3)));
	UTextureRenderTarget2D* Leaf3 = Manager->GetLeafletRenderTarget(3);
	Manager->ApplyDayState(Day);
	TestEqual(TEXT("both leaflets"), Manager->GetStampedLeafIds(), (TArray<int32>{3, 407}));
	TestTrue(TEXT("render target reused"), Manager->GetLeafletRenderTarget(3) == Leaf3);

	Manager->ApplyDayState(FDayStateMsg());
	TestEqual(TEXT("cleared"), Manager->GetStampedLeafIds().Num(), 0);
	TestNull(TEXT("render target released"), Manager->GetLeafletRenderTarget(3));

	AddExpectedError(TEXT("no leaflet 999"), EAutomationExpectedErrorFlags::Contains, 1);
	Day.Lesions = {MakeLesion(9, 0, 999, ELesionStage::Active)};
	Manager->ApplyDayState(Day);
	TestEqual(TEXT("unknown leaf ignored"), Manager->GetStampedLeafIds().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGroundTruthProjectTest, "GreenhouseSim.Lesions.ProjectPixel", TestFlags)
bool FGroundTruthProjectTest::RunTest(const FString& Parameters)
{
	FGroundTruthView View; // at the origin looking along +X
	const double Focal = 424.0 / FMath::Tan(FMath::DegreesToRadians(34.5));
	FVector2D Pixel;
	TestTrue(TEXT("ahead"), View.Project(FVector(100, 0, 0), Pixel));
	TestTrue(TEXT("centre"), Pixel.Equals(FVector2D(424, 240), 1e-6));
	View.Project(FVector(100, 10, 0), Pixel);
	TestEqual(TEXT("right is +x"), Pixel.X, 424 + Focal * 0.1, 1e-6);
	View.Project(FVector(100, 0, 10), Pixel);
	TestEqual(TEXT("up is -y"), Pixel.Y, 240 - Focal * 0.1, 1e-6);
	TestFalse(TEXT("behind"), View.Project(FVector(-100, 0, 0), Pixel));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGroundTruthTest, "GreenhouseSim.Lesions.GroundTruth", TestFlags)
bool FGroundTruthTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	ALesionManager* Manager = TestWorld.World->SpawnActor<ALesionManager>();
	const int32 TopLeaf = Plant->Leaflets.Num(); // plant 0: the last leaflet is the terminal one of the top leaf, nothing above it
	const FVector2D Uv(0.5, 0.5);

	FDayStateMsg Day;
	Day.Lesions = {MakeLesion(7, 0, TopLeaf, ELesionStage::Active, 5.f, Uv), MakeLesion(8, 0, TopLeaf, ELesionStage::Latent, 5.f, FVector2D(0.8, 0.5))};
	Manager->ApplyDayState(Day);

	FVector Point;
	const FGroundTruthView View = LookAt(Plant, TopLeaf, Uv, 20.0, Point);
	TArray<FLesionGT> Gt = Manager->ComputeGroundTruth(View);
	if (!TestEqual(TEXT("one visible lesion (latent skipped)"), Gt.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("lesion id"), Gt[0].LesionId, 7);
	TestEqual(TEXT("leaf id"), Gt[0].LeafId, TopLeaf);
	const FVector4& Box = Gt[0].Box;
	TestTrue(TEXT("box holds the image centre"), Box.X < 424 && Box.Z > 424 && Box.Y < 240 && Box.W > 240);
	// 10 mm wide at 200 mm with a 617.6 px focal length: about 31 px.
	const double Width = Box.Z - Box.X;
	const double Height = Box.W - Box.Y;
	TestTrue(FString::Printf(TEXT("box width %.1f px near 31"), Width), Width > 24 && Width < 38);
	TestTrue(FString::Printf(TEXT("box height %.1f px near 31"), Height), Height > 24 && Height < 38);
	TestTrue(FString::Printf(TEXT("size %d px near 750"), Gt[0].SizePx), Gt[0].SizePx > 500 && Gt[0].SizePx < 1000);

	// Looking away: nothing.
	FGroundTruthView Away = View;
	Away.Pose.SetRotation(FRotationMatrix::MakeFromX(View.Pose.GetLocation() - Point).ToQuat());
	TestEqual(TEXT("out of view"), Manager->ComputeGroundTruth(Away).Num(), 0);

	// A 5 cm cube halfway to the camera hides it; ignoring the cube shows it again.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
#if WITH_EDITOR
	FAssetCompilingManager::Get().FinishAllCompilation(); // editor builds meshes async; no collision until done
#endif
	const FTransform OccluderPose(FRotator::ZeroRotator, (Point + View.Pose.GetLocation()) / 2, FVector(0.05));
	AStaticMeshActor* Occluder = TestWorld.World->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), OccluderPose);
	Occluder->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Occluder->GetStaticMeshComponent()->SetStaticMesh(Cube);
	Occluder->FinishSpawning(OccluderPose);
	FHitResult Hit;
	TestTrue(TEXT("occluder is traceable"), TestWorld.World->LineTraceSingleByChannel(Hit, View.Pose.GetLocation(), Point, ECC_Visibility) && Hit.GetActor() == Occluder);
	TestEqual(TEXT("occluded"), Manager->ComputeGroundTruth(View).Num(), 0);
	TestEqual(TEXT("occluder ignored"), Manager->ComputeGroundTruth(View, {Occluder}).Num(), 1);

	// Controlled lesions are still visible and still in the ground truth.
	Day.Lesions[0].Stage = ELesionStage::Controlled;
	Manager->ApplyDayState(Day);
	TestEqual(TEXT("controlled lesion in ground truth"), Manager->ComputeGroundTruth(View, {Occluder}).Num(), 1);
	return true;
}

#endif
