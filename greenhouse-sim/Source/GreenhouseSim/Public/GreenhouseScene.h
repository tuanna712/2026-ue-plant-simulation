#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GreenhouseScene.generated.h"

class ADirectionalLight;
class ASkyLight;
class ATomatoPlant;

/**
 * Seeded per-run variation of the greenhouse (B1b.8): sun angle and cloudiness, and per plant leaf colour, age,
 * placement and (background plants only) droop. Seed 0 is the level as built; the same seed always gives the same
 * scene. Start the sim with -SceneSeed=N to pick one, else Seed is used.
 *
 * Plants with leaf ids only move as a whole and change colour, so their leaflet shapes and neighbours stay exactly as
 * exported to leaf_ids.json. Background plants are rebuilt with their own droop.
 */
UCLASS()
class GREENHOUSESIM_API AGreenhouseScene : public AActor
{
	GENERATED_BODY()

public:
	AGreenhouseScene();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	int32 Seed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TObjectPtr<ADirectionalLight> Sun;

	/** Light that stands in for the floor bounce; follows the sun's strength. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TObjectPtr<ADirectionalLight> FloorBounce;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TObjectPtr<ASkyLight> SkyLight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	FVector2D SunElevationDeg = FVector2D(25.0, 65.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges", meta = (ClampMin = "0", ClampMax = "1"))
	float MaxCloudiness = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	float DroopRange = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	float ShadeRange = 0.06f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	float YouthRange = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	float PlacementJitterCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Ranges")
	float YawJitterDeg = 20.f;

	/** The seed applied last (0 = as built). */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Scene")
	int32 AppliedSeed = 0;

	/** 0 clear .. 1 overcast, as applied. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Scene")
	float Cloudiness = 0.f;

	/** Applies NewSeed's variation on top of the level as built; 0 restores it. */
	UFUNCTION(BlueprintCallable, Category = "Scene")
	void ApplySeed(int32 NewSeed);

	/** -SceneSeed=N from the command line, else Fallback. */
	static int32 CommandLineSeed(int32 Fallback);

	/** A short text of the applied state (sun, cloudiness, plants), for logs and the same-seed test. */
	FString Describe() const;

protected:
	virtual void BeginPlay() override;

private:
	struct FPlantBaseline
	{
		TWeakObjectPtr<ATomatoPlant> Plant;
		FTransform Transform;
		float DroopScale = 1.f;
		float ShadeOffset = 0.f;
		float YouthOffset = 0.f;
	};

	void CaptureBaseline();

	bool bHasBaseline = false;
	FRotator SunRotation0 = FRotator::ZeroRotator;
	float SunIntensity0 = 0.f;
	float SunSourceAngle0 = 0.f;
	float BounceIntensity0 = 0.f;
	float SkyIntensity0 = 0.f;
	TArray<FPlantBaseline> Plants;
};
