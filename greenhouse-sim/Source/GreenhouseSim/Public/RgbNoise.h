#pragma once

#include "CoreMinimal.h"
#include "RgbNoise.generated.h"

/**
 * Colour-camera realism for the simulated D435 RGB image: a slight lens softness (Gaussian blur) and sensor noise
 * (read noise plus shot noise that grows with brightness), in 8-bit values. Switchable, like FDepthNoiseSettings.
 */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FRgbNoiseSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RGB Noise")
	bool bEnabled = true;

	/** Noise at black, standard deviation in 8-bit values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RGB Noise", meta = (ClampMin = "0"))
	double ReadNoise = 1.5;

	/** Shot noise: variance grows by this much per 8-bit value (sigma about 2.5 at mid grey with the default). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RGB Noise", meta = (ClampMin = "0"))
	double ShotNoiseGain = 0.04;

	/** Lens softness: Gaussian blur sigma in pixels (0 = sharp). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RGB Noise", meta = (ClampMin = "0", ClampMax = "3"))
	double LensBlurPx = 0.6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RGB Noise")
	int32 Seed = 0;
};

struct GREENHOUSESIM_API FRgbNoise
{
	/** Noise standard deviation (8-bit values) at a pixel value. */
	static double Sigma(const FRgbNoiseSettings& Settings, double Value);

	/** Blurs, then adds noise in place to a row-major RGB image (3 bytes a pixel). Same settings, frame seed and input,
	 * same output. Does nothing when disabled or when the size does not match. */
	static void Apply(const FRgbNoiseSettings& Settings, int32 Width, int32 Height, int32 FrameSeed, TArray<uint8>& Rgb);
};
