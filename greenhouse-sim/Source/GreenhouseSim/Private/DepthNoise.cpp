#include "DepthNoise.h"

namespace
{
	double Gaussian(FRandomStream& Random)
	{
		const double U1 = FMath::Max(double(Random.GetFraction()), 1e-12);
		const double U2 = Random.GetFraction();
		return FMath::Sqrt(-2.0 * FMath::Loge(U1)) * FMath::Cos(2.0 * UE_DOUBLE_PI * U2);
	}
}

double FDepthNoise::SigmaMm(const FDepthNoiseSettings& Settings, double ZMm, int32 ImageWidth)
{
	const double StereoFocalPx = (ImageWidth / 2.0) / FMath::Tan(FMath::DegreesToRadians(Settings.StereoHorizontalFovDeg / 2.0));
	return ZMm * ZMm * Settings.SubpixelRms / (StereoFocalPx * Settings.BaselineMm);
}

void FDepthNoise::Apply(const FDepthNoiseSettings& Settings, const FSimIntrinsics& K, int32 FrameSeed, TArray<uint16>& DepthMm)
{
	if (!Settings.bEnabled || DepthMm.Num() != K.Width * K.Height)
	{
		return;
	}
	const TArray<uint16> Clean = DepthMm;
	FRandomStream Random(int32(HashCombine(GetTypeHash(Settings.Seed), GetTypeHash(FrameSeed))));
	const double CosStart = FMath::Cos(FMath::DegreesToRadians(Settings.GrazingStartDeg));
	const double Span = 90.0 - Settings.GrazingStartDeg;

	auto PointAt = [&](int32 U, int32 V, FVector& Out) -> bool
	{
		if (U < 0 || V < 0 || U >= K.Width || V >= K.Height)
		{
			return false;
		}
		const uint16 Z = Clean[V * K.Width + U];
		Out = K.BackProject(U + 0.5, V + 0.5, Z);
		return Z > 0;
	};

	for (int32 V = 0; V < K.Height; ++V)
	{
		for (int32 U = 0; U < K.Width; ++U)
		{
			const int32 Index = V * K.Width + U;
			const double Z = Clean[Index];
			if (Z <= 0.0)
			{
				continue;
			}
			if (Z < Settings.MinRangeMm)
			{
				DepthMm[Index] = 0;
				continue;
			}
			// Grazing angle from central differences of the noise-free surface; skipped next to missing depth.
			FVector Centre, Left, Right, Up, Down;
			PointAt(U, V, Centre);
			if (Span > 0.0 && PointAt(U - 1, V, Left) && PointAt(U + 1, V, Right) && PointAt(U, V - 1, Up) && PointAt(U, V + 1, Down))
			{
				const FVector Normal = FVector::CrossProduct(Right - Left, Down - Up);
				const double Denominator = Normal.Size() * Centre.Size();
				const double Cos = Denominator > 0.0 ? FMath::Abs(FVector::DotProduct(Normal, Centre)) / Denominator : 1.0;
				if (Cos < CosStart)
				{
					const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Cos));
					if (Random.GetFraction() < (AngleDeg - Settings.GrazingStartDeg) / Span)
					{
						DepthMm[Index] = 0;
						continue;
					}
				}
			}
			const double Noisy = Z + Gaussian(Random) * SigmaMm(Settings, Z, K.Width);
			DepthMm[Index] = uint16(FMath::Clamp(FMath::RoundToInt(Noisy), 1, 65535));
		}
	}
}
