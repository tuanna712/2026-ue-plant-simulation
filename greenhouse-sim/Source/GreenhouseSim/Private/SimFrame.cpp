#include "SimFrame.h"

FSimIntrinsics FSimIntrinsics::FromHorizontalFov(int32 Width, int32 Height, double HorizontalFovDeg)
{
	FSimIntrinsics K;
	K.Width = Width;
	K.Height = Height;
	K.Fx = (Width / 2.0) / FMath::Tan(FMath::DegreesToRadians(HorizontalFovDeg / 2.0));
	K.Fy = K.Fx;
	K.Cx = Width / 2.0;
	K.Cy = Height / 2.0;
	return K;
}

double FSimIntrinsics::VerticalFovDeg() const
{
	return Fy > 0.0 ? FMath::RadiansToDegrees(2.0 * FMath::Atan((Height / 2.0) / Fy)) : 0.0;
}

FVector FSimIntrinsics::BackProject(double U, double V, double DepthM) const
{
	return FVector((U - Cx) / Fx * DepthM, (V - Cy) / Fy * DepthM, DepthM);
}

namespace
{
	/** Rotation whose local x, y, z axes map to the given world axes (rows of the rotation matrix). */
	FQuat FromAxes(const FVector& X, const FVector& Y, const FVector& Z)
	{
		FQuat Q(FMatrix(FPlane(X, 0.0), FPlane(Y, 0.0), FPlane(Z, 0.0), FPlane(0.0, 0.0, 0.0, 1.0)));
		Q.Normalize();
		return Q;
	}
}

namespace SimFrame
{
	FVector UnrealToRosDirection(const FVector& D)
	{
		return FVector(D.X, -D.Y, D.Z);
	}

	FVector UnrealToRosPosition(const FVector& UnrealCm)
	{
		return UnrealToRosDirection(UnrealCm) / 100.0;
	}

	FTransform UnrealToRos(const FTransform& UnrealPose)
	{
		const FQuat R = UnrealPose.GetRotation();
		const FQuat Q = FromAxes(UnrealToRosDirection(R.GetAxisX()), -UnrealToRosDirection(R.GetAxisY()), UnrealToRosDirection(R.GetAxisZ()));
		return FTransform(Q, UnrealToRosPosition(UnrealPose.GetLocation()));
	}

	FTransform UnrealCameraToRosOptical(const FTransform& UnrealCameraPose)
	{
		const FQuat R = UnrealCameraPose.GetRotation();
		const FVector Forward = UnrealToRosDirection(R.GetAxisX());
		const FVector Right = UnrealToRosDirection(R.GetAxisY());
		const FVector Down = -UnrealToRosDirection(R.GetAxisZ());
		return FTransform(FromAxes(Right, Down, Forward), UnrealToRosPosition(UnrealCameraPose.GetLocation()));
	}

	FVector RosToUnrealPosition(const FVector& RosM)
	{
		return UnrealToRosDirection(RosM) * 100.0; // the y flip is its own inverse
	}

	FTransform RosToUnreal(const FTransform& RosPose)
	{
		const FQuat R = RosPose.GetRotation();
		const FQuat Q = FromAxes(UnrealToRosDirection(R.GetAxisX()), -UnrealToRosDirection(R.GetAxisY()), UnrealToRosDirection(R.GetAxisZ()));
		return FTransform(Q, RosToUnrealPosition(RosPose.GetLocation()));
	}

	FTransform RosOpticalToUnrealCamera(const FTransform& RosOptical)
	{
		const FQuat R = RosOptical.GetRotation();
		const FVector Forward = UnrealToRosDirection(R.GetAxisZ());
		const FVector Right = UnrealToRosDirection(R.GetAxisX());
		const FVector Up = -UnrealToRosDirection(R.GetAxisY());
		return FTransform(FromAxes(Forward, Right, Up), RosToUnrealPosition(RosOptical.GetLocation()));
	}
}
