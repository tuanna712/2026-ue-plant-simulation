#include "GreenhouseScene.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TomatoPlant.h"

namespace
{
	// Overcast: the sun dims, the sky brightens, and shadows soften (a larger sun disc). Real overcast light is
	// darker still, but the D435 auto-exposes and the sim's exposure is fixed: the sky gain keeps an overcast frame
	// flatter, not much darker (LevelView test over 5 seeds).
	constexpr float CloudSunDim = 0.6f;
	constexpr float CloudSkyGain = 3.0f;
	constexpr float CloudBounceDim = 0.3f;
	constexpr float OvercastSourceAngleDeg = 15.f;
}

AGreenhouseScene::AGreenhouseScene()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

int32 AGreenhouseScene::CommandLineSeed(int32 Fallback)
{
	int32 Value = Fallback;
	FParse::Value(FCommandLine::Get(), TEXT("SceneSeed="), Value);
	return Value;
}

void AGreenhouseScene::BeginPlay()
{
	Super::BeginPlay();
	ApplySeed(CommandLineSeed(Seed));
	UE_LOG(LogTemp, Display, TEXT("GreenhouseScene: %s"), *Describe());
}

void AGreenhouseScene::CaptureBaseline()
{
	if (bHasBaseline)
	{
		return;
	}
	bHasBaseline = true;
	if (Sun)
	{
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
		SunRotation0 = Sun->GetActorRotation();
		SunIntensity0 = Light->Intensity;
		SunSourceAngle0 = Light->LightSourceAngle;
	}
	if (FloorBounce)
	{
		BounceIntensity0 = FloorBounce->GetLightComponent()->Intensity;
	}
	if (SkyLight)
	{
		SkyIntensity0 = SkyLight->GetLightComponent()->Intensity;
	}
	TArray<ATomatoPlant*> Found;
	for (TActorIterator<ATomatoPlant> It(GetWorld()); It; ++It)
	{
		Found.Add(*It);
	}
	// A fixed order (by id, background ids are unique too) so the same seed draws the same numbers per plant.
	Found.Sort([](const ATomatoPlant& A, const ATomatoPlant& B) { return A.GetPlantId() < B.GetPlantId(); });
	for (ATomatoPlant* Plant : Found)
	{
		Plants.Add({Plant, Plant->GetActorTransform(), Plant->DroopScale, Plant->ShadeOffset, Plant->YouthOffset});
	}
}

void AGreenhouseScene::ApplySeed(int32 NewSeed)
{
	CaptureBaseline();
	AppliedSeed = NewSeed;
	const bool bVary = NewSeed != 0;
	// Hashed: FRandomStream's first draws follow the seed almost linearly, so seeds 1, 2, 3 would look alike.
	FRandomStream Random(int32(HashCombine(GetTypeHash(NewSeed), 0x9E3779B9u)));

	Cloudiness = bVary ? Random.FRandRange(0.f, MaxCloudiness) : 0.f;
	if (Sun)
	{
		FRotator Rotation = SunRotation0;
		if (bVary)
		{
			Rotation.Pitch = -Random.FRandRange(SunElevationDeg.X, SunElevationDeg.Y);
			Rotation.Yaw = Random.FRandRange(0.f, 360.f);
		}
		Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable); // a stationary light cannot turn
		Sun->SetActorRotation(Rotation);
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
		Light->SetIntensity(SunIntensity0 * (1.f - CloudSunDim * Cloudiness));
		Light->LightSourceAngle = FMath::Lerp(SunSourceAngle0, OvercastSourceAngleDeg, Cloudiness);
		Light->MarkRenderStateDirty();
	}
	if (FloorBounce)
	{
		FloorBounce->GetLightComponent()->SetIntensity(BounceIntensity0 * (1.f - CloudBounceDim * Cloudiness));
	}
	if (SkyLight)
	{
		SkyLight->GetLightComponent()->SetIntensity(SkyIntensity0 * (1.f + CloudSkyGain * Cloudiness));
	}

	for (const FPlantBaseline& Base : Plants)
	{
		ATomatoPlant* Plant = Base.Plant.Get();
		// Draw every number even for a missing plant, so the others keep theirs.
		const float Droop = Random.FRandRange(-DroopRange, DroopRange);
		const float Shade = Random.FRandRange(-ShadeRange, ShadeRange);
		const float Youth = Random.FRandRange(-YouthRange, YouthRange);
		const FVector Offset(Random.FRandRange(-PlacementJitterCm, PlacementJitterCm), Random.FRandRange(-PlacementJitterCm, PlacementJitterCm), 0.0);
		const float Yaw = Random.FRandRange(-YawJitterDeg, YawJitterDeg);
		if (!Plant)
		{
			continue;
		}
		Plant->ShadeOffset = Base.ShadeOffset + (bVary ? Shade : 0.f);
		Plant->YouthOffset = Base.YouthOffset + (bVary ? Youth : 0.f);
		FTransform Transform = Base.Transform;
		if (bVary)
		{
			Transform.AddToTranslation(Offset);
			Transform.ConcatenateRotation(FRotator(0.0, Yaw, 0.0).Quaternion());
		}
		Plant->SetActorTransform(Transform);
		if (Plant->bBackground)
		{
			const float NewDroop = Base.DroopScale * (bVary ? 1.f + Droop : 1.f);
			if (NewDroop != Plant->DroopScale)
			{
				Plant->DroopScale = NewDroop;
				Plant->RebuildPlant();
				continue;
			}
		}
		Plant->ApplyShade();
	}
}

FString AGreenhouseScene::Describe() const
{
	FString Text;
	if (Sun)
	{
		const UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
		Text += FString::Printf(TEXT("seed %d: sun elevation %.2f yaw %.2f intensity %.3f, cloudiness %.3f"),
			AppliedSeed, -Sun->GetActorRotation().Pitch, Sun->GetActorRotation().Yaw, Light->Intensity, Cloudiness);
	}
	else
	{
		Text += FString::Printf(TEXT("seed %d: no sun, cloudiness %.3f"), AppliedSeed, Cloudiness);
	}
	int32 Shown = 0;
	for (const FPlantBaseline& Base : Plants)
	{
		const ATomatoPlant* Plant = Base.Plant.Get();
		if (Plant && !Plant->bBackground && Shown++ < 5)
		{
			const FVector P = Plant->GetActorLocation();
			Text += FString::Printf(TEXT("; plant %d at (%.2f, %.2f) yaw %.2f shade %.3f youth %.3f"), Plant->GetPlantId(), P.X, P.Y,
				Plant->GetActorRotation().Yaw, Plant->ShadeOffset, Plant->YouthOffset);
		}
	}
	return Text + FString::Printf(TEXT("; %d plants"), Plants.Num());
}
