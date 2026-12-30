#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#include "MsgPack.h"
#include "ProtocolCodec.h"

#include <zmq.h>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	FString GoldenDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../greenhouse-edge/tests/protocol/golden")));
	}

	/** Golden files: each part as a little-endian uint32 length followed by its bytes (tools/write_protocol_golden.py). */
	bool UnpackParts(const TArray<uint8>& Data, FProtocolCodec::FParts& Out)
	{
		int64 Offset = 0;
		while (Offset < Data.Num())
		{
			if (Offset + 4 > Data.Num()) { return false; }
			const uint32 Size = uint32(Data[Offset]) | uint32(Data[Offset + 1]) << 8 | uint32(Data[Offset + 2]) << 16 | uint32(Data[Offset + 3]) << 24;
			Offset += 4;
			if (Offset + Size > Data.Num()) { return false; }
			Out.Emplace(Data.GetData() + Offset, int32(Size));
			Offset += Size;
		}
		return true;
	}

	bool LoadGolden(FAutomationTestBase& Test, const TCHAR* Name, FProtocolCodec::FParts& Out)
	{
		TArray<uint8> Data;
		const FString Path = FPaths::Combine(GoldenDir(), FString(Name) + TEXT(".bin"));
		if (!FFileHelper::LoadFileToArray(Data, *Path) || !UnpackParts(Data, Out))
		{
			Test.AddError(FString::Printf(TEXT("cannot read golden file %s"), *Path));
			return false;
		}
		return true;
	}

	/** Decode must fail, and its error must mention Expect. */
	void ExpectReject(FAutomationTestBase& Test, const TCHAR* What, const FProtocolCodec::FParts& Parts, const TCHAR* Expect)
	{
		FProtocolMessage Msg;
		FString Error;
		const bool bOk = FProtocolCodec::Decode(Parts, Msg, Error);
		Test.TestFalse(FString::Printf(TEXT("%s is rejected"), What), bOk);
		Test.TestTrue(FString::Printf(TEXT("%s: error '%s' mentions '%s'"), What, *Error, Expect), Error.Contains(Expect));
	}

	FProtocolCodec::FParts WithHeader(const TCHAR* Type, TFunctionRef<void(MsgPack::FWriter&)> Write)
	{
		FProtocolCodec::FParts Parts;
		const FTCHARToUTF8 TypeBytes(Type);
		Parts.Emplace(reinterpret_cast<const uint8*>(TypeBytes.Get()), TypeBytes.Length());
		TArray<uint8> Header;
		MsgPack::FWriter W(Header);
		Write(W);
		Parts.Add(MoveTemp(Header));
		Parts.AddDefaulted(2);
		return Parts;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeGoldenTest, "SimBridge.Protocol.Golden", TestFlags)
bool FSimBridgeGoldenTest::RunTest(const FString&)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(GoldenDir(), TEXT("*.bin")), true, false);
	Files.Sort();
	TestTrue(FString::Printf(TEXT("golden files found in %s"), *GoldenDir()), Files.Num() >= 9);

	TSet<FString> Types;
	for (const FString& File : Files)
	{
		const FString Name = FPaths::GetBaseFilename(File);
		FProtocolCodec::FParts Parts;
		if (!LoadGolden(*this, *Name, Parts)) { continue; }
		FProtocolMessage Msg;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("%s decodes (%s)"), *Name, *Error), FProtocolCodec::Decode(Parts, Msg, Error)))
		{
			AddError(Error);
			continue;
		}
		Types.Add(FProtocolCodec::TypeName(Msg));
		const FProtocolCodec::FParts Again = FProtocolCodec::Encode(Msg);
		TestEqual(FString::Printf(TEXT("%s part count"), *Name), Again.Num(), Parts.Num());
		for (int32 I = 0; I < FMath::Min(Again.Num(), Parts.Num()); ++I)
		{
			TestTrue(FString::Printf(TEXT("%s part %d re-encodes byte for byte (%d vs %d bytes)"), *Name, I, Again[I].Num(), Parts[I].Num()), Again[I] == Parts[I]);
		}
	}
	TestEqual(TEXT("every message type covered"), Types.Num(), 7);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeGoldenValuesTest, "SimBridge.Protocol.GoldenValues", TestFlags)
