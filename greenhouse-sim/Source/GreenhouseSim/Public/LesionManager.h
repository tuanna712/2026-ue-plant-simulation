#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProtocolMessages.h"
#include "LesionManager.generated.h"

class ATomatoPlant;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class USceneCaptureComponent2D;
class UTexture2D;
class UTextureRenderTarget2D;

/** Camera model for ground truth: Unreal world pose (X forward, Y right, Z up), horizontal FOV, image size. */
struct GREENHOUSESIM_API FGroundTruthView
{
	FTransform Pose;
	double HorizontalFovDeg = 69.0;
	int32 Width = 848;
	int32 Height = 480;

	/** Pixel of a world point; false if it is behind the camera. (0, 0) is the top-left corner. */
	bool Project(const FVector& WorldPoint, FVector2D& OutPixel) const;
};

/**
 * Draws the lesions of a day onto the leaflets and computes per-frame lesion ground truth.
 *
 * Drawing: each leaflet with visible lesions gets a render target (UV space) that the leaf material
 * blends over the healthy color through parameters LesionRT (texture) and LesionAmount (0/1). A lesion of
 * radius r is a stamp 2r / StampOpaqueFraction wide in mm along each leaflet axis (stamp size rule of
 * tools/make_lesion_stamps.py), so lesions are round on the leaf. Controlled lesions get a dried tint.
 *
 * Ground truth: sample points on each visible lesion's disc are projected into the camera and checked
 * for occlusion with line traces (simple collision; leaflets use their triangles); box and size come from the visible points.
 */
UCLASS()
class GREENHOUSESIM_API ALesionManager : public AActor
{
	GENERATED_BODY()

public:
	/** Opaque blotch diameter / stamp width; keep in step with OPAQUE_FRACTION in make_lesion_stamps.py. */
	static constexpr double StampOpaqueFraction = 0.72;

	ALesionManager();

	/** Lesion stamps (T_LesionStamp_##_A); a lesion uses Stamps[LesionId % Num]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions")
	TArray<TObjectPtr<UTexture2D>> Stamps;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions", meta = (ClampMin = "64", ClampMax = "4096"))
	int32 RenderTargetSize = 512;

	/** Multiplies the stamp color of controlled (sprayed, stopped) lesions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions")
	FLinearColor ControlledTint = FLinearColor(0.55f, 0.50f, 0.42f, 1.f);

	/** For the editor button and Play: day of SchedulePath to show. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions|Schedule")
	int32 ScheduleDay = 0;

	/** Empty = greenhouse-edge/config/lesion_schedule.json. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions|Schedule")
	FString SchedulePath;

	/** Apply ScheduleDay on BeginPlay (until the edge sends day states in B5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesions|Schedule")
	bool bApplyScheduleOnBeginPlay = true;

	/** Clears and redraws every leaflet for this day. Latent lesions are skipped. */
	UFUNCTION(BlueprintCallable, Category = "Lesions")
	void ApplyDayState(const FDayStateMsg& DayState);

	/** Ground truth for a camera view; actors in Ignore (for example the robot carrying the camera) do not occlude. */
	TArray<FLesionGT> ComputeGroundTruth(const FGroundTruthView& View, const TArray<const AActor*>& Ignore = {}) const;

	/** Same, for a scene capture (its transform, FOV and texture target size). */
	TArray<FLesionGT> ComputeGroundTruth(const USceneCaptureComponent2D* Capture, const TArray<const AActor*>& Ignore = {}) const;

	/** World point (cm) at a lesion's centre; false if its leaflet is not in the level. */
	bool LesionWorldCenter(const FLesionState& Lesion, FVector& OutPoint) const;

	/**
	 * Lesions of the day (any stage, latent ones too) a spray hits: centre within RadiusCm of the spray's hit point HitCm, and
	 * reached from NozzleCm (nothing but their own leaflet in between). Sorted by id.
	 */
	TArray<int64> LesionsInSpray(const FVector& NozzleCm, const FVector& HitCm, double RadiusCm, const TArray<const AActor*>& Ignore = {}) const;

	const FDayStateMsg& GetDayState() const { return DayState; }

	/** Render target of a leaflet that currently shows lesions, or null. */
	UTextureRenderTarget2D* GetLeafletRenderTarget(int32 LeafId) const;

	/** Leaf ids that currently show lesions, sorted. */
	TArray<int32> GetStampedLeafIds() const;

	/** Reads one day from a lesion schedule file (lesion_schedule.json shape); a day not listed reuses the last listed one. */
	static bool LoadScheduleDay(const FString& Path, int32 SimDay, FDayStateMsg& OutDayState, FString& OutError);

	static FString DefaultSchedulePath();

#if WITH_EDITOR
	/** Shows ScheduleDay of the schedule file in the editor viewport. */
	UFUNCTION(CallInEditor, Category = "Lesions|Schedule")
	void ShowScheduleDay();

	UFUNCTION(CallInEditor, Category = "Lesions|Schedule")
	void ClearLesions();
#endif

protected:
	virtual void BeginPlay() override;

private:
	struct FLeafletRef
	{
		const ATomatoPlant* Plant = nullptr;
		UPrimitiveComponent* Component = nullptr;
	};

	TMap<int32, FLeafletRef> FindLeaflets() const;
	UMaterialInstanceDynamic* LeafletMaterial(UPrimitiveComponent* Leaflet);
	void DrawLesions(UTextureRenderTarget2D* Target, const TArray<const FLesionState*>& Lesions, const FVector2D& MmPerUv);

	UPROPERTY(Transient)
	FDayStateMsg DayState;

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UTextureRenderTarget2D>> RenderTargets;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UPrimitiveComponent>, TObjectPtr<UMaterialInstanceDynamic>> Materials;
};
