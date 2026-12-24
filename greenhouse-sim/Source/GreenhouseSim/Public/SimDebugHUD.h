#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SimDebugHUD.generated.h"

/**
 * Debug overlay while playing: the camera rig's RGB view in a corner with the edge's detections (green, with
 * score) and the lesion ground truth (yellow) of the frame, and a status line (frame, day, acks, resends).
 * Console: sim.DebugOverlay 0 hides it.
 */
UCLASS()
class GREENHOUSESIM_API ASimDebugHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Image box (x_min, y_min, x_max, y_max px) -> screen rectangle (min, max) for an image drawn at Origin with Scale. */
	static FBox2D ImageBoxToScreen(const FVector4& Box, const FVector2D& Origin, double Scale);

	/** Largest scale that fits an image of ImageWidth into MaxFraction of the screen width, never above 1. */
	static double FitScale(int32 ImageWidth, double ScreenWidth, double MaxFraction = 0.5);

	static constexpr double Margin = 16.0;
};