bool FSimBridgeGoldenValuesTest::RunTest(const FString&)
{
	FProtocolCodec::FParts Parts;
	FProtocolMessage Msg;
	FString Error;
	if (LoadGolden(*this, TEXT("ack"), Parts) && TestTrue(TEXT("ack decodes"), FProtocolCodec::Decode(Parts, Msg, Error)))
	{
		TestTrue(TEXT("ack type"), Msg.IsType<FAckMsg>());
		TestEqual(TEXT("ack frame_id"), Msg.Get<FAckMsg>().FrameId, int64(127));
	}
	Parts.Reset();
	if (LoadGolden(*this, TEXT("command"), Parts) && TestTrue(TEXT("command decodes"), FProtocolCodec::Decode(Parts, Msg, Error)))
	{
		const FCommandMsg& C = Msg.Get<FCommandMsg>();
		TestEqual(TEXT("command_id"), C.CommandId, int64(7));
		TestTrue(TEXT("arm target"), C.bHasArmTarget);
		TestTrue(TEXT("nozzle target"), C.bHasNozzleTarget);
		TestTrue(TEXT("spray"), C.bSpray);
		TestEqual(TEXT("duration"), C.SprayDurationS, 0.4);
	}
	Parts.Reset();
	if (LoadGolden(*this, TEXT("command_no_targets"), Parts) && TestTrue(TEXT("command_no_targets decodes"), FProtocolCodec::Decode(Parts, Msg, Error)))
	{
		const FCommandMsg& C = Msg.Get<FCommandMsg>();
		TestFalse(TEXT("no arm target"), C.bHasArmTarget);
		TestFalse(TEXT("no nozzle target"), C.bHasNozzleTarget);
		TestFalse(TEXT("no spray"), C.bSpray);
	}
	Parts.Reset();
	if (LoadGolden(*this, TEXT("frame"), Parts) && TestTrue(TEXT("frame decodes"), FProtocolCodec::Decode(Parts, Msg, Error)))
	{
		const FFrameMsg& F = Msg.Get<FFrameMsg>();
		TestEqual(TEXT("rgb size"), F.Rgb.Num(), F.RgbIntrinsics.Width * F.RgbIntrinsics.Height * 3);
		TestEqual(TEXT("depth size"), F.Depth.Num(), F.DepthIntrinsics.Width * F.DepthIntrinsics.Height);
		TestEqual(TEXT("depth blob little-endian"), int32(Parts[3][0]) | int32(Parts[3][1]) << 8, int32(F.Depth[0]));
	}
	Parts.Reset();
	if (LoadGolden(*this, TEXT("ground_truth"), Parts) && TestTrue(TEXT("ground_truth decodes"), FProtocolCodec::Decode(Parts, Msg, Error)))
	{
		const FGroundTruthMsg& G = Msg.Get<FGroundTruthMsg>();
		TestTrue(TEXT("stencil shape"), G.bHasStencil && G.StencilHeight == 4 && G.StencilWidth == 6);
		TestEqual(TEXT("stencil uint16 values"), G.Stencil.Num(), 24);
		bool bValues = G.Stencil.Num() == 24;
		for (int32 I = 0; bValues && I < 24; ++I)
		{
			bValues = G.Stencil[I] == uint16(I * 2731 % 65536); // write_protocol_golden.py: _image((4, 6), "uint16", 2731)
		}
		TestTrue(TEXT("stencil values above 255 (little-endian)"), bValues);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeRejectTest, "SimBridge.Protocol.Reject", TestFlags)
bool FSimBridgeRejectTest::RunTest(const FString&)
{
	FProtocolCodec::FParts Ack, Frame;
	if (!LoadGolden(*this, TEXT("ack"), Ack) || !LoadGolden(*this, TEXT("frame"), Frame)) { return false; }

	ExpectReject(*this, TEXT("wrong schema version"), WithHeader(TEXT("ack"), [](MsgPack::FWriter& W)
	{
		W.MapHeader(2); W.Str(TEXT("schema_version")); W.Int(1); W.Str(TEXT("frame_id")); W.Int(3);
	}), TEXT("schema_version"));

	ExpectReject(*this, TEXT("missing field"), WithHeader(TEXT("ack"), [](MsgPack::FWriter& W)
	{
		W.MapHeader(1); W.Str(TEXT("schema_version")); W.Int(SimBridgeProtocol::SchemaVersion);
	}), TEXT("frame_id"));

	ExpectReject(*this, TEXT("wrong field type"), WithHeader(TEXT("ack"), [](MsgPack::FWriter& W)
	{
		W.MapHeader(2); W.Str(TEXT("schema_version")); W.Int(SimBridgeProtocol::SchemaVersion); W.Str(TEXT("frame_id")); W.Str(TEXT("3"));
	}), TEXT("frame_id"));

	FProtocolCodec::FParts Parts = Ack;
	Parts[0] = {'b', 'o', 'g', 'u', 's'};
	ExpectReject(*this, TEXT("unknown type"), Parts, TEXT("unknown message type"));

	Parts = Ack;
	Parts.Pop();
	ExpectReject(*this, TEXT("three parts"), Parts, TEXT("parts"));

	Parts = Ack;
	Parts[1].Pop();
	ExpectReject(*this, TEXT("truncated header"), Parts, TEXT("msgpack"));

	Parts = Ack;
	Parts[1].Add(0xC0);
	ExpectReject(*this, TEXT("trailing header bytes"), Parts, TEXT("msgpack"));

	Parts = Frame;
	Parts[2].Pop();
	ExpectReject(*this, TEXT("short rgb blob"), Parts, TEXT("rgb"));

	Parts = Frame;
	Parts[3].Pop();
	ExpectReject(*this, TEXT("odd depth blob"), Parts, TEXT("depth"));

	FGroundTruthMsg Gt;
	Gt.FrameId = 3;
	Gt.bHasStencil = true;
	Gt.StencilHeight = 2;
	Gt.StencilWidth = 3;
	Gt.Stencil = {0, 1, 255, 256, 257, 65535};
	Parts = FProtocolCodec::Encode(Gt);
	TestEqual(TEXT("stencil blob is 2 bytes per pixel"), Parts[2].Num(), 12);
	TestTrue(TEXT("stencil blob little-endian"), Parts[2].Num() == 12 && Parts[2][6] == 0 && Parts[2][7] == 1 && Parts[2][10] == 255 && Parts[2][11] == 255);
	Parts[2].Pop();
	ExpectReject(*this, TEXT("odd stencil blob"), Parts, TEXT("stencil"));
	Parts = FProtocolCodec::Encode(Gt);
	Parts[2].SetNum(6); // a schema-2 (uint8) stencil
	ExpectReject(*this, TEXT("uint8 stencil blob"), Parts, TEXT("stencil"));

	FCommandMsg Bad;
	Bad.CommandId = 1;
	Bad.bHasArmTarget = true;
	Bad.ArmTarget.Orientation = FQuat(0, 0, 0, 2);
	ExpectReject(*this, TEXT("non-unit quaternion"), FProtocolCodec::Encode(Bad), TEXT("quaternion"));

	FCommandMsg NoDuration;
	NoDuration.CommandId = 2;
	NoDuration.bSpray = true;
	NoDuration.SprayDurationS = 0.0;
	ExpectReject(*this, TEXT("spray without duration"), FProtocolCodec::Encode(NoDuration), TEXT("spray_duration_s"));

	FDetectionsMsg Flipped;
	Flipped.FrameId = 1;
	FDetection& D = Flipped.Detections.AddDefaulted_GetRef();
	D.Box = FVector4(10, 10, 5, 20);
	D.Score = 0.5;
	D.Label = TEXT("lesion");
	ExpectReject(*this, TEXT("inverted box"), FProtocolCodec::Encode(Flipped), TEXT("box"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimBridgeZmqVersionTest, "SimBridge.Zmq.Version", TestFlags)
bool FSimBridgeZmqVersionTest::RunTest(const FString&)
{
	int Major = 0, Minor = 0, Patch = 0;
	zmq_version(&Major, &Minor, &Patch);
	const FString Version = FString::Printf(TEXT("%d.%d.%d"), Major, Minor, Patch);
	AddInfo(TEXT("libzmq ") + Version);
	UE_LOG(LogTemp, Display, TEXT("SimBridge.Zmq.Version: libzmq %s"), *Version);
	TestEqual(TEXT("libzmq version pinned by ThirdParty/zmq/build_mac.sh"), Version, FString(TEXT("4.3.5")));

	// A PUSH/PULL pair over inproc proves the static library works, not just links.
	void* Ctx = zmq_ctx_new();
	void* Push = zmq_socket(Ctx, ZMQ_PUSH);
	void* Pull = zmq_socket(Ctx, ZMQ_PULL);
	int Linger = 0;
	zmq_setsockopt(Push, ZMQ_LINGER, &Linger, sizeof(Linger));
	zmq_setsockopt(Pull, ZMQ_LINGER, &Linger, sizeof(Linger));
	TestEqual(TEXT("bind"), zmq_bind(Pull, "inproc://simbridge-test"), 0);
	TestEqual(TEXT("connect"), zmq_connect(Push, "inproc://simbridge-test"), 0);
	TestEqual(TEXT("send"), zmq_send(Push, "ping", 4, 0), 4);
	char Buf[8] = {};
	int Timeout = 1000;
	zmq_setsockopt(Pull, ZMQ_RCVTIMEO, &Timeout, sizeof(Timeout));
	TestEqual(TEXT("recv"), zmq_recv(Pull, Buf, sizeof(Buf), 0), 4);
	TestEqual(TEXT("payload"), FString(ANSI_TO_TCHAR(Buf)), FString(TEXT("ping")));
	zmq_close(Push);
	zmq_close(Pull);
	zmq_ctx_term(Ctx);
	return true;
}

#endif
