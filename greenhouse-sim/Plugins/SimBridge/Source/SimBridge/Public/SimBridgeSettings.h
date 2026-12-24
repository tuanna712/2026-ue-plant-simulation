#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "SimBridgeSettings.generated.h"

/**
 * Link to the edge app (Project Settings > Plugins > SimBridge; stored in Config/DefaultGame.ini). Endpoints and
 * timeout mirror the link section of greenhouse-edge/config/profiles/<profile>.yaml; keep them in step.
 * Command line: -NoSimBridge turns the link off, -SimBridgeQuitAfter=N quits after N acked frames.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "SimBridge"))
class SIMBRIDGE_API USimBridgeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Bind the link and run in lockstep with the edge when a level with a camera rig is played. */
	UPROPERTY(Config, EditAnywhere, Category = "Link")
	bool bEnabled = true;

	/** PUSH bind for frame, ground_truth, command_result. */
	UPROPERTY(Config, EditAnywhere, Category = "Link")
	FString SimToEdgeBind = TEXT("tcp://*:5555");

	/** PULL bind for day_state, ack, detections, command. */
	UPROPERTY(Config, EditAnywhere, Category = "Link")
	FString EdgeToSimBind = TEXT("tcp://*:5556");

	/** Resend the current frame when the edge has been silent this long (profile link.ack_timeout_s). */
	UPROPERTY(Config, EditAnywhere, Category = "Link", meta = (ClampMin = "0.05", Units = "s"))
	float AckTimeoutS = 5.f;

	/** Simulated time per lockstep frame is 1 / FixedFrameRate, whatever the wall time. */
	UPROPERTY(Config, EditAnywhere, Category = "Lockstep", meta = (ClampMin = "1", ClampMax = "240"))
	float FixedFrameRate = 30.f;
};
