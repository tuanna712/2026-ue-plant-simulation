#pragma once

#include "CoreMinimal.h"
#include "ProtocolMessages.h"

class FSimBridgeLink;

/**
 * Sim side of the lockstep (docs/protocol-spec.md "Order", same as fake_sim/app.py): wait for the first
 * day_state; then per frame send frame + ground_truth, answer commands, apply day states, and move on only when
 * the edge acks that frame. If the edge is silent for AckTimeoutS the same frame is sent again.
 * Step() blocks the calling thread for at most about AckTimeoutS (plus send timeouts) and never before the
 * first day_state, so the editor stays usable while no edge is running.
 */
class SIMBRIDGE_API FSimLockstep
{
public:
	struct FCallbacks
	{
		/** Fills the messages of one frame; false to try again on the next Step. Required. */
		TFunction<bool(int64 FrameId, int32 SimDay, FFrameMsg& OutFrame, FGroundTruthMsg& OutGroundTruth)> MakeFrame;
		/** Executes a command; the result is sent back. Unset: every command fails with "not supported". */
		TFunction<FCommandResultMsg(const FCommandMsg&)> OnCommand;
		TFunction<void(const FDayStateMsg&)> OnDayState;
		TFunction<void(const FDetectionsMsg&)> OnDetections;
	};

	enum class EStep : uint8
	{
		WaitingForEdge, // no day_state yet
		Acked,          // the frame was acked; the next Step sends a new one
		TimedOut,       // no answer within AckTimeoutS; the frame was sent again
		NoFrame,        // MakeFrame failed
	};

	FSimLockstep(FSimBridgeLink& InLink, FCallbacks InCallbacks, double InAckTimeoutS);

	EStep Step();

	bool HasDayState() const { return bHasDayState; }
	int32 GetSimDay() const { return SimDay; }
	/** Frame being sent or waited on. */
	int64 GetFrameId() const { return FrameId; }
	int32 NumAcked() const { return Acked; }
	int32 NumResends() const { return Resends; }
	int32 NumSendFailures() const { return SendFailures; }
	int32 NumCommands() const { return Commands; }
	/** Detections the edge sent for the last frame it answered (empty until then). */
	const FDetectionsMsg& GetLastDetections() const { return LastDetections; }
	/** Ground truth of the frame last sent (FrameId 0 and empty before the first frame). */
	const FGroundTruthMsg& GetLastGroundTruth() const { return PendingGroundTruth; }

private:
	/** Handles one edge message; true if it acks the pending frame. */
	bool Handle(const FProtocolMessage& Msg);
	void SendPending();

	FSimBridgeLink& Link;
	FCallbacks Callbacks;
	double AckTimeoutS;

	bool bHasDayState = false;
	int32 SimDay = 0;
	int64 FrameId = 0;
	bool bPending = false;
	FFrameMsg PendingFrame;
	FGroundTruthMsg PendingGroundTruth;
	double LastHeard = 0.0;

	int32 Acked = 0;
	int32 Resends = 0;
	int32 SendFailures = 0;
	int32 Commands = 0;
	FDetectionsMsg LastDetections;
};
