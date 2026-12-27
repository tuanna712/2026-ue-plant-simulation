#if WITH_DEV_AUTOMATION_TESTS

#include "LesionManager.h"
#include "RobotConfig.h"
#include "SimFrame.h"
#include "SimTestWorld.h"
#include "SprayRobot.h"

using namespace GreenhouseSimTests;

namespace
{
	/** The robot as in the level: in the aisle 85 cm from the row, facing it (actor +Y). */
	ASprayRobot* SpawnRobot(UWorld* World, const FTransform& Pose = FTransform(FVector(0.0, -85.0, 0.0)))
	{
		return World->SpawnActor<ASprayRobot>(ASprayRobot::StaticClass(), Pose);
	}

	bool SamePose(const FTransform& A, const FTransform& B, double PositionCm = 1e-3, double Axis = 1e-6)
	{
		return A.GetLocation().Equals(B.GetLocation(), PositionCm)
			&& A.GetRotation().GetAxisX().Equals(B.GetRotation().GetAxisX(), Axis)
			&& A.GetRotation().GetAxisZ().Equals(B.GetRotation().GetAxisZ(), Axis);
	}

	/** A nozzle command as the edge sends it: the nozzle at Position, spraying towards Aim (ROS optical-style pose). */
	FCommandMsg SprayCommand(int64 Id, const FVector& PositionCm, const FVector& AimCm)
	{
		const FTransform Optical = SimFrame::UnrealCameraToRosOptical(FTransform(FRotationMatrix::MakeFromX(AimCm - PositionCm).ToQuat(), PositionCm));
		FCommandMsg Command;
		Command.CommandId = Id;
		Command.bHasNozzleTarget = true;
		Command.NozzleTarget.Position = Optical.GetLocation();
		Command.NozzleTarget.Orientation = Optical.GetRotation();
		Command.bSpray = true;
		Command.SprayDurationS = 0.4;
		return Command;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSprayRobotScanTest, "GreenhouseSim.Robot.ScanRoute", TestFlags)
bool FSprayRobotScanTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ASprayRobot* Robot = SpawnRobot(TestWorld.World);
	const URobotConfig* Config = GetDefault<URobotConfig>();
	const int32 Stops = Config->ScanPoses.Num();
	TestTrue(TEXT("a scan route"), Stops >= 2);
	Robot->StartScan(nullptr);

	int32 Frame = 0;
	for (int32 Stop = 0; Stop <= Stops; ++Stop) // one round and the first stop again
	{
		const int32 Index = Stop % Stops;
		for (int32 K = 0; K < Config->ScanPoses[Index].Frames; ++K, ++Frame)
		{
			Robot->PrepareFrame();
			if (K > 0)
			{
				continue;
			}
			TestEqual(FString::Printf(TEXT("frame %d at stop %d"), Frame, Index), Robot->GetScanIndex(), Index);
			const FTransform Camera = Robot->GetCameraTransform();
			const FTransform Wanted = Robot->ScanCameraTransform(Index);
			if (!TestTrue(FString::Printf(TEXT("stop %d: camera at %s, wanted %s"), Index, *Camera.GetLocation().ToString(), *Wanted.GetLocation().ToString()), SamePose(Camera, Wanted)))
			{
				return false;
			}
			// The camera faces the row; the nozzle stays out of its view (D435: 69 x 42 degrees).
			const FVector Forward = Camera.GetRotation().GetAxisX();
			TestTrue(TEXT("camera faces the row (+Y)"), Forward.Y > 0.9);
			const FVector ToNozzle = Camera.InverseTransformPositionNoScale(Robot->GetNozzleTransform().GetLocation());
			const double OffAxisDeg = FMath::RadiansToDegrees(FMath::Atan2(FMath::Sqrt(ToNozzle.Y * ToNozzle.Y + ToNozzle.Z * ToNozzle.Z), ToNozzle.X));
			TestTrue(FString::Printf(TEXT("nozzle %.0f degrees off the camera axis, outside the view"), OffAxisDeg), OffAxisDeg > 30.0);
			if (Stop == 0)
			{
				Note(*this, FString::Printf(TEXT("stop 0: camera %s, nozzle %.0f deg off axis, lift %.0f cm"), *Camera.GetLocation().ToString(), OffAxisDeg, Robot->GetLift()));
			}
		}
	}

