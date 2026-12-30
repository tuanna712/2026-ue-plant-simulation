#include "SimBridgeLink.h"

#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadSafeCounter.h"
#include "Containers/Queue.h"

#include "ProtocolCodec.h"
#include "SimBridgeLog.h"

#include <zmq.h>

namespace
{
	constexpr int32 PollMs = 50;

	FString ZmqError()
	{
		return UTF8_TO_TCHAR(zmq_strerror(zmq_errno()));
	}

	FString LastEndpoint(void* Socket)
	{
		char Buf[256] = {};
		size_t Size = sizeof(Buf);
		if (zmq_getsockopt(Socket, ZMQ_LAST_ENDPOINT, Buf, &Size) != 0)
		{
			return FString();
		}
		return FString(UTF8_TO_TCHAR(Buf)).Replace(TEXT("tcp://0.0.0.0:"), TEXT("tcp://127.0.0.1:"));
	}

	bool SetInt(void* Socket, int Option, int Value)
	{
		return zmq_setsockopt(Socket, Option, &Value, sizeof(Value)) == 0;
	}
}

/** Owns the PULL socket: polls it, decodes each multipart message and queues it for the game thread. */
class FSimBridgeLink::FReceiver final : public FRunnable
{
public:
	explicit FReceiver(void* InPull) : Pull(InPull)
	{
		Ready = FPlatformProcess::GetSynchEventFromPool(false);
		Thread.Reset(FRunnableThread::Create(this, TEXT("SimBridgeReceiver"), 0, TPri_AboveNormal));
	}

	virtual ~FReceiver() override
	{
		bStop = true;
		if (Thread)
		{
			Thread->WaitForCompletion();
		}
		Thread.Reset();
		FPlatformProcess::ReturnSynchEventToPool(Ready);
	}

	virtual uint32 Run() override
	{
		zmq_pollitem_t Item{Pull, 0, ZMQ_POLLIN, 0};
		while (!bStop)
		{
			const int N = zmq_poll(&Item, 1, PollMs);
			if (N <= 0 || !(Item.revents & ZMQ_POLLIN))
			{
				continue;
			}
			FProtocolCodec::FParts Parts;
			if (!ReceiveParts(Parts))
			{
				continue;
			}
			FProtocolMessage Msg;
			FString Error;
			if (FProtocolCodec::Decode(Parts, Msg, Error))
			{
				Queue.Enqueue(MoveTemp(Msg));
				Ready->Trigger();
			}
			else
			{
				DecodeErrors.Increment();
				UE_LOG(LogSimBridge, Warning, TEXT("dropped a message from the edge: %s"), *Error);
			}
		}
		return 0;
	}

	bool Dequeue(FProtocolMessage& Out) { return Queue.Dequeue(Out); }

	FEvent* Ready = nullptr;
	FThreadSafeCounter DecodeErrors;

private:
	bool ReceiveParts(FProtocolCodec::FParts& Out)
	{
		int More = 1;
		while (More)
		{
			zmq_msg_t Part;
			zmq_msg_init(&Part);
			if (zmq_msg_recv(&Part, Pull, ZMQ_DONTWAIT) < 0)
			{
				zmq_msg_close(&Part);
				return false;
			}
			Out.Emplace(static_cast<const uint8*>(zmq_msg_data(&Part)), int32(zmq_msg_size(&Part)));
			More = zmq_msg_more(&Part);
			zmq_msg_close(&Part);
		}
		return true;
	}

	void* Pull = nullptr;
	TAtomic<bool> bStop{false};
	TUniquePtr<FRunnableThread> Thread;
	TQueue<FProtocolMessage, EQueueMode::Spsc> Queue;
};

TUniquePtr<FSimBridgeLink> FSimBridgeLink::Bind(const FString& SimToEdge, const FString& EdgeToSim, FString& OutError)
{
	TUniquePtr<FSimBridgeLink> Link(new FSimBridgeLink());
	Link->Context = zmq_ctx_new();
	Link->Push = zmq_socket(Link->Context, ZMQ_PUSH);
	Link->Pull = zmq_socket(Link->Context, ZMQ_PULL);
	if (!Link->Push || !Link->Pull)
	{
		OutError = TEXT("cannot create sockets: ") + ZmqError();
		return nullptr;
	}
	SetInt(Link->Push, ZMQ_LINGER, 0);
	SetInt(Link->Pull, ZMQ_LINGER, 0);
	SetInt(Link->Push, ZMQ_SNDHWM, SendHighWaterMark);
	SetInt(Link->Push, ZMQ_SNDTIMEO, SendTimeoutMs);
	if (zmq_bind(Link->Push, TCHAR_TO_UTF8(*SimToEdge)) != 0)
	{
		OutError = FString::Printf(TEXT("cannot bind %s: %s"), *SimToEdge, *ZmqError());
		return nullptr;
	}
	if (zmq_bind(Link->Pull, TCHAR_TO_UTF8(*EdgeToSim)) != 0)
	{
		OutError = FString::Printf(TEXT("cannot bind %s: %s"), *EdgeToSim, *ZmqError());
		return nullptr;
	}
	Link->SimToEdgeEndpointStr = LastEndpoint(Link->Push);
	Link->EdgeToSimEndpointStr = LastEndpoint(Link->Pull);
	// Thread creation is a full memory barrier, so handing the PULL socket over is safe (zmq socket migration rule).
	Link->Receiver = MakeUnique<FReceiver>(Link->Pull);
	return Link;
}

FSimBridgeLink::~FSimBridgeLink()
{
	Receiver.Reset();
	if (Push) { zmq_close(Push); }
	if (Pull) { zmq_close(Pull); }
	if (Context) { zmq_ctx_term(Context); }
}

bool FSimBridgeLink::Send(const FProtocolMessage& Msg)
{
	const FProtocolCodec::FParts Parts = FProtocolCodec::Encode(Msg);
	for (int32 I = 0; I < Parts.Num(); ++I)
	{
		const int Flags = I + 1 < Parts.Num() ? ZMQ_SNDMORE : 0;
		if (zmq_send(Push, Parts[I].GetData(), Parts[I].Num(), Flags) < 0)
		{
			// Only the first part can block (a multipart message is queued whole), so nothing half-sent is left.
			UE_CLOG(I > 0, LogSimBridge, Error, TEXT("%s: part %d failed after part 0 was queued: %s"), FProtocolCodec::TypeName(Msg), I, *ZmqError());
			return false;
		}
	}
	return true;
}

bool FSimBridgeLink::Receive(FProtocolMessage& OutMsg, double TimeoutS)
{
	const double Deadline = FPlatformTime::Seconds() + TimeoutS;
	while (true)
	{
		if (Receiver->Dequeue(OutMsg))
		{
			return true;
		}
		const double Left = Deadline - FPlatformTime::Seconds();
		if (Left <= 0.0)
		{
			return false;
		}
		Receiver->Ready->Wait(FTimespan::FromSeconds(Left));
	}
}

int32 FSimBridgeLink::NumDecodeErrors() const
{
	return Receiver ? Receiver->DecodeErrors.GetValue() : 0;
}
