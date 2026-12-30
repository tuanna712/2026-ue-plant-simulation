#if WITH_DEV_AUTOMATION_TESTS

#include "DepthNoise.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	const FSimIntrinsics NoiseK = FSimIntrinsics::FromHorizontalFov(848, 480, 69.0);

	TArray<uint16> FlatPlane(uint16 ZMm)
	{
		TArray<uint16> Depth;
		Depth.Init(ZMm, NoiseK.Width * NoiseK.Height);
		return Depth;
	}

	/** Plane through (0, 0, Z0) turned TiltDeg about the optical y axis; 0 where it is missed or beyond 3 m. */
	TArray<uint16> TiltedPlane(double Z0Mm, double TiltDeg)
	{
		const FVector Normal(FMath::Sin(FMath::DegreesToRadians(TiltDeg)), 0.0, FMath::Cos(FMath::DegreesToRadians(TiltDeg)));
		TArray<uint16> Depth;
		Depth.SetNumZeroed(NoiseK.Width * NoiseK.Height);
		for (int32 V = 0; V < NoiseK.Height; ++V)
		{
			for (int32 U = 0; U < NoiseK.Width; ++U)
			{
				const FVector Ray = NoiseK.BackProject(U + 0.5, V + 0.5, 1.0);
				const double Along = FVector::DotProduct(Normal, Ray);
				const double Z = Along > 1e-6 ? Normal.Z * Z0Mm / Along : 0.0;
				Depth[V * NoiseK.Width + U] = Z > 0.0 && Z < 3000.0 ? uint16(FMath::RoundToInt(Z)) : 0;
			}
		}
		return Depth;
	}

	void MeanAndSigma(const TArray<uint16>& Depth, double& OutMean, double& OutSigma)
	{
		double Sum = 0.0, SumSq = 0.0;
		int32 Count = 0;
		for (uint16 Z : Depth)
		{
			if (Z > 0)
			{
				Sum += Z;
				SumSq += double(Z) * Z;
				++Count;
			}
		}
		OutMean = Count ? Sum / Count : 0.0;
		OutSigma = Count ? FMath::Sqrt(FMath::Max(0.0, SumSq / Count - OutMean * OutMean)) : 0.0;
	}

	/** Holes in a band of columns around the image centre, where the tilted plane is seen at about TiltDeg. */
	double CentreHoleFraction(const TArray<uint16>& Clean, const TArray<uint16>& Noisy)
	{
		int32 Valid = 0, Holes = 0;
		for (int32 V = 1; V < NoiseK.Height - 1; ++V)
		{
			for (int32 U = 420; U <= 428; ++U)
			{
				const int32 Index = V * NoiseK.Width + U;
				if (Clean[Index] > 0)
				{
					++Valid;
					Holes += Noisy[Index] == 0;
				}
			}
		}
		return Valid ? double(Holes) / Valid : 0.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthNoiseSigmaTest, "GreenhouseSim.Camera.DepthNoiseSigma", TestFlags)
bool FDepthNoiseSigmaTest::RunTest(const FString& Parameters)
{
	const FDepthNoiseSettings Settings;
	for (const uint16 Z : {uint16(500), uint16(1000), uint16(2000)})
	{
		TArray<uint16> Depth = FlatPlane(Z);
		FDepthNoise::Apply(Settings, NoiseK, 1, Depth);
		double Mean = 0.0, Sigma = 0.0;
		MeanAndSigma(Depth, Mean, Sigma);
		// Rounding to whole mm adds a variance of 1/12 mm^2.
		const double Expected = FMath::Sqrt(FMath::Square(FDepthNoise::SigmaMm(Settings, Z, NoiseK.Width)) + 1.0 / 12.0);
		Note(*this, FString::Printf(TEXT("z %d mm: mean %.2f, sigma %.2f mm (model %.2f)"), Z, Mean, Sigma, Expected));
		TestTrue(FString::Printf(TEXT("sigma at %d mm within 10%% of the model"), Z), FMath::Abs(Sigma - Expected) < 0.1 * Expected);
		TestTrue(FString::Printf(TEXT("no bias at %d mm"), Z), FMath::Abs(Mean - Z) < 0.05 * Expected + 0.05);
	}
	TestTrue(TEXT("sigma grows with z^2"), FMath::IsNearlyEqual(FDepthNoise::SigmaMm(Settings, 2000, 848) / FDepthNoise::SigmaMm(Settings, 500, 848), 16.0, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthNoiseHolesTest, "GreenhouseSim.Camera.DepthNoiseHoles", TestFlags)
bool FDepthNoiseHolesTest::RunTest(const FString& Parameters)
{
	const FDepthNoiseSettings Settings; // holes from 70 deg, chance 0.5 at 80 deg
	for (const double Tilt : {0.0, 30.0, 80.0})
	{
		const TArray<uint16> Clean = TiltedPlane(1000.0, Tilt);
		TArray<uint16> Noisy = Clean;
		FDepthNoise::Apply(Settings, NoiseK, 3, Noisy);
		const double Fraction = CentreHoleFraction(Clean, Noisy);
		Note(*this, FString::Printf(TEXT("tilt %.0f deg: %.1f%% holes at the image centre"), Tilt, 100.0 * Fraction));
		if (Tilt < 60.0)
		{
			TestEqual(FString::Printf(TEXT("no holes at %.0f deg"), Tilt), Fraction, 0.0);
		}
		else
		{
			TestTrue(TEXT("about half the pixels lost at 80 deg"), Fraction > 0.4 && Fraction < 0.65);
		}
	}

	// Too close gives no depth; missing depth stays missing.
	TArray<uint16> Close = FlatPlane(150);
	Close[0] = 0;
	FDepthNoise::Apply(Settings, NoiseK, 1, Close);
	TestTrue(TEXT("closer than min range is 0"), !Close.ContainsByPredicate([](uint16 Z) { return Z != 0; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthNoiseSwitchTest, "GreenhouseSim.Camera.DepthNoiseSwitchAndSeed", TestFlags)
bool FDepthNoiseSwitchTest::RunTest(const FString& Parameters)
{
	FDepthNoiseSettings Settings;
	const TArray<uint16> Clean = TiltedPlane(800.0, 75.0);

	TArray<uint16> A = Clean, B = Clean, C = Clean;
	FDepthNoise::Apply(Settings, NoiseK, 7, A);
	FDepthNoise::Apply(Settings, NoiseK, 7, B);
	FDepthNoise::Apply(Settings, NoiseK, 8, C);
	TestTrue(TEXT("same seed and frame, same output"), A == B);
	TestTrue(TEXT("other frame, other noise"), A != C);
	TestTrue(TEXT("noise changes the image"), A != Clean);

	Settings.bEnabled = false;
	TArray<uint16> Off = Clean;
	FDepthNoise::Apply(Settings, NoiseK, 7, Off);
	TestTrue(TEXT("disabled leaves depth unchanged"), Off == Clean);
	return true;
}

#endif
