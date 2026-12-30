#pragma once

#include "CoreMinimal.h"
#include "DepthNoise.h"
#include "RgbNoise.h"
#include "GameFramework/Actor.h"
#include "SimFrame.h"
#include "SimCameraRig.generated.h"

class UMaterialInterface;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

/** One RGB-D capture, ready for FrameMsg. Depth is aligned to RGB: same pose, same intrinsics. */
struct GREENHOUSESIM_API FSimCapture
{
	int32 FrameId = 0;
	FSimIntrinsics RgbK;
	FSimIntrinsics DepthK;
	/** Height * Width * 3 bytes, row-major, RGB order. */
	TArray<uint8> Rgb;
	/** Height * Width z-depth in mm, row-major, 0 = no depth. */
	TArray<uint16> DepthMm;
	/** Height * Width leaf ids (0 = not a leaflet), row-major, aligned to RGB; empty when not captured. Built from one
	 * Custom Stencil pass per id byte: the high-byte pass runs only when some leaf id in the world is above 255. */
	TArray<uint16> Stencil;
	/** Pose of the (shared) optical frame in the ROS world: meters, z forward, x right, y down. */
	FTransform OpticalPose;
	/** The same camera in Unreal (cm, looking along X), for ground truth. */
	FTransform UnrealPose;
	/** Wall time spent rendering and reading back. */
	double CaptureMs = 0.0;

	bool IsValid() const { return RgbK.Width > 0 && Rgb.Num() == RgbK.Width * RgbK.Height * 3 && DepthMm.Num() == DepthK.Width * DepthK.Height; }
};

/**
 * Simulated RealSense D435if: an RGB and a depth scene capture on one transform, so depth comes out
 * aligned to RGB. Defaults match config/profiles/dev_mac.yaml (camera: rgb_hfov_deg 69, depth_size
 * [848, 480], depth_noise true); keep them in step until SimBridge reads the profile (B5).
 */
UCLASS()
class GREENHOUSESIM_API ASimCameraRig : public AActor
{
	GENERATED_BODY()

public:
	ASimCameraRig();

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USceneComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USceneCaptureComponent2D> RgbCapture;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USceneCaptureComponent2D> DepthCapture;

	/** Leaf-id image for ground truth (GroundTruthMsg.stencil), through StencilMaterial. */
	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USceneCaptureComponent2D> StencilCapture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "10", ClampMax = "170"))
	double HorizontalFovDeg = 69.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "16", ClampMax = "4096"))
	int32 ImageWidth = 848;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "16", ClampMax = "4096"))
	int32 ImageHeight = 480;

	/** Farther than this gives no depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "100", ClampMax = "65535"))
	double MaxDepthMm = 10000.0;

	/** Fixed exposure for the RGB image (EV100), so frames do not drift with auto exposure. 0 since B1b.9 (a stop
	 * brighter than 1): the greenhouse's diffusing glass made the canopy look underexposed next to the reference photo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float ExposureEv100 = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FDepthNoiseSettings DepthNoise;

	/** Sensor noise and lens softness on the RGB image (B1b.8). -NoRgbNoise on the command line turns it off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FRgbNoiseSettings RgbNoise;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Stencil")
	bool bCaptureStencil = true;

	/** Post-process material writing CustomStencil / 255 in place of the tonemapper (Content/Python/make_camera_assets.py). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Stencil")
	TSoftObjectPtr<UMaterialInterface> StencilMaterial;

	FSimIntrinsics GetIntrinsics() const { return FSimIntrinsics::FromHorizontalFov(ImageWidth, ImageHeight, HorizontalFovDeg); }

	/** Renders RGB, depth (and stencil) now and reads them back (blocks the game thread until the GPU is done). */
	FSimCapture CaptureFrame(int32 FrameId);

	/** Stencil capture (k / 255 in R, G, B) -> stencil bytes; false (and OutIds empty) if any pixel is not such a value. */
	static bool StencilToIds(const TArray<FLinearColor>& Values, TArray<uint8>& OutIds);

	/** Leaf ids from the low-byte pass and (if not null) the high-byte pass; false if the sizes differ. */
	static bool CombineStencilBytes(const TArray<uint8>& Low, const TArray<uint8>* High, TArray<uint16>& OutIds);

	/** Scene depth (cm, R channel) -> uint16 mm; 0 where it is not positive or beyond MaxDepthMm. */
	static void DepthCmToMm(const TArray<FLinearColor>& DepthCm, double MaxDepthMm, TArray<uint16>& OutDepthMm);

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	void ApplySettings();

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RgbTarget;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> DepthTarget;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> StencilTarget;

	/** Target of the high-byte stencil pass (leaf ids above 255). */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> StencilHighTarget;

	/** The stencil material has been drawn once and its shaders compiled. */
	bool bStencilMaterialReady = false;
};
