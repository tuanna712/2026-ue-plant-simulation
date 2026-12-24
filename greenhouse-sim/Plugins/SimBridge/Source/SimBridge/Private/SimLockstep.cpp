#include "SimLockstep.h"

#include "SimBridgeLink.h"
#include "SimBridgeLog.h"

FSimLockstep::FSimLockstep(FSimBridgeLink& InLink, FCallbacks InCallbacks, double InAckTimeoutS)
	: Link(InLink)
	, Callbacks(MoveTemp(InCallbacks))
	, AckTimeoutS(InAckTimeoutS)
{
	check(Callbacks.MakeFrame);
}

FSimLockstep::EStep FSimLockstep::Step()
{
	FProtocolMessage Msg;
	if (!bHasDayState)
	{
		while (Link.Receive(Msg, 0.0))
		{
			Handle(Msg);
		}
		return bHasDayState ? Step() : EStep::WaitingForEdge;
	}

	if (!bPending)
	{
		if (!Callbacks.MakeFrame(FrameId, SimDay, PendingFrame, PendingGroundTruth))
		{
			return EStep::NoFrame;
		}
		PendingFrame.FrameId = FrameId;
		PendingFrame.SimDay = SimDay;
		PendingGroundTruth.FrameId = FrameId;
		bPending = true;
		SendPending();
	}

	while (true)
	{
		const double Left = LastHeard + AckTimeoutS - FPlatformTime::Seconds();
		if (Left <= 0.0)
		{
			UE_LOG(LogSimBridge, Warning, TEXT("no answer for frame %lld in %.1f s, resending"), FrameId, AckTimeoutS);
			++Resends;
			SendPending();
			return EStep::TimedOut;
		}
		if (!Link.Receive(Msg, Left))
		{
			continue;
		}
		LastHeard = FPlatformTime::Seconds();
		if (Handle(Msg))
		{
			++Acked;
			++FrameId;
			bPending = false;
			return EStep::Acked;
		}
	}
}

void FSimLockstep::SendPending()
{
	// The ground truth only makes sense after its frame, so skip it if the frame did not go out.
	if (!Link.Send(FProtocolMessage(TInPlaceType<FFrameMsg>(), PendingFrame)) ||
		!Link.Send(FProtocolMessage(TInPlaceType<FGroundTruthMsg>(), PendingGroundTruth)))
	{
		++SendFailures;
		UE_LOG(LogSimBridge, Verbose, TEXT("frame %lld: no edge took it, will resend"), FrameId);
	}
	LastHeard = FPlatformTime::Seconds();
}

bool FSimLockstep::Handle(const FProtocolMessage& Msg)
{
	if (const FAckMsg* Ack = Msg.TryGet<FAckMsg>())
	{
		if (bPending && Ack->FrameId == FrameId)
		{
			return true;
		}
		UE_LOG(LogSimBridge, Verbose, TEXT("ignoring ack %lld (waiting for %lld)"), Ack->FrameId, FrameId);
	}
	else if (const FDayStateMsg* Day = Msg.TryGet<FDayStateMsg>())
	{
		bHasDayState = true;
		SimDay = Day->SimDay;
		if (Callbacks.OnDayState) { Callbacks.OnDayState(*Day); }
	}
	else if (const FDetectionsMsg* Detections = Msg.TryGet<FDetectionsMsg>())
	{
		LastDetections = *Detections;
		if (Callbacks.OnDetections) { Callbacks.OnDetections(*Detections); }
	}
	else if (const FCommandMsg* Command = Msg.TryGet<FCommandMsg>())
	{
		++Commands;
		FCommandResultMsg Result;
		if (Callbacks.OnCommand)
		{
			Result = Callbacks.OnCommand(*Command);
		}
		else
		{
			Result.Detail = TEXT("commands not supported");
		}
		Result.CommandId = Command->CommandId;
		if (!Link.Send(FProtocolMessage(TInPlaceType<FCommandResultMsg>(), MoveTemp(Result))))
		{
			++SendFailures;
			UE_LOG(LogSimBridge, Warning, TEXT("command %lld: result not delivered"), Command->CommandId);
		}
	}
	else
	{
		UE_LOG(LogSimBridge, Warning, TEXT("ignoring a sim->edge message type from the edge"));
	}
	return false;
}
