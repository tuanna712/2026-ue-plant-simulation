#pragma once

#include "CoreMinimal.h"
#include "ProtocolMessages.h"

struct FSimCapture;
struct FSimIntrinsics;

/** Turns a camera capture into protocol messages (FrameMsg, GroundTruthMsg). */
struct GREENHOUSESIM_API FSimMessageBuilder
{
	/** ROS pose (meters, FTransform translation and rotation) -> wire pose with a normalized quaternion. */
	static FWirePose ToWirePose(const FTransform& RosPose);
	static FWireIntrinsics ToWireIntrinsics(const FSimIntrinsics& K);

	/** Depth is aligned to RGB, so both poses are the shared optical pose. */
	static FFrameMsg MakeFrame(const FSimCapture& Capture, int32 SimDay, double SimTimeS);
	static FGroundTruthMsg MakeGroundTruth(const FSimCapture& Capture, TArray<FLesionGT> Lesions);
};
