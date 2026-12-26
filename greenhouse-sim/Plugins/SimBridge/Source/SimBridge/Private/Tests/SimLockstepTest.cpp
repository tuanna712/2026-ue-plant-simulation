#include "Async/Async.h"
#include "Misc/AutomationTest.h"

#include "ProtocolCodec.h"
#include "SimBridgeLink.h"
#include "SimLockstep.h"

#include <zmq.h>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags LockstepTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
	const TCHAR* AnyPort = TEXT("tcp://127.0.0.1:*");

	/** The edge's end, as protocol/transport.py EdgeLink: PULL connects to sim->edge, PUSH to edge->sim. */
	struct FTestEdge
	{
		void* Context = zmq_ctx_new();
		void* Pull = zmq_socket(Context, ZMQ_PULL);
		void* Push = zmq_socket(Context, ZMQ_PUSH);

		explicit FTestEdge(const FSimBridgeLink& Link)
		{
			int Zero = 0;
			zmq_setsockopt(Pull, ZMQ_LINGER, &Zero, sizeof(Zero));
			zmq_setsockopt(Push, ZMQ_LINGER, &Zero, sizeof(Zero));
			zmq_connect(Pull, TCHAR_TO_UTF8(*Link.SimToEdgeEndpoint()));
			zmq_connect(Push, TCHAR_TO_UTF8(*Link.EdgeToSimEndpoint()));
		}

		~FTestEdge()
		{
			zmq_close(Pull);
			zmq_close(Push);
			zmq_ctx_term(Context);
		}

		void SendRaw(const FProtocolCodec::FParts& Parts)
		{
			for (int32 I = 0; I < Parts.Num(); ++I)
			{
				zmq_send(Push, Parts[I].GetData(), Parts[I].Num(), I + 1 < Parts.Num() ? ZMQ_SNDMORE : 0);
			}
		}

		template <typename T>
		void Send(const T& Msg) { SendRaw(FProtocolCodec::Encode(Msg)); }

		bool Receive(FProtocolMessage& Out, int TimeoutMs = 3000)
		{
			zmq_pollitem_t Item{Pull, 0, ZMQ_POLLIN, 0};
			if (zmq_poll(&Item, 1, TimeoutMs) <= 0)
			{
				return false;
			}
			FProtocolCodec::FParts Parts;
			int More = 1;
			while (More)
			{
				zmq_msg_t Part;
				zmq_msg_init(&Part);
				zmq_msg_recv(&Part, Pull, 0);
				Parts.Emplace(static_cast<const uint8*>(zmq_msg_data(&Part)), int32(zmq_msg_size(&Part)));
				More = zmq_msg_more(&Part);
				zmq_msg_close(&Part);
			}
			FString Error;
			return FProtocolCodec::Decode(Parts, Out, Error);
		}
	};

	FDayStateMsg Day(int32 SimDay)
	{
		FDayStateMsg D;
		D.SimDay = SimDay;
		return D;
	}

	/** A tiny valid frame: 2x1 pixels. */
	bool MakeTinyFrame(int64 FrameId, int32 SimDay, FFrameMsg& Frame, FGroundTruthMsg& Gt)
	{
		FWireIntrinsics K;
		K.Width = 2;
		K.Height = 1;
		K.Fx = K.Fy = 1.0;
		K.Cx = 1.0;
		K.Cy = 0.5;
		Frame = FFrameMsg();
		Frame.SimTimeS = FrameId / 30.0;
		Frame.RgbIntrinsics = Frame.DepthIntrinsics = K;
		Frame.Rgb = {1, 2, 3, 4, 5, 6};
		Frame.Depth = {500, 0};
		Gt = FGroundTruthMsg();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeLinkLoopbackTest, "SimBridge.Link.Loopback", LockstepTestFlags)
