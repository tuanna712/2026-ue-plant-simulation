#pragma once

#include "CoreMinimal.h"

/**
 * The msgpack subset the protocol headers use, written the way msgpack-python's packb(use_bin_type=True)
 * writes it: ints in their smallest form, every real number as float64, str (UTF-8) up to str32, arrays and
 * maps up to their 32-bit forms, nil and bool. Reading also accepts float32 and bin.
 */
namespace MsgPack
{
	class FWriter
	{
	public:
		explicit FWriter(TArray<uint8>& InOut) : Out(InOut) {}

		void Nil();
		void Bool(bool bValue);
		void Int(int64 Value);
		void Double(double Value);
		void Str(const FString& Value);
		void ArrayHeader(uint32 Count);
		void MapHeader(uint32 Count);

	private:
		void Byte(uint8 Value) { Out.Add(Value); }
		void BigEndian(uint64 Value, int32 Bytes);

		TArray<uint8>& Out;
	};

	enum class EType : uint8
	{
		Nil,
		Bool,
		Int,   // signed or unsigned, held as int64 (uint64 above INT64_MAX is rejected)
		Float, // float32 or float64
		Str,
		Bin,
		Array,
		Map,
	};

	/** One parsed value. Maps keep their key order. */
	struct FValue
	{
		EType Type = EType::Nil;
		bool bBool = false;
		int64 Int = 0;
		double Float = 0.0;
		FString Str;
		TArray<uint8> Bin;
		TArray<FValue> Array;
		TArray<TPair<FString, FValue>> Map; // keys must be strings in this protocol

		/** Map lookup; null if this is not a map or has no such key. */
		const FValue* Find(const TCHAR* Key) const;
		/** Int or float as a double (Python's float() accepts both). */
		bool AsNumber(double& Out) const;
	};

	/** Parses exactly one value that spans all of Data; false with OutError on malformed or trailing bytes. */
	bool Parse(const TArray<uint8>& Data, FValue& OutValue, FString& OutError);
}