	// A spray in between does not change where the scan goes back to, joints included.
	Robot->PrepareFrame(); // first frame of the next stop; the spray comes before its second
	double Before[6], After[6];
	Robot->GetJoints(Before);
	const FTransform Camera = Robot->GetCameraTransform();
	const FVector Ahead = Camera.GetLocation() + FVector(0.0, 30.0, -10.0);
	TestTrue(TEXT("spray pose reachable"), Robot->ExecuteCommand(SprayCommand(1, Ahead, Ahead + FVector(0.0, 15.0, 0.0)), nullptr, 30.0).bOk);
	TestFalse(TEXT("the spray moved the camera"), SamePose(Robot->GetCameraTransform(), Camera));
	Robot->PrepareFrame();
	Robot->GetJoints(After);
	TestTrue(TEXT("back at the same scan pose"), SamePose(Robot->GetCameraTransform(), Camera));
	bool bSameJoints = true;
	for (int32 J = 0; J < 6; ++J)
	{
		bSameJoints &= FMath::Abs(Before[J] - After[J]) < 1e-9;
	}
	TestTrue(TEXT("with the same joint angles"), bSameJoints);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSprayRobotReachTest, "GreenhouseSim.Robot.NozzleReach", TestFlags)
bool FSprayRobotReachTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ASprayRobot* Robot = SpawnRobot(TestWorld.World);
	Robot->StartScan(nullptr);
	Robot->PrepareFrame();
	const FVector BaseAxis = Robot->Base->GetComponentLocation();

	// Nozzle targets in front of the plant row (row centre y = 0), spraying across it (+Y) as the oracle does.
	// They start 35 cm in front of the base (y = -50), past the camera (y = -55): the oracle's nozzle sits between the camera
	// and the lesion. Closer, right in front of the base, the wrist would be inside the cylinder the shoulder offset sweeps.
	int32 Tried = 0, Reached = 0, NearMissed = 0;
	FString Missed;
	double WorstError = 0.0;
	for (double Z = 40.0; Z <= 170.0; Z += 10.0)
	{
		for (double Y = -50.0; Y <= 0.0; Y += 10.0)
		{
			for (double X = -40.0; X <= 40.0; X += 10.0)
			{
				const FTransform Target(FRotator(0.0, 90.0, 0.0), FVector(X, Y, Z));
				FString Detail;
				++Tried;
				const double Horizontal = FVector::Dist2D(Target.GetLocation(), BaseAxis);
				if (!Robot->MoveNozzleTo(Target, Detail))
				{
					if (Horizontal <= 60.0)
					{
						++NearMissed;
						Missed += FString::Printf(TEXT(" (%.0f %.0f %.0f)"), X, Y, Z);
					}
					continue;
				}
				++Reached;
				const FTransform Nozzle = Robot->GetNozzleTransform();
				WorstError = FMath::Max(WorstError, FVector::Dist(Nozzle.GetLocation(), Target.GetLocation()));
				WorstError = FMath::Max(WorstError, 100.0 * (Nozzle.GetRotation().GetAxisX() - FVector(0.0, 1.0, 0.0)).GetAbsMax());
			}
		}
	}
	Note(*this, FString::Printf(TEXT("nozzle targets reached: %d of %d (y -50..0 cm, z 40..170 cm, x -40..40 cm); unreached within 60 cm of the base: %d; worst error %.2g"),
		Reached, Tried, NearMissed, WorstError));
	if (!Missed.IsEmpty())
	{
		Note(*this, TEXT("unreached near the base (x y z cm):") + Missed);
	}
	TestTrue(TEXT("reached targets are hit exactly (position cm, axis)"), WorstError < 1e-3);
	TestEqual(TEXT("everything within 60 cm of the base is reachable"), NearMissed, 0);

	FString Detail;
	TestFalse(TEXT("3 m away is out of reach"), Robot->MoveNozzleTo(FTransform(FRotator(0.0, 90.0, 0.0), FVector(0.0, 220.0, 100.0)), Detail));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSprayRobotSprayTest, "GreenhouseSim.Robot.SprayHitsLesion", TestFlags)
