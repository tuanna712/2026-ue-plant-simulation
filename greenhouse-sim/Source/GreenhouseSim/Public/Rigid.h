#pragma once

#include "CoreMinimal.h"

/**
 * Rigid transform in a right-handed frame (ROS axes, meters): p' = R p + T, column vectors.
 * Composition reads left to right along a chain: (A * B) maps B's frame into A's parent frame.
 * (FTransform composes the other way round, so the kinematics keep to this type and convert at the edges.)
 */
struct GREENHOUSESIM_API FRigid
{
	double R[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
	FVector T = FVector::ZeroVector;

	/** Column C of R: the frame's axis C in the parent frame. */
	FVector Axis(int32 C) const { return FVector(R[0][C], R[1][C], R[2][C]); }
	FVector Apply(const FVector& P) const;
	FRigid operator*(const FRigid& B) const;
	FRigid Inverse() const;

	/** A pose that FTransform holds with ROS values (SimFrame::UnrealToRos), and back. */
	static FRigid FromTransform(const FTransform& RosPose);
	FTransform ToTransform() const;

	static FRigid RotZ(double Angle);
	static FRigid RotX(double Angle);
	static FRigid Translation(const FVector& T);

	/** Largest position difference (m) and largest axis difference. */
	bool Equals(const FRigid& Other, double PositionTolerance, double AxisTolerance) const;
};
