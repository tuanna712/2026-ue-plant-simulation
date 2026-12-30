#pragma once

#include "CoreMinimal.h"
#include "SimFrame.h"
#include "DepthNoise.generated.h"

/**
 * D435-like stereo depth noise. Defaults follow the D435 depth imager at 848x480 (50 mm baseline,
 * 87 deg stereo HFOV, 0.08 px subpixel RMS): RMS error sigma(z) = z^2 * subpixel / (focal * baseline),
 * about 0.9 mm at 0.5 m and 14 mm at 2 m.
 */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FDepthNoiseSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise")
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise", meta = (ClampMin = "1"))
	double BaselineMm = 50.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise", meta = (ClampMin = "0"))
	double SubpixelRms = 0.08;

	/** HFOV of the stereo imagers; their focal length in pixels (at the depth image width) sets sigma. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise", meta = (ClampMin = "10", ClampMax = "170"))
	double StereoHorizontalFovDeg = 87.0;

	/** Closer than this gives no depth (D435 min-Z at 848x480). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise", meta = (ClampMin = "0"))
	double MinRangeMm = 195.0;

	/** Surfaces seen at more than this angle from their normal start to lose pixels; the chance grows linearly to 1 at 90 deg. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise", meta = (ClampMin = "0", ClampMax = "90"))
	double GrazingStartDeg = 70.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth Noise")
	int32 Seed = 0;
};

struct GREENHOUSESIM_API FDepthNoise
{
	/** RMS depth error in mm at z-depth ZMm for an image of the given width. */
	static double SigmaMm(const FDepthNoiseSettings& Settings, double ZMm, int32 ImageWidth);

	/**
	 * Adds noise in place to a row-major z-depth image (mm, 0 = no depth). Hole chances come from the
	 * noise-free surface normals; the same settings, frame seed and input give the same output.
	 */
	static void Apply(const FDepthNoiseSettings& Settings, const FSimIntrinsics& K, int32 FrameSeed, TArray<uint16>& DepthMm);
};
