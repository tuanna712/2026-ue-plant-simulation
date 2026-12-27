#if WITH_DEV_AUTOMATION_TESTS

#include "LesionManager.h"
#include "SimFrame.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	bool Near(const FVector& A, const FVector& B, double Tolerance = 1e-6) { return A.Equals(B, Tolerance); }

	/** Right-handed orthonormal axes and a unit quaternion. */
	bool IsProperRotation(const FQuat& Q)
	{
		return Q.IsNormalized() && Near(FVector::CrossProduct(Q.GetAxisX(), Q.GetAxisY()), Q.GetAxisZ(), 1e-6);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimFrameKnownPosesTest, "GreenhouseSim.Camera.UnrealToRosKnownPoses", TestFlags)
bool FSimFrameKnownPosesTest::RunTest(const FString& Parameters)
{
	using namespace SimFrame;
	TestTrue(TEXT("+X 100 cm -> x = 1 m"), Near(UnrealToRosPosition(FVector(100, 0, 0)), FVector(1, 0, 0)));
	TestTrue(TEXT("+Y 100 cm (right) -> y = -1 m"), Near(UnrealToRosPosition(FVector(0, 100, 0)), FVector(0, -1, 0)));
	TestTrue(TEXT("+Z 100 cm -> z = 1 m"), Near(UnrealToRosPosition(FVector(0, 0, 100)), FVector(0, 0, 1)));

	// Camera looking along Unreal +X: optical z (forward) = ROS +x, optical x (right) = ROS -y, optical y (down) = ROS -z.
	const FTransform Optical = UnrealCameraToRosOptical(FTransform(FVector(100, 200, 50)));
	TestTrue(TEXT("optical z along ROS +x"), Near(Optical.GetRotation().GetAxisZ(), FVector(1, 0, 0)));
	TestTrue(TEXT("optical x along ROS -y"), Near(Optical.GetRotation().GetAxisX(), FVector(0, -1, 0)));
	TestTrue(TEXT("optical y along ROS -z"), Near(Optical.GetRotation().GetAxisY(), FVector(0, 0, -1)));
	TestTrue(TEXT("optical position in meters"), Near(Optical.GetLocation(), FVector(1, -2, 0.5)));
	TestTrue(TEXT("optical rotation is proper"), IsProperRotation(Optical.GetRotation()));

	// Yaw +90 in Unreal turns the camera to the right (Unreal +Y), which is ROS -y.
	const FTransform Yawed = UnrealCameraToRosOptical(FTransform(FRotator(0, 90, 0)));
	TestTrue(TEXT("yaw 90: optical z along ROS -y"), Near(Yawed.GetRotation().GetAxisZ(), FVector(0, -1, 0)));

	// Identity Unreal body = identity ROS body.
	const FTransform Body = UnrealToRos(FTransform::Identity);
	TestTrue(TEXT("identity body"), Body.GetRotation().Equals(FQuat::Identity, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimFrameRoundTripTest, "GreenhouseSim.Camera.UnrealToRosRoundTrip", TestFlags)
bool FSimFrameRoundTripTest::RunTest(const FString& Parameters)
{
	// For random poses and points, the point seen in the camera / body frame maps to the same ROS world point.
	FRandomStream Random(42);
	double WorstOptical = 0.0, WorstBody = 0.0, WorstInverse = 0.0;
	for (int32 Trial = 0; Trial < 200; ++Trial)
	{
		const FTransform Pose(FRotator(Random.FRandRange(-89, 89), Random.FRandRange(-180, 180), Random.FRandRange(-180, 180)),
			FVector(Random.FRandRange(-500, 500), Random.FRandRange(-500, 500), Random.FRandRange(0, 300)));
		const FVector WorldCm(Random.FRandRange(-500, 500), Random.FRandRange(-500, 500), Random.FRandRange(0, 300));
		const FVector RosWorld = SimFrame::UnrealToRosPosition(WorldCm);
		const FVector Local = Pose.InverseTransformPositionNoScale(WorldCm); // cm, X forward, Y right, Z up

		const FTransform Optical = SimFrame::UnrealCameraToRosOptical(Pose);
		const FVector InOptical = FVector(Local.Y, -Local.Z, Local.X) / 100.0;
		WorstOptical = FMath::Max(WorstOptical, FVector::Dist(Optical.TransformPositionNoScale(InOptical), RosWorld));

		const FTransform Body = SimFrame::UnrealToRos(Pose);
		const FVector InBody = FVector(Local.X, -Local.Y, Local.Z) / 100.0;
		WorstBody = FMath::Max(WorstBody, FVector::Dist(Body.TransformPositionNoScale(InBody), RosWorld));

		if (!IsProperRotation(Optical.GetRotation()) || !IsProperRotation(Body.GetRotation()))
		{
			AddError(FString::Printf(TEXT("improper rotation for pose %s"), *Pose.ToString()));
			return false;
		}

		// And back to Unreal (commands carry ROS poses).
		WorstInverse = FMath::Max(WorstInverse, FVector::Dist(SimFrame::RosToUnrealPosition(RosWorld), WorldCm) / 100.0);
		const FTransform BackBody = SimFrame::RosToUnreal(Body);
		const FTransform BackCamera = SimFrame::RosOpticalToUnrealCamera(Optical);
		for (const FTransform* Back : {&BackBody, &BackCamera})
		{
			WorstInverse = FMath::Max(WorstInverse, FVector::Dist(Back->GetLocation(), Pose.GetLocation()) / 100.0);
			WorstInverse = FMath::Max(WorstInverse, (Back->GetRotation().GetAxisX() - Pose.GetRotation().GetAxisX()).GetAbsMax());
			WorstInverse = FMath::Max(WorstInverse, (Back->GetRotation().GetAxisZ() - Pose.GetRotation().GetAxisZ()).GetAbsMax());
		}
	}
	Note(*this, FString::Printf(TEXT("worst round-trip error: optical %.2e m, body %.2e m, back to Unreal %.2e"), WorstOptical, WorstBody, WorstInverse));
	TestTrue(TEXT("optical round trip below 1 um"), WorstOptical < 1e-6);
	TestTrue(TEXT("body round trip below 1 um"), WorstBody < 1e-6);
	TestTrue(TEXT("ROS -> Unreal inverts Unreal -> ROS"), WorstInverse < 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimIntrinsicsTest, "GreenhouseSim.Camera.Intrinsics", TestFlags)
bool FSimIntrinsicsTest::RunTest(const FString& Parameters)
{
	const FSimIntrinsics K = FSimIntrinsics::FromHorizontalFov(848, 480, 69.0);
	Note(*this, FString::Printf(TEXT("848x480 at HFOV 69: fx = fy = %.2f, VFOV %.2f deg"), K.Fx, K.VerticalFovDeg()));
	TestTrue(TEXT("fx from HFOV"), FMath::IsNearlyEqual(K.Fx, 424.0 / FMath::Tan(FMath::DegreesToRadians(34.5)), 1e-9));
	TestTrue(TEXT("VFOV near the D435 RGB 42 deg"), FMath::Abs(K.VerticalFovDeg() - 42.0) < 1.0);
	TestTrue(TEXT("principal point at the centre"), K.Cx == 424.0 && K.Cy == 240.0);

	// Back-projection inverts the ground-truth projection.
	FGroundTruthView View;
	View.Pose = FTransform(FRotator(-20, 35, 0), FVector(10, 20, 30));
	const FVector World = View.Pose.TransformPosition(FVector(40, -6, 3));
	FVector2D Pixel;
	if (!TestTrue(TEXT("projects"), View.Project(World, Pixel)))
	{
		return false;
	}
	const FVector Local = View.Pose.InverseTransformPositionNoScale(World);
	const FVector Optical = K.BackProject(Pixel.X, Pixel.Y, Local.X / 100.0);
	TestTrue(TEXT("back-projection matches the camera-frame point"), Near(Optical, FVector(Local.Y, -Local.Z, Local.X) / 100.0, 1e-9));
	return true;
}

#endif