bool FSimBridgeLinkLoopbackTest::RunTest(const FString&)
{
	FString Error;
	TUniquePtr<FSimBridgeLink> Link = FSimBridgeLink::Bind(AnyPort, AnyPort, Error);
	if (!TestTrue(FString::Printf(TEXT("bind (%s)"), *Error), Link.IsValid())) { return false; }
	TestTrue(TEXT("sim->edge endpoint has a real port"), Link->SimToEdgeEndpoint().StartsWith(TEXT("tcp://127.0.0.1:")) && !Link->SimToEdgeEndpoint().EndsWith(TEXT("*")));
	TestNotEqual(TEXT("two different ports"), Link->SimToEdgeEndpoint(), Link->EdgeToSimEndpoint());

	FTestEdge Edge(*Link);
	FAckMsg Ack;
	Ack.FrameId = 9;
	Edge.SendRaw({{'a', 'c', 'k'}, {0xC0}, {}, {}}); // header is nil, not a map: dropped
	Edge.Send(Ack);
	FProtocolMessage Msg;
	TestTrue(TEXT("ack arrives"), Link->Receive(Msg, 3.0));
	TestTrue(TEXT("it is an ack for frame 9"), Msg.IsType<FAckMsg>() && Msg.Get<FAckMsg>().FrameId == 9);
	TestEqual(TEXT("bad message counted, not queued"), Link->NumDecodeErrors(), 1);

	const double T0 = FPlatformTime::Seconds();
	TestFalse(TEXT("nothing else queued"), Link->Receive(Msg, 0.2));
	TestTrue(TEXT("Receive waits for its timeout"), FPlatformTime::Seconds() - T0 >= 0.19);

	FFrameMsg Frame;
	FGroundTruthMsg Gt;
	MakeTinyFrame(4, 2, Frame, Gt);
	Frame.FrameId = 4;
	TestTrue(TEXT("send frame"), Link->Send(FProtocolMessage(TInPlaceType<FFrameMsg>(), Frame)));
	TestTrue(TEXT("edge receives it"), Edge.Receive(Msg));
	TestTrue(TEXT("same frame back"), Msg.IsType<FFrameMsg>() && Msg.Get<FFrameMsg>().FrameId == 4 && Msg.Get<FFrameMsg>().Depth == Frame.Depth);

	TUniquePtr<FSimBridgeLink> Second = FSimBridgeLink::Bind(Link->SimToEdgeEndpoint(), AnyPort, Error);
	TestFalse(TEXT("binding a used port fails"), Second.IsValid());
	TestTrue(FString::Printf(TEXT("error names the endpoint: %s"), *Error), Error.Contains(Link->SimToEdgeEndpoint()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeLinkNoPeerTest, "SimBridge.Link.SendWithoutEdge", LockstepTestFlags)
bool FSimBridgeLinkNoPeerTest::RunTest(const FString&)
{
	FString Error;
	TUniquePtr<FSimBridgeLink> Link = FSimBridgeLink::Bind(AnyPort, AnyPort, Error);
	if (!TestTrue(TEXT("bind"), Link.IsValid())) { return false; }
	FAckMsg Ack; // the wrong direction for the sim, but the link does not care
	const double T0 = FPlatformTime::Seconds();
	TestFalse(TEXT("send fails with no edge connected"), Link->Send(FProtocolMessage(TInPlaceType<FAckMsg>(), Ack)));
	const double Took = FPlatformTime::Seconds() - T0;
	TestTrue(FString::Printf(TEXT("after the 1 s send timeout (%.2f s)"), Took), Took > 0.9 && Took < 3.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeLockstepTest, "SimBridge.Lockstep.FakeEdge", LockstepTestFlags)
bool FSimBridgeLockstepTest::RunTest(const FString&)
{
	FString Error;
	TUniquePtr<FSimBridgeLink> Link = FSimBridgeLink::Bind(AnyPort, AnyPort, Error);
	if (!TestTrue(TEXT("bind"), Link.IsValid())) { return false; }

	TArray<int32> DaysApplied;
	int32 DetectionsSeen = 0;
	FSimLockstep::FCallbacks Callbacks;
	Callbacks.MakeFrame = &MakeTinyFrame;
	Callbacks.OnDayState = [&DaysApplied](const FDayStateMsg& D) { DaysApplied.Add(D.SimDay); };
	Callbacks.OnDetections = [&DetectionsSeen](const FDetectionsMsg&) { ++DetectionsSeen; };
	Callbacks.OnCommand = [](const FCommandMsg& C)
	{
		FCommandResultMsg R;
		R.bOk = true;
		R.Detail = TEXT("done");
		R.HitLesionIds = {C.CommandId + 1};
		return R;
	};
	constexpr double AckTimeoutS = 0.3;
	FSimLockstep Lockstep(*Link, Callbacks, AckTimeoutS);

	const double T0 = FPlatformTime::Seconds();
	TestEqual(TEXT("no edge yet: waiting"), Lockstep.Step(), FSimLockstep::EStep::WaitingForEdge);
	TestTrue(TEXT("waiting does not block"), FPlatformTime::Seconds() - T0 < 0.05);

	// The edge (its own thread): day 3; drop frame 0 once; command on frame 1; day 4 before acking frame 2.
	struct FSeen { TArray<int64> FrameIds; TArray<int32> FrameDays; TArray<int64> GtIds; FCommandResultMsg Result; bool bResult = false; };
	FSeen Seen;
	TFuture<void> EdgeDone = Async(EAsyncExecution::Thread, [&Link, &Seen]()
	{
		FTestEdge Edge(*Link);
		FPlatformProcess::Sleep(0.1f); // let the connects finish before the first send
		Edge.Send(Day(3));
		bool bDropped = false;
		FProtocolMessage Msg;
		while (Seen.GtIds.Num() < 5 && Edge.Receive(Msg))
		{
			if (const FFrameMsg* F = Msg.TryGet<FFrameMsg>())
			{
				Seen.FrameIds.Add(F->FrameId);
				Seen.FrameDays.Add(F->SimDay);
				continue;
			}
			if (Msg.IsType<FCommandResultMsg>())
			{
				Seen.Result = Msg.Get<FCommandResultMsg>();
				Seen.bResult = true;
				continue;
			}
			const FGroundTruthMsg* Gt = Msg.TryGet<FGroundTruthMsg>();
			if (!Gt) { continue; }
			const int64 Id = Gt->FrameId;
			Seen.GtIds.Add(Id);
			if (Id == 0 && !bDropped)
			{
				bDropped = true; // as if the edge missed it: the sim must resend
				continue;
			}
			FDetectionsMsg D;
			D.FrameId = Id;
			Edge.Send(D);
			if (Id == 1)
			{
				FCommandMsg C;
				C.CommandId = 41;
				Edge.Send(C);
			}
			if (Id == 2)
			{
				Edge.Send(Day(4));
			}
			FAckMsg A;
			A.FrameId = Id;
			Edge.Send(A);
		}
	});

	TArray<FSimLockstep::EStep> Steps;
	for (int32 I = 0; I < 200 && Lockstep.NumAcked() < 4; ++I)
	{
		const FSimLockstep::EStep S = Lockstep.Step();
		if (S != FSimLockstep::EStep::WaitingForEdge) { Steps.Add(S); }
		if (S == FSimLockstep::EStep::WaitingForEdge) { FPlatformProcess::Sleep(0.01f); }
	}
	EdgeDone.Wait();

	TestEqual(TEXT("four frames acked"), Lockstep.NumAcked(), 4);
	TestEqual(TEXT("one resend (frame 0 dropped once)"), Lockstep.NumResends(), 1);
	TestEqual(TEXT("steps: timeout, then four acks"), Steps, TArray<FSimLockstep::EStep>{FSimLockstep::EStep::TimedOut, FSimLockstep::EStep::Acked, FSimLockstep::EStep::Acked, FSimLockstep::EStep::Acked, FSimLockstep::EStep::Acked});
	TestEqual(TEXT("frames the edge saw"), Seen.FrameIds, TArray<int64>{0, 0, 1, 2, 3});
	TestEqual(TEXT("ground truth follows each frame"), Seen.GtIds, Seen.FrameIds);
	TestEqual(TEXT("frame sim_day follows the day states"), Seen.FrameDays, TArray<int32>{3, 3, 3, 3, 4});
	TestEqual(TEXT("day states applied"), DaysApplied, TArray<int32>{3, 4});
	TestEqual(TEXT("detections delivered"), DetectionsSeen, 4);
	TestEqual(TEXT("commands"), Lockstep.NumCommands(), 1);
	TestTrue(TEXT("command result reached the edge"), Seen.bResult);
	TestEqual(TEXT("result id"), Seen.Result.CommandId, int64(41));
	TestEqual(TEXT("result hits"), Seen.Result.HitLesionIds, TArray<int64>{42});
	TestEqual(TEXT("sim day"), Lockstep.GetSimDay(), 4);
	TestEqual(TEXT("next frame"), Lockstep.GetFrameId(), int64(4));
	TestEqual(TEXT("last detections"), Lockstep.GetLastDetections().FrameId, int64(3));
	return true;
}

#endif
