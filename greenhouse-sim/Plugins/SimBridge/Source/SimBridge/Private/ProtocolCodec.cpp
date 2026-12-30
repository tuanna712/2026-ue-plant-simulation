#include "ProtocolCodec.h"

#include "MsgPack.h"

using MsgPack::EType;
using MsgPack::FValue;
using MsgPack::FWriter;

namespace
{
	// ------------------------------------------------------------------ encoding

	FProtocolCodec::FParts Parts(const TCHAR* Type, TArray<uint8>&& Header, TArray<uint8>&& Blob0 = {}, TArray<uint8>&& Blob1 = {})
	{
		FProtocolCodec::FParts Out;
		const FTCHARToUTF8 TypeBytes(Type);
		Out.Emplace(reinterpret_cast<const uint8*>(TypeBytes.Get()), TypeBytes.Length());
		Out.Add(MoveTemp(Header));
		Out.Add(MoveTemp(Blob0));
		Out.Add(MoveTemp(Blob1));
		return Out;
	}

	/** Starts a header map with NumFields message fields after schema_version. */
	void BeginHeader(FWriter& W, uint32 NumFields)
	{
		W.MapHeader(NumFields + 1);
		W.Str(TEXT("schema_version"));
		W.Int(SimBridgeProtocol::SchemaVersion);
	}

	void WriteBox(FWriter& W, const FVector4& Box)
	{
		W.ArrayHeader(4);
		W.Double(Box.X);
		W.Double(Box.Y);
		W.Double(Box.Z);
		W.Double(Box.W);
	}

	void WritePose(FWriter& W, const FWirePose& Pose)
	{
		W.MapHeader(2);
		W.Str(TEXT("position"));
		W.ArrayHeader(3);
		W.Double(Pose.Position.X);
		W.Double(Pose.Position.Y);
		W.Double(Pose.Position.Z);
		W.Str(TEXT("orientation"));
		W.ArrayHeader(4);
		W.Double(Pose.Orientation.X);
		W.Double(Pose.Orientation.Y);
		W.Double(Pose.Orientation.Z);
		W.Double(Pose.Orientation.W);
	}

	void WriteOptionalPose(FWriter& W, bool bHas, const FWirePose& Pose)
	{
		if (bHas) { WritePose(W, Pose); } else { W.Nil(); }
	}

	void WriteIntrinsics(FWriter& W, const FWireIntrinsics& K)
	{
		W.MapHeader(6);
		W.Str(TEXT("width")); W.Int(K.Width);
		W.Str(TEXT("height")); W.Int(K.Height);
		W.Str(TEXT("fx")); W.Double(K.Fx);
		W.Str(TEXT("fy")); W.Double(K.Fy);
		W.Str(TEXT("cx")); W.Double(K.Cx);
		W.Str(TEXT("cy")); W.Double(K.Cy);
	}

	const TCHAR* StageName(ELesionStage Stage)
	{
		switch (Stage)
		{
		case ELesionStage::Active: return TEXT("active");
		case ELesionStage::Controlled: return TEXT("controlled");
		default: return TEXT("latent");
		}
	}

	// ------------------------------------------------------------------ decoding

	/** Typed access to a header map; the first problem is kept in Error with the field path. */
	struct FFields
	{
		const FValue& Map;
		FString Context;
		FString& Error;

		bool Fail(const FString& Message) const
		{
			if (Error.IsEmpty())
			{
				Error = Context + TEXT(": ") + Message;
			}
			return false;
		}

		const FValue* Get(const TCHAR* Key) const
		{
			const FValue* V = Map.Find(Key);
			if (!V)
			{
				Fail(FString::Printf(TEXT("missing field '%s'"), Key));
			}
			return V;
		}

		bool Int(const TCHAR* Key, int64& Out) const
		{
			const FValue* V = Get(Key);
			if (!V) { return false; }
			if (V->Type != EType::Int) { return Fail(FString::Printf(TEXT("'%s' must be an int"), Key)); }
			Out = V->Int;
			return true;
		}

		bool Int32(const TCHAR* Key, int32& Out) const
		{
			int64 Wide = 0;
			if (!Int(Key, Wide)) { return false; }
			if (Wide < MIN_int32 || Wide > MAX_int32) { return Fail(FString::Printf(TEXT("'%s' out of int32 range"), Key)); }
			Out = int32(Wide);
			return true;
		}

