#pragma once

#include "CoreMinimal.h"
#include "ProtocolMessages.h"

/**
 * The sim's end of the ZeroMQ link (protocol/transport.py SimLink): binds PUSH on the sim->edge endpoint and
 * PULL on the edge->sim endpoint, LINGER 0, send high-water mark 100, send timeout 1 s. A receive thread owns
 * the PULL socket and queues decoded messages; Send and Receive are for one thread (the game thread).
 */
class SIMBRIDGE_API FSimBridgeLink
{
public:
	static constexpr int32 SendHighWaterMark = 100;
	static constexpr int32 SendTimeoutMs = 1000;

	// Null with OutError if a bind fails. Bind strings like tcp://*:5555, or tcp://127.0.0.1:* for any free port.
	static TUniquePtr<FSimBridgeLink> Bind(const FString& SimToEdge, const FString& EdgeToSim, FString& OutError);

	~FSimBridgeLink();

	/** Sends one message; false if no peer took it within SendTimeoutMs. */
	bool Send(const FProtocolMessage& Msg);

	/** Next queued message, waiting up to TimeoutS (0 = do not wait); false if none came. */
	bool Receive(FProtocolMessage& OutMsg, double TimeoutS);

	/** Bound endpoints as connect strings with real ports (tcp://127.0.0.1:5555). */
	const FString& SimToEdgeEndpoint() const { return SimToEdgeEndpointStr; }
	const FString& EdgeToSimEndpoint() const { return EdgeToSimEndpointStr; }

	/** Messages dropped because they did not decode (each one is logged). */
	int32 NumDecodeErrors() const;

private:
	class FReceiver;

	FSimBridgeLink() = default;

	void* Context = nullptr;
	void* Push = nullptr;
	void* Pull = nullptr;
	FString SimToEdgeEndpointStr;
	FString EdgeToSimEndpointStr;
	TUniquePtr<FReceiver> Receiver;
};
