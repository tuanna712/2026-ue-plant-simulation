#include "RobotConfig.h"

URobotConfig::URobotConfig()
{
	const FUrArm Ur5e = FUrArm::Ur5e();
	for (int32 I = 0; I < 6; ++I)
	{
		DhD.Add(Ur5e.D[I]);
		DhA.Add(Ur5e.A[I]);
		DhAlphaDeg.Add(FMath::RadiansToDegrees(Ur5e.Alpha[I]));
	}
	JointMinDeg = {-360.0, -180.0, -170.0, -360.0, -360.0, -360.0};
	JointMaxDeg = {360.0, 0.0, 170.0, 360.0, 360.0, 360.0};
	ParkJointsDeg = {0.0, -170.0, 150.0, -70.0, -90.0, 0.0};

	// Both tools look out of the flange (pitch 90 turns X onto the flange's Z). The camera's image "up" is the flange's -X,
	// so the nozzle (+X, 7 cm further out) stays below the camera's view: 9 cm down at 7 cm ahead is 52 degrees off axis,
	// past the D435's 21 degree half-height.
	CameraOffset = FTransform(FRotator(90.0, 0.0, 0.0), FVector(-4.0, 0.0, 5.0));
	NozzleOffset = FTransform(FRotator(90.0, 0.0, 0.0), FVector(5.0, 0.0, 12.0));

	// One plant (the actor stands in the aisle 85 cm from the row; the scan plant is at actor X = 0): the camera 55 cm
	// from the row centre, from 60 to 165 cm high, a little to the side of the base so the wrist stays clear of the
	// shoulder's singular cylinder.
	for (const double Lift : {0.0, 35.0, 70.0, 105.0})
	{
		FRobotScanPose& Pose = ScanPoses.AddDefaulted_GetRef();
		Pose.CartXCm = -15.0;
		Pose.LiftCm = Lift;
		Pose.CameraCm = FVector(15.0, 30.0, 30.0);
		Pose.PitchDeg = Lift >= 100.0 ? -10.0 : 0.0;
		Pose.Frames = 30;
	}
}

FUrArm URobotConfig::Arm() const
{
	if (DhD.Num() != 6 || DhA.Num() != 6 || DhAlphaDeg.Num() != 6)
	{
		return FUrArm::Ur5e();
	}
	FUrArm Out;
	for (int32 I = 0; I < 6; ++I)
	{
		Out.D[I] = DhD[I];
		Out.A[I] = DhA[I];
		Out.Alpha[I] = FMath::DegreesToRadians(DhAlphaDeg[I]);
	}
	return Out;
}

bool URobotConfig::JointLimits(double OutMin[6], double OutMax[6]) const
{
	const bool bValid = JointMinDeg.Num() == 6 && JointMaxDeg.Num() == 6;
	for (int32 I = 0; I < 6; ++I)
	{
		OutMin[I] = bValid ? FMath::DegreesToRadians(JointMinDeg[I]) : -2.0 * UE_DOUBLE_PI;
		OutMax[I] = bValid ? FMath::DegreesToRadians(JointMaxDeg[I]) : 2.0 * UE_DOUBLE_PI;
	}
	return bValid;
}