		bool Number(const TCHAR* Key, double& Out) const
		{
			const FValue* V = Get(Key);
			if (!V) { return false; }
			return V->AsNumber(Out) || Fail(FString::Printf(TEXT("'%s' must be a number"), Key));
		}

		bool Bool(const TCHAR* Key, bool& Out) const
		{
			const FValue* V = Get(Key);
			if (!V) { return false; }
			if (V->Type != EType::Bool) { return Fail(FString::Printf(TEXT("'%s' must be a bool"), Key)); }
			Out = V->bBool;
			return true;
		}

		bool Str(const TCHAR* Key, FString& Out) const
		{
			const FValue* V = Get(Key);
			if (!V) { return false; }
			if (V->Type != EType::Str) { return Fail(FString::Printf(TEXT("'%s' must be a string"), Key)); }
			Out = V->Str;
			return true;
		}

		/** Array field; Count < 0 accepts any length. */
		const FValue* Array(const TCHAR* Key, int32 Count = -1) const
		{
			const FValue* V = Get(Key);
			if (!V) { return nullptr; }
			if (V->Type != EType::Array || (Count >= 0 && V->Array.Num() != Count))
			{
				Fail(Count >= 0 ? FString::Printf(TEXT("'%s' must be a list of %d"), Key, Count) : FString::Printf(TEXT("'%s' must be a list"), Key));
				return nullptr;
			}
			return V;
		}

		FFields Sub(const FValue& Value, const FString& Name) const
		{
			return FFields{Value, Context + TEXT(".") + Name, Error};
		}
	};

	bool Numbers(const FFields& F, const TCHAR* Key, int32 Count, double* Out)
	{
		const FValue* List = F.Array(Key, Count);
		if (!List) { return false; }
		for (int32 I = 0; I < Count; ++I)
		{
			if (!List->Array[I].AsNumber(Out[I]))
			{
				return F.Fail(FString::Printf(TEXT("'%s' must hold numbers"), Key));
			}
		}
		return true;
	}

	bool ReadMap(const FFields& Parent, const FValue& Value, const FString& Name, TFunctionRef<bool(const FFields&)> Read)
	{
		if (Value.Type != EType::Map)
		{
			return Parent.Fail(FString::Printf(TEXT("'%s' must be a map"), *Name));
		}
		return Read(Parent.Sub(Value, Name));
	}

	bool ReadBox(const FFields& F, const TCHAR* Key, FVector4& Out)
	{
		double B[4];
		if (!Numbers(F, Key, 4, B)) { return false; }
		if (B[2] < B[0] || B[3] < B[1]) { return F.Fail(TEXT("box max must be >= min")); }
		Out = FVector4(B[0], B[1], B[2], B[3]);
		return true;
	}

	bool ReadPose(const FFields& F, FWirePose& Out)
	{
		double P[3], Q[4];
		if (!Numbers(F, TEXT("position"), 3, P) || !Numbers(F, TEXT("orientation"), 4, Q)) { return false; }
		const double Norm = FMath::Sqrt(Q[0] * Q[0] + Q[1] * Q[1] + Q[2] * Q[2] + Q[3] * Q[3]);
		if (FMath::Abs(Norm - 1.0) > 1e-3) { return F.Fail(FString::Printf(TEXT("orientation must be a unit quaternion, norm=%.4f"), Norm)); }
		Out.Position = FVector(P[0], P[1], P[2]);
		Out.Orientation = FQuat(Q[0], Q[1], Q[2], Q[3]);
		return true;
	}

	bool ReadPoseField(const FFields& F, const TCHAR* Key, FWirePose& Out)
	{
		const FValue* V = F.Get(Key);
		return V && ReadMap(F, *V, Key, [&Out](const FFields& S) { return ReadPose(S, Out); });
	}

	bool ReadOptionalPose(const FFields& F, const TCHAR* Key, bool& bHas, FWirePose& Out)
	{
		const FValue* V = F.Get(Key);
		if (!V) { return false; }
		bHas = V->Type != EType::Nil;
		return !bHas || ReadMap(F, *V, Key, [&Out](const FFields& S) { return ReadPose(S, Out); });
	}

