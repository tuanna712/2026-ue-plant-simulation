#pragma once

#include "CoreMinimal.h"
#include "ProtocolMessages.h"

/**
 * Wire format of greenhouse-edge/py/protocol/codec.py: 4 parts [type (ASCII), header (msgpack map with
 * schema_version first, then the fields in messages.py order), blob0, blob1]. Encoding a decoded message gives
 * the same bytes as the Python encoder (checked against the files in tests/protocol/golden).
 */
struct SIMBRIDGE_API FProtocolCodec
{
	using FParts = TArray<TArray<uint8>>;

	static FParts Encode(const FFrameMsg& Msg);
	static FParts Encode(const FGroundTruthMsg& Msg);
	static FParts Encode(const FCommandResultMsg& Msg);
	static FParts Encode(const FDayStateMsg& Msg);
	static FParts Encode(const FAckMsg& Msg);
	static FParts Encode(const FDetectionsMsg& Msg);
	static FParts Encode(const FCommandMsg& Msg);
	static FParts Encode(const FProtocolMessage& Msg);

	/** False with OutError on anything the Python decoder rejects (and on wrong value types). */
	static bool Decode(const FParts& Parts, FProtocolMessage& OutMsg, FString& OutError);

	/** Wire type string ("frame", "ack", ...). */
	static const TCHAR* TypeName(const FProtocolMessage& Msg);
};
