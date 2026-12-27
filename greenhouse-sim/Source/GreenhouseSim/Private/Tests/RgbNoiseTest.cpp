#if WITH_DEV_AUTOMATION_TESTS

#include "RgbNoise.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	constexpr int32 RgbW = 320, RgbH = 240;

	TArray<uint8> Flat(uint8 Value)
	{
		TArray<uint8> Rgb;
		Rgb.Init(Value, RgbW * RgbH * 3);
		return Rgb;
	}

	void RgbMeanAndSigma(const TArray<uint8>& Rgb, double& OutMean, double& OutSigma)
	{
		double Sum = 0.0, SumSq = 0.0;
		for (uint8 V : Rgb)
		{
			Sum += V;
			SumSq += double(V) * V;
		}
		OutMean = Sum / Rgb.Num();
		OutSigma = FMath::Sqrt(FMath::Max(0.0, SumSq / Rgb.Num() - OutMean * OutMean));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRgbNoiseSigmaTest, "GreenhouseSim.Camera.RgbNoiseSigma", TestFlags)
bool FRgbNoiseSigmaTest::RunTest(const FString& Parameters)
{
	FRgbNoiseSettings Settings;
	Settings.LensBlurPx = 0.0; // blur of a flat image changes nothing; keep the noise alone
	for (const uint8 Level : {uint8(20), uint8(128), uint8(200)})
	{
		TArray<uint8> Rgb = Flat(Level);
		FRgbNoise::Apply(Settings, RgbW, RgbH, 7, Rgb);
		double Mean = 0.0, Sigma = 0.0;
		RgbMeanAndSigma(Rgb, Mean, Sigma);
		const double Model = FRgbNoise::Sigma(Settings, Level);
		Note(*this, FString::Printf(TEXT("level %d: mean %.2f, sigma %.2f (model %.2f)"), Level, Mean, Sigma, Model));
		TestTrue(FString::Printf(TEXT("level %d: mean kept (%.2f)"), Level, Mean), FMath::Abs(Mean - Level) < 0.3);
		TestTrue(FString::Printf(TEXT("level %d: sigma %.2f near the model %.2f"), Level, Sigma, Model), FMath::Abs(Sigma - Model) < 0.2 * Model);
	}
	TestTrue(TEXT("shot noise: brighter is noisier"), FRgbNoise::Sigma(Settings, 200) > FRgbNoise::Sigma(Settings, 20));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRgbNoiseSwitchTest, "GreenhouseSim.Camera.RgbNoiseSwitchAndSeed", TestFlags)
bool FRgbNoiseSwitchTest::RunTest(const FString& Parameters)
{
	FRgbNoiseSettings Settings;
	const TArray<uint8> Clean = Flat(100);

	TArray<uint8> A = Clean, B = Clean, C = Clean, Off = Clean;
	FRgbNoise::Apply(Settings, RgbW, RgbH, 3, A);
	FRgbNoise::Apply(Settings, RgbW, RgbH, 3, B);
	FRgbNoise::Apply(Settings, RgbW, RgbH, 4, C);
	TestTrue(TEXT("same seed and frame, same image"), A == B);
	TestTrue(TEXT("another frame, other noise"), A != C);

	Settings.bEnabled = false;
	FRgbNoise::Apply(Settings, RgbW, RgbH, 3, Off);
	TestTrue(TEXT("disabled: image untouched"), Off == Clean);

	// Cost per frame at the D435 colour size (the capture budget is about 100 ms).
	Settings.bEnabled = true;
	TArray<uint8> Full;
	Full.Init(100, 848 * 480 * 3);
	const double Start = FPlatformTime::Seconds();
	FRgbNoise::Apply(Settings, 848, 480, 1, Full);
	const double Ms = 1000.0 * (FPlatformTime::Seconds() - Start);
	Note(*this, FString::Printf(TEXT("848 x 480 frame: %.1f ms"), Ms));
	TestTrue(FString::Printf(TEXT("848 x 480 frame under 20 ms (%.1f ms)"), Ms), Ms < 20.0);

	TArray<uint8> Wrong = Clean;
	FRgbNoise::Apply(Settings, RgbW + 1, RgbH, 3, Wrong);
	TestTrue(TEXT("size mismatch: image untouched"), Wrong == Clean);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRgbNoiseBlurTest, "GreenhouseSim.Camera.RgbNoiseLensBlur", TestFlags)
bool FRgbNoiseBlurTest::RunTest(const FString& Parameters)
{
	// A vertical black/white edge at x = W/2: the blur spreads it over a pixel or two, noise aside.
	TArray<uint8> Edge;
	Edge.SetNumZeroed(RgbW * RgbH * 3);
	for (int32 Y = 0; Y < RgbH; ++Y)
	{
		for (int32 X = RgbW / 2; X < RgbW; ++X)
		{
			for (int32 C = 0; C < 3; ++C)
			{
				Edge[3 * (Y * RgbW + X) + C] = 200;
			}
		}
	}
	FRgbNoiseSettings Settings;
	Settings.ReadNoise = 0.0;
	Settings.ShotNoiseGain = 0.0;
	TArray<uint8> Soft = Edge;
	FRgbNoise::Apply(Settings, RgbW, RgbH, 1, Soft);
	const int32 Row = RgbH / 2 * RgbW;
	const uint8 Left = Soft[3 * (Row + RgbW / 2 - 1)], Right = Soft[3 * (Row + RgbW / 2)];
	const uint8 FarLeft = Soft[3 * (Row + 10)], FarRight = Soft[3 * (Row + RgbW - 10)];
	Note(*this, FString::Printf(TEXT("edge after blur: %d %d | %d %d"), FarLeft, Left, Right, FarRight));
	TestTrue(TEXT("dark side of the edge lifted"), Left > 5 && Left < 100);
	TestTrue(TEXT("bright side of the edge lowered"), Right < 195 && Right > 100);
	TestTrue(TEXT("far from the edge unchanged"), FarLeft == 0 && FarRight == 200);

	Settings.LensBlurPx = 0.0;
	TArray<uint8> Sharp = Edge;
	FRgbNoise::Apply(Settings, RgbW, RgbH, 1, Sharp);
	TestTrue(TEXT("no blur and no noise: image untouched"), Sharp == Edge);
	return true;
}

#endif
