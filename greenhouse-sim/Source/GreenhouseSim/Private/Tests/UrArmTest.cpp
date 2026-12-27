#if WITH_DEV_AUTOMATION_TESTS

#include "SimTestWorld.h"
#include "UrArm.h"

#include <cmath>

using namespace GreenhouseSimTests;

namespace
{
	void RandomJoints(FRandomStream& Random, double OutQ[6])
	{
		for (int32 J = 0; J < 6; ++J)
		{
			OutQ[J] = Random.FRandRange(-UE_DOUBLE_PI, UE_DOUBLE_PI);
		}
	}

	bool SameAngles(const double A[6], const double B[6], double Tolerance)
	{
		for (int32 J = 0; J < 6; ++J)
		{
			if (FMath::Abs(std::remainder(A[J] - B[J], 2.0 * UE_DOUBLE_PI)) > Tolerance)
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUrArmForwardTest, "GreenhouseSim.Robot.KinematicsForward", TestFlags)
bool FUrArmForwardTest::RunTest(const FString& Parameters)
{
	const FUrArm Arm = FUrArm::Ur5e();
	// Upright: d1 + |a2| + |a3| + d5 high; with wrist 2 at zero the offsets d4 and d6 both point along -y
	// (same numbers as tools/make_robot_meshes.py's test against the URDF chain).
	const double Upright[6] = {0.0, -UE_DOUBLE_PI / 2, 0.0, -UE_DOUBLE_PI / 2, 0.0, 0.0};
	const FRigid Flange = Arm.Flange(Upright);
	TestTrue(TEXT("upright flange position"), Flange.T.Equals(FVector(0.0, -0.2329, 1.0794), 1e-9));
	TestTrue(TEXT("upright flange points along -y"), Flange.Axis(2).Equals(FVector(0.0, -1.0, 0.0), 1e-9));

	const FTransform Ros(FQuat(FVector(0.3, -0.5, 0.8).GetSafeNormal(), 0.7), FVector(0.1, 0.2, 0.3));
	TestTrue(TEXT("FRigid <-> FTransform round trip"), FRigid::FromTransform(Ros).ToTransform().Equals(Ros, 1e-9));
	const FRigid A = FRigid::FromTransform(Ros);
	TestTrue(TEXT("A * A^-1 = identity"), (A * A.Inverse()).Equals(FRigid(), 1e-12, 1e-12));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUrArmInverseTest, "GreenhouseSim.Robot.KinematicsInverse", TestFlags)
bool FUrArmInverseTest::RunTest(const FString& Parameters)
{
	const FUrArm Arm = FUrArm::Ur5e();
	FRandomStream Random(12);
	double WorstError = 0.0;
	int32 Missing = 0;
	int32 MinSolutions = 8;
	for (int32 Trial = 0; Trial < 500; ++Trial)
	{
		double Q[6];
		RandomJoints(Random, Q);
		const FRigid Target = Arm.Flange(Q);
		double Solutions[8][6];
		const int32 Count = Arm.Inverse(Target, Solutions);
		MinSolutions = FMath::Min(MinSolutions, Count);
		bool bFound = false;
		for (int32 S = 0; S < Count; ++S)
		{
			const FRigid Reached = Arm.Flange(Solutions[S]);
			WorstError = FMath::Max(WorstError, (Reached.T - Target.T).GetAbsMax());
			for (int32 C = 0; C < 3; ++C)
			{
				WorstError = FMath::Max(WorstError, (Reached.Axis(C) - Target.Axis(C)).GetAbsMax());
			}
			bFound |= SameAngles(Solutions[S], Q, 1e-6);
		}
		Missing += bFound ? 0 : 1;
	}
	Note(*this, FString::Printf(TEXT("500 random poses: worst FK(IK) error %.2g, fewest solutions %d, original missing %d"), WorstError, MinSolutions, Missing));
	TestTrue(TEXT("every solution reaches the target"), WorstError < 1e-9);
	TestEqual(TEXT("the original joint angles are always a solution"), Missing, 0);

	double None[8][6];
	TestEqual(TEXT("a pose 2 m away has no solution"), Arm.Inverse(FRigid::Translation(FVector(2.0, 0.0, 0.3)), None), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUrArmSolveTest, "GreenhouseSim.Robot.KinematicsSolve", TestFlags)
bool FUrArmSolveTest::RunTest(const FString& Parameters)
{
	const FUrArm Arm = FUrArm::Ur5e();
	const double Wide[6] = {-2 * UE_DOUBLE_PI, -2 * UE_DOUBLE_PI, -UE_DOUBLE_PI, -2 * UE_DOUBLE_PI, -2 * UE_DOUBLE_PI, -2 * UE_DOUBLE_PI};
	const double WideMax[6] = {2 * UE_DOUBLE_PI, 2 * UE_DOUBLE_PI, UE_DOUBLE_PI, 2 * UE_DOUBLE_PI, 2 * UE_DOUBLE_PI, 2 * UE_DOUBLE_PI};
	const double Q[6] = {0.4, -1.1, 1.3, -1.7, -1.5, 3.9}; // q6 beyond pi: Solve keeps the turn
	const FRigid Target = Arm.Flange(Q);
	double Out[6];
	TestTrue(TEXT("solvable"), Arm.Solve(Target, Q, Wide, WideMax, Out));
	TestTrue(TEXT("closest solution to the current joints is the current joints"), SameAngles(Out, Q, 1e-6) && FMath::Abs(Out[5] - Q[5]) < 1e-6);

	// Elbow limited to the other sign: Solve must pick the other elbow branch.
	double ElbowMin[6], ElbowMax[6];
	FMemory::Memcpy(ElbowMin, Wide, sizeof(Wide));
	FMemory::Memcpy(ElbowMax, WideMax, sizeof(WideMax));
	ElbowMax[2] = 0.0;
	TestTrue(TEXT("solvable with the elbow below zero"), Arm.Solve(Target, Q, ElbowMin, ElbowMax, Out));
	TestTrue(TEXT("elbow within its limit"), Out[2] <= 1e-9);
	TestTrue(TEXT("still reaches the target"), Arm.Flange(Out).Equals(Target, 1e-9, 1e-9));
	return true;
}

#endif
