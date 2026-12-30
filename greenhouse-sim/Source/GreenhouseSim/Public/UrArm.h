#pragma once

#include "CoreMinimal.h"
#include "Rigid.h"

/**
 * A Universal Robots arm (e-Series) in standard Denavit-Hartenberg form, T_i = Rz(q_i) Tz(d_i) Tx(a_i) Rx(alpha_i).
 * Frame 0 is the robot's base frame (z up through the shoulder axis), frame 6 the flange (tool0, z out of the
 * flange). The link meshes (tools/make_robot_meshes.py) are expressed in these frames. Closed-form inverse
 * kinematics after K. Hawkins, "Analytic Inverse Kinematics for the Universal Robots UR-5/UR-10 Arms" (2013).
 */
struct GREENHOUSESIM_API FUrArm
{
	double D[6] = {};
	double A[6] = {};
	double Alpha[6] = {};

	/** UR5e nominal values; keep in step with DH_* in tools/make_robot_meshes.py. */
	static FUrArm Ur5e();

	/** DH frame I (1..6) relative to frame I-1. */
	FRigid Link(int32 I, double Q) const;

	/** Frames 0..6 in the base frame. */
	void Forward(const double Q[6], FRigid OutFrames[7]) const;
	FRigid Flange(const double Q[6]) const;

	/** Every closed-form solution for a flange pose in the base frame (0 to 8), angles in [-pi, pi]. */
	int32 Inverse(const FRigid& Flange, double OutQ[8][6]) const;

	/**
	 * The solution within the joint limits (radians) closest to Current, each joint shifted by 2 pi where the limits
	 * allow; false if none.
	 */
	bool Solve(const FRigid& Flange, const double Current[6], const double MinQ[6], const double MaxQ[6], double OutQ[6]) const;
};