	bool ReadIntrinsics(const FFields& F, const TCHAR* Key, FWireIntrinsics& K)
	{
		const FValue* V = F.Get(Key);
		return V && ReadMap(F, *V, Key, [&K](const FFields& S)
		{
			if (!S.Int32(TEXT("width"), K.Width) || !S.Int32(TEXT("height"), K.Height) || !S.Number(TEXT("fx"), K.Fx)
				|| !S.Number(TEXT("fy"), K.Fy) || !S.Number(TEXT("cx"), K.Cx) || !S.Number(TEXT("cy"), K.Cy))
			{
				return false;
			}
			if (K.Width <= 0 || K.Height <= 0) { return S.Fail(TEXT("width and height must be positive")); }
			if (K.Fx <= 0 || K.Fy <= 0) { return S.Fail(TEXT("focal lengths must be positive")); }
			return true;
		});
	}

	/** Each element of a list field must be a map read by Read. */
	bool ReadList(const FFields& F, const TCHAR* Key, TFunctionRef<bool(const FFields&, int32)> Read)
	{
		const FValue* List = F.Array(Key);
		if (!List) { return false; }
		for (int32 I = 0; I < List->Array.Num(); ++I)
		{
			const FString Name = FString::Printf(TEXT("%s[%d]"), Key, I);
			if (!ReadMap(F, List->Array[I], Name, [&](const FFields& S) { return Read(S, I); }))
			{
				return false;
			}
		}
		return true;
	}

	bool CheckBlob(const FFields& F, const TArray<uint8>& Blob, int64 Expected, const TCHAR* Name)
	{
		return Blob.Num() == Expected
			|| F.Fail(FString::Printf(TEXT("%s: expected %lld bytes, got %d"), Name, Expected, Blob.Num()));
	}

	bool DecodeFrame(const FFields& F, const FProtocolCodec::FParts& P, FFrameMsg& M)
	{
		if (!F.Int(TEXT("frame_id"), M.FrameId) || !F.Int32(TEXT("sim_day"), M.SimDay) || !F.Number(TEXT("sim_time_s"), M.SimTimeS)
			|| !ReadIntrinsics(F, TEXT("rgb_intrinsics"), M.RgbIntrinsics) || !ReadIntrinsics(F, TEXT("depth_intrinsics"), M.DepthIntrinsics)
			|| !ReadPoseField(F, TEXT("rgb_pose"), M.RgbPose) || !ReadPoseField(F, TEXT("depth_pose"), M.DepthPose))
		{
			return false;
		}
		const FWireIntrinsics& Ri = M.RgbIntrinsics;
		const FWireIntrinsics& Di = M.DepthIntrinsics;
		if (!CheckBlob(F, P[2], int64(Ri.Width) * Ri.Height * 3, TEXT("rgb")) || !CheckBlob(F, P[3], int64(Di.Width) * Di.Height * 2, TEXT("depth")))
		{
			return false;
		}
		M.Rgb = P[2];
		M.Depth.SetNumUninitialized(Di.Width * Di.Height);
		for (int32 I = 0; I < M.Depth.Num(); ++I)
		{
			M.Depth[I] = uint16(P[3][2 * I] | (P[3][2 * I + 1] << 8)); // little-endian
		}
		return true;
	}

	bool DecodeGroundTruth(const FFields& F, const FProtocolCodec::FParts& P, FGroundTruthMsg& M)
	{
		if (!F.Int(TEXT("frame_id"), M.FrameId))
		{
			return false;
		}
		if (!ReadList(F, TEXT("lesions"), [&M](const FFields& S, int32)
			{
				FLesionGT& L = M.Lesions.AddDefaulted_GetRef();
				return S.Int32(TEXT("lesion_id"), L.LesionId) && S.Int32(TEXT("plant_id"), L.PlantId) && S.Int32(TEXT("leaf_id"), L.LeafId)
					&& ReadBox(S, TEXT("box"), L.Box) && S.Int32(TEXT("size_px"), L.SizePx);
			}))
		{
			return false;
		}
		const FValue* Shape = F.Get(TEXT("stencil_shape"));
		if (!Shape) { return false; }
		M.bHasStencil = Shape->Type != EType::Nil;
		if (!M.bHasStencil)
		{
			return true;
		}
		const FValue* Dims = F.Array(TEXT("stencil_shape"), 2);
		if (!Dims || Dims->Array[0].Type != EType::Int || Dims->Array[1].Type != EType::Int
			|| Dims->Array[0].Int < 0 || Dims->Array[1].Int < 0 || Dims->Array[0].Int > MAX_int32 || Dims->Array[1].Int > MAX_int32)
		{
			return F.Fail(TEXT("stencil_shape must be nil or [height, width]"));
		}
		M.StencilHeight = int32(Dims->Array[0].Int);
		M.StencilWidth = int32(Dims->Array[1].Int);
		if (!CheckBlob(F, P[2], int64(M.StencilHeight) * M.StencilWidth * 2, TEXT("stencil")))
		{
			return false;
		}
		M.Stencil.SetNumUninitialized(M.StencilHeight * M.StencilWidth);
		for (int32 I = 0; I < M.Stencil.Num(); ++I)
		{
			M.Stencil[I] = uint16(P[2][2 * I] | (P[2][2 * I + 1] << 8)); // little-endian
		}
		return true;
	}

