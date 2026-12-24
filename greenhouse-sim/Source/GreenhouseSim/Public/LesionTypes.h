#pragma once

#include "CoreMinimal.h"
#include "LesionTypes.generated.h"

// Mirrors of the protocol messages used by the lesion system (greenhouse-edge/py/protocol/messages.py).
// Temporary home: they move to the SimBridge plugin (ProtocolMessages.h) in task B5.

UENUM(BlueprintType)
enum class ELesionStage : uint8
{
	Latent,     // infected, not visible yet: not drawn, no ground truth
	Active,     // visible and growing
	Controlled, // sprayed and stopped: drawn with a dried look
};

/** LesionState: one lesion on a sim day. */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLesionState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	int32 LesionId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	int32 PlantId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	int32 LeafId = 0;

	/** Centre in the leaflet's UV space, 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	FVector2D Uv = FVector2D(0.5, 0.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	float RadiusMm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	ELesionStage Stage = ELesionStage::Latent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	bool bSprayed = false;

	/** Drawn on the leaf and part of the ground truth. */
	bool IsVisible() const { return Stage != ELesionStage::Latent && RadiusMm > 0.f; }
};

/** DayStateMsg: all lesions at the start of a sim day. */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FDayStateMsg
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	int32 SimDay = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lesion")
	TArray<FLesionState> Lesions;
};

/** LesionGT: ground truth for one lesion visible in a frame (pixels of the RGB image). */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLesionGT
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lesion")
	int32 LesionId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Lesion")
	int32 PlantId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Lesion")
	int32 LeafId = 0;

	/** x_min, y_min, x_max, y_max in pixels; (0, 0) is the top-left corner of the image. */
	UPROPERTY(BlueprintReadOnly, Category = "Lesion")
	FVector4 Box = FVector4(0, 0, 0, 0);

	/** Visible lesion area in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "Lesion")
	int32 SizePx = 0;
};
