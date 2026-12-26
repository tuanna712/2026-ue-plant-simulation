#pragma once

#include "CoreMinimal.h"
#include "Misc/TVariant.h"
#include "ProtocolMessages.generated.h"

// Mirrors of greenhouse-edge/py/protocol/messages.py (schema_version 2), grouped in one header on purpose:
// field names, order and meaning follow the Python dataclasses; docs/protocol-spec.md is the reference.
// Values are wire values: ROS REP 103 world frame, meters, quaternions (x, y, z, w), image pixels with
// (0, 0) at the top-left corner. Real numbers are double so a decode / encode round trip is exact.

namespace SimBridgeProtocol
{
	constexpr int32 SchemaVersion = 3; // 3: stencil uint16
	constexpr int32 NumParts = 4;
}

/** Pose (protocol/geometry.py). */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FWirePose
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	FVector Position = FVector::ZeroVector;

	/** Unit quaternion (x, y, z, w). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	FQuat Orientation = FQuat::Identity;
};

/** Intrinsics (protocol/geometry.py): pinhole, no distortion. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FWireIntrinsics
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 Width = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 Height = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	double Fx = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	double Fy = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	double Cx = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	double Cy = 0.0;
};

UENUM(BlueprintType)
enum class ELesionStage : uint8
{
	Latent,     // infected, not visible yet: not drawn, no ground truth
	Active,     // visible and growing
	Controlled, // sprayed and stopped: drawn with a dried look
};

/** LesionState: one lesion on a sim day. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FLesionState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 LesionId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 PlantId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 LeafId = 0;

	/** Centre in the leaflet's UV space, 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	FVector2D Uv = FVector2D(0.5, 0.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	double RadiusMm = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	ELesionStage Stage = ELesionStage::Latent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	bool bSprayed = false;

	/** Drawn on the leaf and part of the ground truth. */
	bool IsVisible() const { return Stage != ELesionStage::Latent && RadiusMm > 0.0; }
};

/** LesionGT: ground truth for one lesion visible in a frame (pixels of the RGB image). */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FLesionGT
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int32 LesionId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int32 PlantId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int32 LeafId = 0;

	/** x_min, y_min, x_max, y_max. */
	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	FVector4 Box = FVector4(0, 0, 0, 0);

	/** Visible lesion area in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int32 SizePx = 0;
};

/** Detection: one detector box. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FDetection
{
	GENERATED_BODY()

	/** x_min, y_min, x_max, y_max in RGB pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	FVector4 Box = FVector4(0, 0, 0, 0);

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	double Score = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	FString Label;
};

// --------------------------------------------------------------------------- sim -> edge

/** FrameMsg ("frame"): one RGB-D capture. */
USTRUCT()
struct SIMBRIDGE_API FFrameMsg
{
	GENERATED_BODY()

	int64 FrameId = 0;
	int32 SimDay = 0;
	double SimTimeS = 0.0;
	/** RgbIntrinsics.Height * Width * 3, RGB order. */
	TArray<uint8> Rgb;
	/** DepthIntrinsics.Height * Width, mm, 0 = no depth (little-endian on the wire). */
	TArray<uint16> Depth;
	FWireIntrinsics RgbIntrinsics;
	FWireIntrinsics DepthIntrinsics;
	FWirePose RgbPose;
	FWirePose DepthPose;
};

/** GroundTruthMsg ("ground_truth"): ground truth for the frame with the same id. */
USTRUCT()
struct SIMBRIDGE_API FGroundTruthMsg
{
	GENERATED_BODY()

	int64 FrameId = 0;
	TArray<FLesionGT> Lesions;
	/** Optional leaf-id image (uint16 leaf ids, 0 = not a leaflet, StencilHeight x StencilWidth); stencil_shape is nil when bHasStencil is false. */
	bool bHasStencil = false;
	int32 StencilHeight = 0;
	int32 StencilWidth = 0;
	TArray<uint16> Stencil;
};

/** CommandResultMsg ("command_result"). */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FCommandResultMsg
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Protocol")
	int64 CommandId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Protocol")
	bool bOk = false;

	UPROPERTY(BlueprintReadWrite, Category = "Protocol")
	FString Detail;

	/** Lesions inside the spray footprint. */
	UPROPERTY(BlueprintReadWrite, Category = "Protocol")
	TArray<int64> HitLesionIds;
};

// --------------------------------------------------------------------------- edge -> sim

/** DayStateMsg ("day_state"): all lesions at the start of a sim day. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FDayStateMsg
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	int32 SimDay = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Protocol")
	TArray<FLesionState> Lesions;
};

/** AckMsg ("ack"): lockstep, frame FrameId is done. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FAckMsg
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int64 FrameId = 0;
};

/** DetectionsMsg ("detections"): detector output for a frame. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FDetectionsMsg
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int64 FrameId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	TArray<FDetection> Detections;
};

/** CommandMsg ("command"): move the arm and/or nozzle, optionally spray. */
USTRUCT(BlueprintType)
struct SIMBRIDGE_API FCommandMsg
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	int64 CommandId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	bool bHasArmTarget = false;

	/** End-effector target in the world. */
	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	FWirePose ArmTarget;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	bool bHasNozzleTarget = false;

	/** Nozzle aim in the world. */
	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	FWirePose NozzleTarget;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	bool bSpray = false;

	UPROPERTY(BlueprintReadOnly, Category = "Protocol")
	double SprayDurationS = 0.0;
};

/** Any decoded message. */
using FProtocolMessage = TVariant<FFrameMsg, FGroundTruthMsg, FCommandResultMsg, FDayStateMsg, FAckMsg, FDetectionsMsg, FCommandMsg>;