	bool DecodeCommandResult(const FFields& F, FCommandResultMsg& M)
	{
		if (!F.Int(TEXT("command_id"), M.CommandId) || !F.Bool(TEXT("ok"), M.bOk) || !F.Str(TEXT("detail"), M.Detail))
		{
			return false;
		}
		const FValue* Ids = F.Array(TEXT("hit_lesion_ids"));
		if (!Ids) { return false; }
		for (const FValue& Id : Ids->Array)
		{
			if (Id.Type != EType::Int) { return F.Fail(TEXT("hit_lesion_ids must hold ints")); }
			M.HitLesionIds.Add(Id.Int);
		}
		return true;
	}

	bool DecodeDayState(const FFields& F, FDayStateMsg& M)
	{
		return F.Int32(TEXT("sim_day"), M.SimDay) && ReadList(F, TEXT("lesions"), [&M](const FFields& S, int32)
		{
			FLesionState& L = M.Lesions.AddDefaulted_GetRef();
			double Uv[2];
			FString Stage;
			if (!S.Int32(TEXT("lesion_id"), L.LesionId) || !S.Int32(TEXT("plant_id"), L.PlantId) || !S.Int32(TEXT("leaf_id"), L.LeafId)
				|| !Numbers(S, TEXT("uv"), 2, Uv) || !S.Number(TEXT("radius_mm"), L.RadiusMm) || !S.Str(TEXT("stage"), Stage)
				|| !S.Bool(TEXT("sprayed"), L.bSprayed))
			{
				return false;
			}
			if (Uv[0] < 0 || Uv[0] > 1 || Uv[1] < 0 || Uv[1] > 1) { return S.Fail(TEXT("uv must be in [0, 1]")); }
			if (L.RadiusMm < 0) { return S.Fail(TEXT("radius_mm must be >= 0")); }
			L.Uv = FVector2D(Uv[0], Uv[1]);
			if (Stage == TEXT("latent")) { L.Stage = ELesionStage::Latent; }
			else if (Stage == TEXT("active")) { L.Stage = ELesionStage::Active; }
			else if (Stage == TEXT("controlled")) { L.Stage = ELesionStage::Controlled; }
			else { return S.Fail(FString::Printf(TEXT("unknown stage '%s'"), *Stage)); }
			return true;
		});
	}

	bool DecodeDetections(const FFields& F, FDetectionsMsg& M)
	{
		return F.Int(TEXT("frame_id"), M.FrameId) && ReadList(F, TEXT("detections"), [&M](const FFields& S, int32)
		{
			FDetection& D = M.Detections.AddDefaulted_GetRef();
			return ReadBox(S, TEXT("box"), D.Box) && S.Number(TEXT("score"), D.Score) && S.Str(TEXT("label"), D.Label);
		});
	}

