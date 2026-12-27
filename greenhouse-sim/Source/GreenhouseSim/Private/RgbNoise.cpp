#include "RgbNoise.h"

#include "Async/ParallelFor.h"

namespace
{
	/** Standard normal values for table lookup: 1.2 M samples a frame are too many for Box-Muller each. */
	const TArray<float>& NormalTable()
	{
		static const TArray<float> Table = []
		{
			TArray<float> Values;
			constexpr int32 N = 1 << 14;
			Values.SetNumUninitialized(N);
			FRandomStream Random(12345);
			for (int32 I = 0; I < N; ++I)
			{
				const double U1 = FMath::Max(double(Random.GetFraction()), 1e-12);
				const double U2 = Random.GetFraction();
				Values[I] = float(FMath::Sqrt(-2.0 * FMath::Loge(U1)) * FMath::Cos(2.0 * UE_DOUBLE_PI * U2));
			}
			return Values;
		}();
		return Table;
	}

	void BlurAxis(const TArray<float>& In, TArray<float>& Out, int32 Width, int32 Height, const TArray<float>& Kernel, bool bHorizontal)
	{
		const int32 R = Kernel.Num() / 2;
		Out.SetNumUninitialized(In.Num());
		ParallelFor(Height, [&](int32 Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				for (int32 C = 0; C < 3; ++C)
				{
					float Sum = 0.f;
					for (int32 K = -R; K <= R; ++K)
					{
						const int32 Xs = bHorizontal ? FMath::Clamp(X + K, 0, Width - 1) : X;
						const int32 Ys = bHorizontal ? Y : FMath::Clamp(Y + K, 0, Height - 1);
						Sum += Kernel[K + R] * In[(Ys * Width + Xs) * 3 + C];
					}
					Out[(Y * Width + X) * 3 + C] = Sum;
				}
			}
		});
	}
}

double FRgbNoise::Sigma(const FRgbNoiseSettings& Settings, double Value)
{
	return FMath::Sqrt(Settings.ReadNoise * Settings.ReadNoise + Settings.ShotNoiseGain * FMath::Max(0.0, Value));
}

void FRgbNoise::Apply(const FRgbNoiseSettings& Settings, int32 Width, int32 Height, int32 FrameSeed, TArray<uint8>& Rgb)
{
	if (!Settings.bEnabled || Width <= 0 || Height <= 0 || Rgb.Num() != Width * Height * 3)
	{
		return;
	}
	TArray<float> Image;
	Image.SetNumUninitialized(Rgb.Num());
	for (int32 I = 0; I < Rgb.Num(); ++I)
	{
		Image[I] = Rgb[I];
	}
	if (Settings.LensBlurPx > 0.05)
	{
		const int32 R = FMath::Max(1, FMath::CeilToInt(3.0 * Settings.LensBlurPx));
		TArray<float> Kernel;
		float Total = 0.f;
		for (int32 K = -R; K <= R; ++K)
		{
			Kernel.Add(float(FMath::Exp(-0.5 * K * K / (Settings.LensBlurPx * Settings.LensBlurPx))));
			Total += Kernel.Last();
		}
		for (float& W : Kernel)
		{
			W /= Total;
		}
		TArray<float> Temp;
		BlurAxis(Image, Temp, Width, Height, Kernel, true);
		BlurAxis(Temp, Image, Width, Height, Kernel, false);
	}
	const TArray<float>& Normal = NormalTable();
	const uint32 Mask = uint32(Normal.Num() - 1);
	// One random stream per row, so rows run in parallel and the image is still the same for the same seeds.
	const uint32 FrameHash = HashCombine(GetTypeHash(Settings.Seed), GetTypeHash(FrameSeed));
	ParallelFor(Height, [&](int32 Y)
	{
		FRandomStream Random(int32(HashCombine(FrameHash, GetTypeHash(Y))));
		for (int32 I = Y * Width * 3, End = I + Width * 3; I < End; ++I)
		{
			const double Value = Image[I];
			const double Noisy = Value + Sigma(Settings, Value) * Normal[Random.GetUnsignedInt() & Mask];
			Rgb[I] = uint8(FMath::Clamp(FMath::RoundToInt(Noisy), 0, 255));
		}
	});
}
