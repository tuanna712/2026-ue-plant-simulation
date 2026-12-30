#include "UrArm.h"

#include <cmath>

namespace
{
	constexpr double SingularSin = 1e-9;
	constexpr double CosSlack = 1e-9; // acos arguments this far past +-1 are rounding, clamp them
	// std::atan2, not FMath::Atan2: the engine one is a fast approximation (about 1e-7 relative error).
	// Angle in [-pi, pi]; not FMath::UnwindRadians, which wraps with the float UE_PI (1e-7 rad off per turn).
	double Unwind(double Angle) { return std::remainder(Angle, 2.0 * UE_DOUBLE_PI); }
}

FUrArm FUrArm::Ur5e()
{
	FUrArm Arm;
	const double D[6] = {0.1625, 0.0, 0.0, 0.1333, 0.0997, 0.0996};
	const double A[6] = {0.0, -0.425, -0.3922, 0.0, 0.0, 0.0};
	const double Alpha[6] = {UE_DOUBLE_PI / 2, 0.0, 0.0, UE_DOUBLE_PI / 2, -UE_DOUBLE_PI / 2, 0.0};
	for (int32 I = 0; I < 6; ++I)
	{
		Arm.D[I] = D[I];
		Arm.A[I] = A[I];
		Arm.Alpha[I] = Alpha[I];
	}
	return Arm;
}

FRigid FUrArm::Link(int32 I, double Q) const
{
	const int32 K = I - 1;
	return FRigid::RotZ(Q) * FRigid::Translation(FVector(0.0, 0.0, D[K])) * FRigid::Translation(FVector(A[K], 0.0, 0.0)) * FRigid::RotX(Alpha[K]);
}

void FUrArm::Forward(const double Q[6], FRigid OutFrames[7]) const
{
	OutFrames[0] = FRigid();
	for (int32 I = 1; I <= 6; ++I)
	{
		OutFrames[I] = OutFrames[I - 1] * Link(I, Q[I - 1]);
	}
}

FRigid FUrArm::Flange(const double Q[6]) const
{
	FRigid Frames[7];
	Forward(Q, Frames);
	return Frames[6];
}

int32 FUrArm::Inverse(const FRigid& T06, double OutQ[8][6]) const
{
	int32 Count = 0;
	const FVector P = T06.T;
	const FVector P05 = P - D[5] * T06.Axis(2);
	const double R05 = FMath::Sqrt(P05.X * P05.X + P05.Y * P05.Y);
	if (R05 < FMath::Abs(D[3]))
	{
		return 0; // the wrist centre is inside the cylinder the shoulder offset sweeps
	}
	const double Psi = std::atan2(P05.Y, P05.X);
	const double Phi = FMath::Acos(D[3] / R05);
	for (const double Theta1 : {Psi + Phi + UE_DOUBLE_PI / 2, Psi - Phi + UE_DOUBLE_PI / 2})
	{
		const double S1 = FMath::Sin(Theta1);
		const double C1 = FMath::Cos(Theta1);
		double C5 = (P.X * S1 - P.Y * C1 - D[3]) / D[5];
		if (FMath::Abs(C5) > 1.0 + CosSlack)
		{
			continue;
		}
		C5 = FMath::Clamp(C5, -1.0, 1.0);
		for (const double Theta5 : {FMath::Acos(C5), -FMath::Acos(C5)})
		{
			const double S5 = FMath::Sin(Theta5);
			// Wrist singularity (S5 = 0): joints 4 and 6 line up and only their sum matters; take q6 = 0.
			const double Theta6 = FMath::Abs(S5) < SingularSin ? 0.0
				: std::atan2((-T06.R[0][1] * S1 + T06.R[1][1] * C1) / S5, (T06.R[0][0] * S1 - T06.R[1][0] * C1) / S5);
			const FRigid T14 = Link(1, Theta1).Inverse() * T06 * (Link(5, Theta5) * Link(6, Theta6)).Inverse();
			const FVector P13 = T14.Apply(FVector(0.0, -D[3], 0.0));
			const double N = FMath::Sqrt(P13.X * P13.X + P13.Y * P13.Y);
			double C3 = (N * N - A[1] * A[1] - A[2] * A[2]) / (2.0 * A[1] * A[2]);
			if (FMath::Abs(C3) > 1.0 + CosSlack || N < SingularSin)
			{
				continue;
			}
			C3 = FMath::Clamp(C3, -1.0, 1.0);
			for (const double Theta3 : {FMath::Acos(C3), -FMath::Acos(C3)})
			{
				const double Theta2 = -std::atan2(P13.Y, -P13.X) + FMath::Asin(FMath::Clamp(A[2] * FMath::Sin(Theta3) / N, -1.0, 1.0));
				const FRigid T34 = (Link(2, Theta2) * Link(3, Theta3)).Inverse() * T14;
				const double Theta4 = std::atan2(T34.R[1][0], T34.R[0][0]);
				const double Q[6] = {Theta1, Theta2, Theta3, Theta4, Theta5, Theta6};
				for (int32 J = 0; J < 6; ++J)
				{
					OutQ[Count][J] = Unwind(Q[J]);
				}
				++Count;
			}
		}
	}
	return Count;
}

bool FUrArm::Solve(const FRigid& T06, const double Current[6], const double MinQ[6], const double MaxQ[6], double OutQ[6]) const
{
	double Solutions[8][6];
	const int32 Count = Inverse(T06, Solutions);
	double Best = TNumericLimits<double>::Max();
	for (int32 S = 0; S < Count; ++S)
	{
		double Candidate[6];
		double Cost = 0.0;
		bool bValid = true;
		for (int32 J = 0; J < 6 && bValid; ++J)
		{
			// The equivalent angle (q + 2 pi k) nearest the current one, if the limits allow it.
			double Q = Solutions[S][J] + 2.0 * UE_DOUBLE_PI * FMath::RoundToDouble((Current[J] - Solutions[S][J]) / (2.0 * UE_DOUBLE_PI));
			while (Q > MaxQ[J] && Q - 2.0 * UE_DOUBLE_PI >= MinQ[J]) { Q -= 2.0 * UE_DOUBLE_PI; }
			while (Q < MinQ[J] && Q + 2.0 * UE_DOUBLE_PI <= MaxQ[J]) { Q += 2.0 * UE_DOUBLE_PI; }
			bValid = Q >= MinQ[J] - 1e-9 && Q <= MaxQ[J] + 1e-9;
			Candidate[J] = Q;
			Cost += FMath::Square(Q - Current[J]);
		}
		// The solver is exact away from singularities; drop anything a rounding edge case got wrong.
		bValid = bValid && Flange(Candidate).Equals(T06, 1e-6, 1e-6);
		if (bValid && Cost < Best)
		{
			Best = Cost;
			FMemory::Memcpy(OutQ, Candidate, sizeof(Candidate));
		}
	}
	return Best < TNumericLimits<double>::Max();
}