bool FSprayRobotSprayTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	ALesionManager* Manager = TestWorld.World->SpawnActor<ALesionManager>();
	FinishCompiling();
	const int32 TopLeaf = Plant->Leaflets.Num(); // the top leaf's terminal leaflet: nothing above it
	const FVector2D Uv(0.5, 0.5);
	FDayStateMsg Day;
	FLesionState& Lesion = Day.Lesions.AddDefaulted_GetRef();
	Lesion.LesionId = 7;
	Lesion.LeafId = TopLeaf;
	Lesion.Uv = Uv;
	Lesion.RadiusMm = 5.0;
	Lesion.Stage = ELesionStage::Active;
	Manager->ApplyDayState(Day);

	FVector Point, Normal;
	TestTrue(TEXT("lesion on its leaflet"), Plant->LeafletWorldPoint(TopLeaf, Uv, Point, &Normal));
	// The robot stands 70 cm out on the leaflet's front side (horizontally), facing the plant.
	FVector Out = FVector(Normal.X, Normal.Y, 0.0).GetSafeNormal();
	if (Out.IsNearlyZero())
	{
		Out = FVector(0.0, -1.0, 0.0);
	}
	const FVector RobotAt = FVector(Point.X, Point.Y, 0.0) + Out * 70.0;
	ASprayRobot* Robot = SpawnRobot(TestWorld.World, FTransform(FRotationMatrix::MakeFromYZ(-Out, FVector::UpVector).Rotator(), RobotAt));
	Robot->StartScan(nullptr);
	Robot->PrepareFrame();

	// From 15 cm in front of the lesion (between the leaflet's normal and the robot), aimed at it: hit.
	const FVector Approach = (Normal.GetSafeNormal() + Out).GetSafeNormal();
	const FVector NozzleAt = Point + Approach * 15.0;
	const FCommandResultMsg Hit = Robot->ExecuteCommand(SprayCommand(1, NozzleAt, Point), Manager, 30.0);
	TestTrue(FString::Printf(TEXT("spray command ok (%s)"), *Hit.Detail), Hit.bOk);
	TestTrue(TEXT("nozzle where the command asked"), Robot->GetNozzleTransform().GetLocation().Equals(NozzleAt, 1e-3));
	FVector Landed;
	TestTrue(TEXT("the spray lands"), Robot->SprayHitPoint(Landed));
	Note(*this, FString::Printf(TEXT("spray lands %.2f cm from the lesion centre; hits %d lesion(s)"), FVector::Dist(Landed, Point), Hit.HitLesionIds.Num()));
	TestTrue(TEXT("lesion 7 hit"), Hit.HitLesionIds.Contains(7));
	TestTrue(TEXT("spray drawn"), Robot->SprayCone->IsVisible());

	// Aimed 6 cm beside it (beyond the 25 mm spray radius): no hit.
	const FVector Side = FVector::CrossProduct(Approach, FVector::UpVector).GetSafeNormal() * 6.0;
	const FCommandResultMsg Miss = Robot->ExecuteCommand(SprayCommand(2, NozzleAt + Side, Point + Side), Manager, 30.0);
	TestTrue(TEXT("second command ok"), Miss.bOk);
	TestFalse(TEXT("lesion 7 not hit 6 cm off"), Miss.HitLesionIds.Contains(7));

	// The drawn spray goes away after the spray's duration (0.4 s at 30 frames/s = 12 frames).
	for (int32 K = 0; K < 12; ++K)
	{
		Robot->PrepareFrame();
	}
	TestFalse(TEXT("spray hidden after its duration"), Robot->SprayCone->IsVisible());

	// Out of reach, and arm targets: ok = false.
	const FCommandResultMsg Far = Robot->ExecuteCommand(SprayCommand(3, Point + Out * 400.0, Point), Manager, 30.0);
	TestFalse(TEXT("out of reach: not ok"), Far.bOk);
	TestTrue(FString::Printf(TEXT("detail says unreachable (%s)"), *Far.Detail), Far.Detail.StartsWith(TEXT("unreachable")));
	FCommandMsg ArmOnly;
	ArmOnly.CommandId = 4;
	ArmOnly.bHasArmTarget = true;
	TestFalse(TEXT("arm targets are not supported"), Robot->ExecuteCommand(ArmOnly, Manager, 30.0).bOk);
	TestEqual(TEXT("sprays counted"), Robot->NumSprays(), 2);
	return true;
}

#endif