	bool DecodeCommand(const FFields& F, FCommandMsg& M)
	{
		if (!F.Int(TEXT("command_id"), M.CommandId) || !ReadOptionalPose(F, TEXT("arm_target"), M.bHasArmTarget, M.ArmTarget)
			|| !ReadOptionalPose(F, TEXT("nozzle_target"), M.bHasNozzleTarget, M.NozzleTarget) || !F.Bool(TEXT("spray"), M.bSpray)
			|| !F.Number(TEXT("spray_duration_s"), M.SprayDurationS))
		{
			return false;
		}
		if (M.bSpray && M.SprayDurationS <= 0) { return F.Fail(TEXT("spray=true needs spray_duration_s > 0")); }
		if (M.SprayDurationS < 0) { return F.Fail(TEXT("spray_duration_s must be >= 0")); }
		return true;
	}
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FFrameMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 7);
	W.Str(TEXT("frame_id")); W.Int(M.FrameId);
	W.Str(TEXT("sim_day")); W.Int(M.SimDay);
	W.Str(TEXT("sim_time_s")); W.Double(M.SimTimeS);
	W.Str(TEXT("rgb_intrinsics")); WriteIntrinsics(W, M.RgbIntrinsics);
	W.Str(TEXT("depth_intrinsics")); WriteIntrinsics(W, M.DepthIntrinsics);
	W.Str(TEXT("rgb_pose")); WritePose(W, M.RgbPose);
	W.Str(TEXT("depth_pose")); WritePose(W, M.DepthPose);
	TArray<uint8> Depth;
	Depth.SetNumUninitialized(M.Depth.Num() * 2);
	for (int32 I = 0; I < M.Depth.Num(); ++I)
	{
		Depth[2 * I] = uint8(M.Depth[I] & 0xFF);
		Depth[2 * I + 1] = uint8(M.Depth[I] >> 8);
	}
	return Parts(TEXT("frame"), MoveTemp(H), TArray<uint8>(M.Rgb), MoveTemp(Depth));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FGroundTruthMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 3);
	W.Str(TEXT("frame_id")); W.Int(M.FrameId);
	W.Str(TEXT("lesions"));
	W.ArrayHeader(M.Lesions.Num());
	for (const FLesionGT& L : M.Lesions)
	{
		W.MapHeader(5);
		W.Str(TEXT("lesion_id")); W.Int(L.LesionId);
		W.Str(TEXT("plant_id")); W.Int(L.PlantId);
		W.Str(TEXT("leaf_id")); W.Int(L.LeafId);
		W.Str(TEXT("box")); WriteBox(W, L.Box);
		W.Str(TEXT("size_px")); W.Int(L.SizePx);
	}
	W.Str(TEXT("stencil_shape"));
	if (M.bHasStencil)
	{
		W.ArrayHeader(2);
		W.Int(M.StencilHeight);
		W.Int(M.StencilWidth);
		TArray<uint8> Stencil;
		Stencil.SetNumUninitialized(M.Stencil.Num() * 2);
		for (int32 I = 0; I < M.Stencil.Num(); ++I)
		{
			Stencil[2 * I] = uint8(M.Stencil[I] & 0xFF);
			Stencil[2 * I + 1] = uint8(M.Stencil[I] >> 8);
		}
		return Parts(TEXT("ground_truth"), MoveTemp(H), MoveTemp(Stencil));
	}
	W.Nil();
	return Parts(TEXT("ground_truth"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FCommandResultMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 4);
	W.Str(TEXT("command_id")); W.Int(M.CommandId);
	W.Str(TEXT("ok")); W.Bool(M.bOk);
	W.Str(TEXT("detail")); W.Str(M.Detail);
	W.Str(TEXT("hit_lesion_ids"));
	W.ArrayHeader(M.HitLesionIds.Num());
	for (int64 Id : M.HitLesionIds)
	{
		W.Int(Id);
	}
	return Parts(TEXT("command_result"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FDayStateMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 2);
	W.Str(TEXT("sim_day")); W.Int(M.SimDay);
	W.Str(TEXT("lesions"));
	W.ArrayHeader(M.Lesions.Num());
	for (const FLesionState& L : M.Lesions)
	{
		W.MapHeader(7);
		W.Str(TEXT("lesion_id")); W.Int(L.LesionId);
		W.Str(TEXT("plant_id")); W.Int(L.PlantId);
		W.Str(TEXT("leaf_id")); W.Int(L.LeafId);
		W.Str(TEXT("uv")); W.ArrayHeader(2); W.Double(L.Uv.X); W.Double(L.Uv.Y);
		W.Str(TEXT("radius_mm")); W.Double(L.RadiusMm);
		W.Str(TEXT("stage")); W.Str(StageName(L.Stage));
		W.Str(TEXT("sprayed")); W.Bool(L.bSprayed);
	}
	return Parts(TEXT("day_state"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FAckMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 1);
	W.Str(TEXT("frame_id")); W.Int(M.FrameId);
	return Parts(TEXT("ack"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FDetectionsMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 2);
	W.Str(TEXT("frame_id")); W.Int(M.FrameId);
	W.Str(TEXT("detections"));
	W.ArrayHeader(M.Detections.Num());
	for (const FDetection& D : M.Detections)
	{
		W.MapHeader(3);
		W.Str(TEXT("box")); WriteBox(W, D.Box);
		W.Str(TEXT("score")); W.Double(D.Score);
		W.Str(TEXT("label")); W.Str(D.Label);
	}
	return Parts(TEXT("detections"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FCommandMsg& M)
{
	TArray<uint8> H;
	FWriter W(H);
	BeginHeader(W, 5);
	W.Str(TEXT("command_id")); W.Int(M.CommandId);
	W.Str(TEXT("arm_target")); WriteOptionalPose(W, M.bHasArmTarget, M.ArmTarget);
	W.Str(TEXT("nozzle_target")); WriteOptionalPose(W, M.bHasNozzleTarget, M.NozzleTarget);
	W.Str(TEXT("spray")); W.Bool(M.bSpray);
	W.Str(TEXT("spray_duration_s")); W.Double(M.SprayDurationS);
	return Parts(TEXT("command"), MoveTemp(H));
}

FProtocolCodec::FParts FProtocolCodec::Encode(const FProtocolMessage& Msg)
{
	return Visit([](const auto& M) { return Encode(M); }, Msg);
}

const TCHAR* FProtocolCodec::TypeName(const FProtocolMessage& Msg)
{
	switch (Msg.GetIndex())
	{
	case FProtocolMessage::IndexOfType<FFrameMsg>(): return TEXT("frame");
	case FProtocolMessage::IndexOfType<FGroundTruthMsg>(): return TEXT("ground_truth");
	case FProtocolMessage::IndexOfType<FCommandResultMsg>(): return TEXT("command_result");
	case FProtocolMessage::IndexOfType<FDayStateMsg>(): return TEXT("day_state");
	case FProtocolMessage::IndexOfType<FAckMsg>(): return TEXT("ack");
	case FProtocolMessage::IndexOfType<FDetectionsMsg>(): return TEXT("detections");
	default: return TEXT("command");
	}
}

bool FProtocolCodec::Decode(const FParts& P, FProtocolMessage& OutMsg, FString& OutError)
{
	OutError.Reset();
	if (P.Num() != SimBridgeProtocol::NumParts)
	{
		OutError = FString::Printf(TEXT("expected %d parts, got %d"), SimBridgeProtocol::NumParts, P.Num());
		return false;
	}
	for (uint8 C : P[0])
	{
		if (C > 0x7F)
		{
			OutError = TEXT("message type is not ASCII");
			return false;
		}
	}
	const FString Type = FString::ConstructFromPtrSize(reinterpret_cast<const ANSICHAR*>(P[0].GetData()), P[0].Num());
	static const TSet<FString> Known = {TEXT("frame"), TEXT("ground_truth"), TEXT("command_result"), TEXT("day_state"), TEXT("ack"), TEXT("detections"), TEXT("command")};
	if (!Known.Contains(Type))
	{
		OutError = FString::Printf(TEXT("unknown message type '%s'"), *Type);
		return false;
	}
	FValue Header;
	FString ParseError;
	if (!MsgPack::Parse(P[1], Header, ParseError))
	{
		OutError = FString::Printf(TEXT("%s: header is not valid msgpack (%s)"), *Type, *ParseError);
		return false;
	}
	if (Header.Type != EType::Map)
	{
		OutError = FString::Printf(TEXT("%s: header must be a map"), *Type);
		return false;
	}
	const FValue* Version = Header.Find(TEXT("schema_version"));
	if (!Version || Version->Type != EType::Int || Version->Int != SimBridgeProtocol::SchemaVersion)
	{
		OutError = FString::Printf(TEXT("%s: schema_version does not match %d"), *Type, SimBridgeProtocol::SchemaVersion);
		return false;
	}

	const FFields F{Header, Type, OutError};
	auto Emplace = [&OutMsg](auto&& Msg) { OutMsg.Set<std::decay_t<decltype(Msg)>>(MoveTemp(Msg)); return true; };
	if (Type == TEXT("frame")) { FFrameMsg M; return DecodeFrame(F, P, M) && Emplace(M); }
	if (Type == TEXT("ground_truth")) { FGroundTruthMsg M; return DecodeGroundTruth(F, P, M) && Emplace(M); }
	if (Type == TEXT("command_result")) { FCommandResultMsg M; return DecodeCommandResult(F, M) && Emplace(M); }
	if (Type == TEXT("day_state")) { FDayStateMsg M; return DecodeDayState(F, M) && Emplace(M); }
	if (Type == TEXT("ack")) { FAckMsg M; return F.Int(TEXT("frame_id"), M.FrameId) && Emplace(M); }
	if (Type == TEXT("detections")) { FDetectionsMsg M; return DecodeDetections(F, M) && Emplace(M); }
	FCommandMsg M;
	return DecodeCommand(F, M) && Emplace(M);
}
