// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// Little-endian byte writer and reader with explicit widths, so the bytes are identical on every platform.
	// The reader never reads past its end: it flags the failure and returns zeros from then on.
	struct FByteWriter
	{
		TArray<uint8> Bytes;

		void WriteU8(uint8 Value) { Bytes.Add(Value); }

		void WriteU16(uint16 Value)
		{
			WriteU8(static_cast<uint8>(Value));
			WriteU8(static_cast<uint8>(Value >> 8));
		}

		void WriteU32(uint32 Value)
		{
			WriteU16(static_cast<uint16>(Value));
			WriteU16(static_cast<uint16>(Value >> 16));
		}

		void WriteU64(uint64 Value)
		{
			WriteU32(static_cast<uint32>(Value));
			WriteU32(static_cast<uint32>(Value >> 32));
		}

		void WriteI32(int32 Value) { WriteU32(static_cast<uint32>(Value)); }
	};

	struct FByteReader
	{
		const uint8* Data = nullptr;
		int32 Size = 0;
		int32 Pos = 0;
		bool bFailed = false;

		FByteReader(const uint8* InData, int32 InSize) : Data(InData), Size(InSize) {}

		explicit FByteReader(const TArray<uint8>& In) : Data(In.GetData()), Size(In.Num()) {}

		[[nodiscard]] int32 Remaining() const { return Size - Pos; }

		uint8 ReadU8()
		{
			if (Pos >= Size)
			{
				bFailed = true;
				return 0;
			}
			return Data[Pos++];
		}

		uint16 ReadU16()
		{
			const uint16 Low = ReadU8();
			const uint16 High = ReadU8();
			return static_cast<uint16>(Low | (High << 8));
		}

		uint32 ReadU32()
		{
			const uint32 Low = ReadU16();
			const uint32 High = ReadU16();
			return Low | (High << 16);
		}

		uint64 ReadU64()
		{
			const uint64 Low = ReadU32();
			const uint64 High = ReadU32();
			return Low | (High << 32);
		}

		int32 ReadI32() { return static_cast<int32>(ReadU32()); }
	};
} // namespace DFSim
