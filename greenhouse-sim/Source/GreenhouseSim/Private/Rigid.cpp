#include "Rigid.h"

namespace
{
	FQuat QuatFromAxes(const FVector& X, const FVector& Y, const FVector& Z)
	{
		// FMatrix rows are the axes (row-vector convention), as in SimFrame.
		FQuat Q(FMatrix(FPlane(X, 0.0), FPlane(Y, 0.0), FPlane(Z, 0.0), FPlane(0.0, 0.0, 0.0, 1.0)));
		Q.Normalize();
		return Q;
	}
}

FVector FRigid::Apply(const FVector& P) const
{
	return FVector(
		R[0][0] * P.X + R[0][1] * P.Y + R[0][2] * P.Z + T.X,
		R[1][0] * P.X + R[1][1] * P.Y + R[1][2] * P.Z + T.Y,
		R[2][0] * P.X + R[2][1] * P.Y + R[2][2] * P.Z + T.Z);
}

FRigid FRigid::operator*(const FRigid& B) const
{
	FRigid Out;
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 3; ++J)
		{
			Out.R[I][J] = R[I][0] * B.R[0][J] + R[I][1] * B.R[1][J] + R[I][2] * B.R[2][J];
		}
	}
	Out.T = Apply(B.T);
	return Out;
}

FRigid FRigid::Inverse() const
{
	FRigid Out;
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 3; ++J)
		{
			Out.R[I][J] = R[J][I];
		}
	}
	const FVector Back = Out.Apply(T);
	Out.T = -Back;
	return Out;
}

FRigid FRigid::FromTransform(const FTransform& RosPose)
{
	FRigid Out;
	const FQuat Q = RosPose.GetRotation();
	const FVector Axes[3] = {Q.GetAxisX(), Q.GetAxisY(), Q.GetAxisZ()};
	for (int32 C = 0; C < 3; ++C)
	{
		Out.R[0][C] = Axes[C].X;
		Out.R[1][C] = Axes[C].Y;
		Out.R[2][C] = Axes[C].Z;
	}
	Out.T = RosPose.GetLocation();
	return Out;
}

FTransform FRigid::ToTransform() const
{
	return FTransform(QuatFromAxes(Axis(0), Axis(1), Axis(2)), T);
}

FRigid FRigid::RotZ(double Angle)
{
	FRigid Out;
	const double C = FMath::Cos(Angle);
	const double S = FMath::Sin(Angle);
	Out.R[0][0] = C; Out.R[0][1] = -S;
	Out.R[1][0] = S; Out.R[1][1] = C;
	return Out;
}

FRigid FRigid::RotX(double Angle)
{
	FRigid Out;
	const double C = FMath::Cos(Angle);
	const double S = FMath::Sin(Angle);
	Out.R[1][1] = C; Out.R[1][2] = -S;
	Out.R[2][1] = S; Out.R[2][2] = C;
	return Out;
}

FRigid FRigid::Translation(const FVector& InT)
{
	FRigid Out;
	Out.T = InT;
	return Out;
}

bool FRigid::Equals(const FRigid& Other, double PositionTolerance, double AxisTolerance) const
{
	if (!T.Equals(Other.T, PositionTolerance))
	{
		return false;
	}
	for (int32 C = 0; C < 3; ++C)
	{
		if (!Axis(C).Equals(Other.Axis(C), AxisTolerance))
		{
			return false;
		}
	}
	return true;
}
