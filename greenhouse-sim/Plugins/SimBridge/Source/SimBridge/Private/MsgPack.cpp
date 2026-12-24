#include "MsgPack.h"

namespace MsgPack
{
	void FWriter::BigEndian(uint64 Value, int32 Bytes)
	{
		for (int32 I = Bytes - 1; I >= 0; --I)
		{
			Byte(uint8(Value >> (8 * I)));
		}
	}

	void FWriter::Nil() { Byte(0xC0); }

	void FWriter::Bool(bool bValue) { Byte(bValue ? 0xC3 : 0xC2); }

	void FWriter::Int(int64 Value)
	{
		if (Value >= 0)
		{
			const uint64 U = uint64(Value);
			if (U <= 0x7F) { Byte(uint8(U)); }
			else if (U <= 0xFF) { Byte(0xCC); BigEndian(U, 1); }
			else if (U <= 0xFFFF) { Byte(0xCD); BigEndian(U, 2); }
			else if (U <= 0xFFFFFFFFull) { Byte(0xCE); BigEndian(U, 4); }
			else { Byte(0xCF); BigEndian(U, 8); }
		}
		else if (Value >= -32) { Byte(uint8(int8(Value))); }
		else if (Value >= -128) { Byte(0xD0); BigEndian(uint64(Value), 1); }
		else if (Value >= -32768) { Byte(0xD1); BigEndian(uint64(Value), 2); }
		else if (Value >= -2147483648ll) { Byte(0xD2); BigEndian(uint64(Value), 4); }
		else { Byte(0xD3); BigEndian(uint64(Value), 8); }
	}

	void FWriter::Double(double Value)
	{
		uint64 Bits = 0;
		FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
		Byte(0xCB);
		BigEndian(Bits, 8);
	}

