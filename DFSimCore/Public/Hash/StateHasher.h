// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// FNV-1a 64-bit over explicitly added fields, fed as little-endian bytes. Never hash a struct's memory:
	// padding is uninitialized and the layout differs between compilers. Add each field by hand instead.
	struct FStateHasher
	{
		static constexpr uint64 OffsetBasis = 0xcbf29ce484222325ULL;
		static constexpr uint64 Prime = 0x100000001b3ULL;

		uint64 Hash = OffsetBasis;

		constexpr void AddU8(uint8 Value)
		{
			Hash ^= Value;
			Hash *= Prime;
		}

		constexpr void AddU16(uint16 Value)
		{
			AddU8(static_cast<uint8>(Value));
			AddU8(static_cast<uint8>(Value >> 8));
		}

		constexpr void AddU32(uint32 Value)
		{
			AddU16(static_cast<uint16>(Value));
			AddU16(static_cast<uint16>(Value >> 16));
		}

		constexpr void AddU64(uint64 Value)
		{
			AddU32(static_cast<uint32>(Value));
			AddU32(static_cast<uint32>(Value >> 32));
		}

		constexpr void AddI32(int32 Value) { AddU32(static_cast<uint32>(Value)); }

		constexpr void AddI64(int64 Value) { AddU64(static_cast<uint64>(Value)); }

		constexpr void AddBool(bool Value) { AddU8(Value ? 1 : 0); }

		constexpr uint64 Finish() const { return Hash; }
	};
} // namespace DFSim