	void FWriter::Str(const FString& Value)
	{
		const FTCHARToUTF8 Utf8(*Value);
		const uint32 Len = uint32(Utf8.Length());
		if (Len <= 31) { Byte(uint8(0xA0 | Len)); }
		else if (Len <= 0xFF) { Byte(0xD9); BigEndian(Len, 1); }
		else if (Len <= 0xFFFF) { Byte(0xDA); BigEndian(Len, 2); }
		else { Byte(0xDB); BigEndian(Len, 4); }
		Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Len);
	}

	void FWriter::ArrayHeader(uint32 Count)
	{
		if (Count <= 15) { Byte(uint8(0x90 | Count)); }
		else if (Count <= 0xFFFF) { Byte(0xDC); BigEndian(Count, 2); }
		else { Byte(0xDD); BigEndian(Count, 4); }
	}

	void FWriter::MapHeader(uint32 Count)
	{
		if (Count <= 15) { Byte(uint8(0x80 | Count)); }
		else if (Count <= 0xFFFF) { Byte(0xDE); BigEndian(Count, 2); }
		else { Byte(0xDF); BigEndian(Count, 4); }
	}

	const FValue* FValue::Find(const TCHAR* Key) const
	{
		if (Type != EType::Map)
		{
			return nullptr;
		}
		for (const TPair<FString, FValue>& Pair : Map)
		{
			if (Pair.Key.Equals(Key, ESearchCase::CaseSensitive))
			{
				return &Pair.Value;
			}
		}
		return nullptr;
	}

	bool FValue::AsNumber(double& Out) const
	{
		if (Type == EType::Int) { Out = double(Int); return true; }
		if (Type == EType::Float) { Out = Float; return true; }
		return false;
	}

	namespace
	{
		constexpr int32 MaxDepth = 32;

		struct FReader
		{
			const TArray<uint8>& Data;
			int32 Pos = 0;
			FString Error;

			bool Fail(const FString& Message)
			{
				if (Error.IsEmpty())
				{
					Error = FString::Printf(TEXT("%s at byte %d"), *Message, Pos);
				}
				return false;
			}

			bool Take(int32 Count, const uint8*& OutBytes)
			{
				if (Count < 0 || Pos + Count > Data.Num())
				{
					return Fail(TEXT("truncated msgpack"));
				}
				OutBytes = Data.GetData() + Pos;
				Pos += Count;
				return true;
			}

			bool Unsigned(int32 Bytes, uint64& Out)
			{
				const uint8* P = nullptr;
				if (!Take(Bytes, P))
				{
					return false;
				}
				Out = 0;
				for (int32 I = 0; I < Bytes; ++I)
				{
					Out = (Out << 8) | P[I];
				}
				return true;
			}

			bool Length(int32 Bytes, int32& Out)
			{
				uint64 N = 0;
				if (!Unsigned(Bytes, N))
				{
					return false;
				}
				if (N > 0x7FFFFFFF) // bounds against the data are checked where the bytes are taken
				{
					return Fail(TEXT("length out of range"));
				}
				Out = int32(N);
				return true;
			}

			bool StrBody(int32 Len, FValue& V)
			{
				const uint8* P = nullptr;
				if (!Take(Len, P))
				{
					return false;
				}
				V.Type = EType::Str;
				const FUTF8ToTCHAR Conv(reinterpret_cast<const UTF8CHAR*>(P), Len);
				V.Str = FString(Conv.Length(), Conv.Get());
				return true;
			}

			bool Items(int32 Count, FValue& V, int32 Depth)
			{
				if (Count > Data.Num() - Pos) // every item takes at least one byte
				{
					return Fail(TEXT("array longer than the data"));
				}
				V.Type = EType::Array;
				V.Array.SetNum(Count);
				for (FValue& Item : V.Array)
				{
					if (!Value(Item, Depth + 1))
					{
						return false;
					}
				}
				return true;
			}

			bool Pairs(int32 Count, FValue& V, int32 Depth)
			{
				if (Count > (Data.Num() - Pos) / 2)
				{
					return Fail(TEXT("map longer than the data"));
				}
				V.Type = EType::Map;
				V.Map.SetNum(Count);
				for (TPair<FString, FValue>& Pair : V.Map)
				{
					FValue Key;
					if (!Value(Key, Depth + 1))
					{
						return false;
					}
					if (Key.Type != EType::Str)
					{
						return Fail(TEXT("map key is not a string"));
					}
					Pair.Key = MoveTemp(Key.Str);
					if (!Value(Pair.Value, Depth + 1))
					{
						return false;
					}
				}
				return true;
			}

			bool Value(FValue& V, int32 Depth)
			{
				if (Depth > MaxDepth)
				{
					return Fail(TEXT("msgpack nested too deep"));
				}
				const uint8* P = nullptr;
				if (!Take(1, P))
				{
					return false;
				}
				const uint8 B = *P;
				uint64 U = 0;
				int32 N = 0;
				if (B <= 0x7F) { V.Type = EType::Int; V.Int = B; return true; }
				if (B >= 0xE0) { V.Type = EType::Int; V.Int = int8(B); return true; }
				if (B >= 0x80 && B <= 0x8F) { return Pairs(B & 0x0F, V, Depth); }
				if (B >= 0x90 && B <= 0x9F) { return Items(B & 0x0F, V, Depth); }
				if (B >= 0xA0 && B <= 0xBF) { return StrBody(B & 0x1F, V); }
				switch (B)
				{
				case 0xC0: V.Type = EType::Nil; return true;
				case 0xC2: V.Type = EType::Bool; V.bBool = false; return true;
				case 0xC3: V.Type = EType::Bool; V.bBool = true; return true;
				case 0xC4: case 0xC5: case 0xC6:
				{
					if (!Length(B == 0xC4 ? 1 : B == 0xC5 ? 2 : 4, N) || !Take(N, P))
					{
						return false;
					}
					V.Type = EType::Bin;
					V.Bin = TArray<uint8>(P, N);
					return true;
				}
				case 0xCA:
				{
					if (!Unsigned(4, U)) { return false; }
					const uint32 Bits = uint32(U);
					float F = 0.f;
					FMemory::Memcpy(&F, &Bits, sizeof(F));
					V.Type = EType::Float; V.Float = F;
					return true;
				}
				case 0xCB:
				{
					if (!Unsigned(8, U)) { return false; }
					double D = 0.0;
					FMemory::Memcpy(&D, &U, sizeof(D));
					V.Type = EType::Float; V.Float = D;
					return true;
				}
				case 0xCC: case 0xCD: case 0xCE: case 0xCF:
				{
					if (!Unsigned(1 << (B - 0xCC), U)) { return false; }
					if (U > uint64(MAX_int64)) { return Fail(TEXT("uint64 above int64 range")); }
					V.Type = EType::Int; V.Int = int64(U);
					return true;
				}
				case 0xD0: case 0xD1: case 0xD2: case 0xD3:
				{
					const int32 Bytes = 1 << (B - 0xD0);
					if (!Unsigned(Bytes, U)) { return false; }
					const int32 Shift = 64 - 8 * Bytes;
					V.Type = EType::Int; V.Int = int64(U << Shift) >> Shift; // sign-extend
					return true;
				}
				case 0xD9: return Length(1, N) && StrBody(N, V);
				case 0xDA: return Length(2, N) && StrBody(N, V);
				case 0xDB: return Length(4, N) && StrBody(N, V);
				case 0xDC: return Length(2, N) && Items(N, V, Depth);
				case 0xDD: return Length(4, N) && Items(N, V, Depth);
				case 0xDE: return Length(2, N) && Pairs(N, V, Depth);
				case 0xDF: return Length(4, N) && Pairs(N, V, Depth);
				default:
					return Fail(FString::Printf(TEXT("unsupported msgpack type 0x%02x"), B));
				}
			}
		};
	}

	bool Parse(const TArray<uint8>& Data, FValue& OutValue, FString& OutError)
	{
		FReader Reader{Data};
		if (!Reader.Value(OutValue, 0))
		{
			OutError = Reader.Error;
			return false;
		}
		if (Reader.Pos != Data.Num())
		{
			OutError = FString::Printf(TEXT("%d trailing bytes after the msgpack value"), Data.Num() - Reader.Pos);
			return false;
		}
		return true;
	}
}
