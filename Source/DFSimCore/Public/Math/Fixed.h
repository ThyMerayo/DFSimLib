// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// Q16.16 fixed-point number. The only fractional type allowed in the simulation.
	// Every operation is defined on all platforms: arithmetic wraps (no signed overflow), the right shift
	// floors, and a division by zero saturates instead of trapping.
	struct FFixed
	{
		static constexpr int32 FracBits = 16;
		static constexpr int32 One = 1 << FracBits;

		int32 Raw = 0;

		constexpr FFixed() = default;

		static constexpr FFixed FromRaw(int32 InRaw)
		{
			FFixed Result;
			Result.Raw = InRaw;
			return Result;
		}

		static constexpr FFixed FromInt(int32 Value) { return FromRaw(Wrap(int64(Value) << FracBits)); }

		// Numerator / Denominator rounded toward zero, for authoring rates such as "3 items per 7 ticks"
		static constexpr FFixed FromRatio(int32 Numerator, int32 Denominator) { return FromInt(Numerator) / FromInt(Denominator); }

		static constexpr FFixed Max() { return FromRaw(MAX_int32); }
		static constexpr FFixed Min() { return FromRaw(MIN_int32); }

		// Rounds toward negative infinity
		constexpr int32 ToIntFloor() const { return Raw >> FracBits; }

		constexpr FFixed operator+(FFixed Other) const { return FromRaw(Wrap(int64(Raw) + Other.Raw)); }
		constexpr FFixed operator-(FFixed Other) const { return FromRaw(Wrap(int64(Raw) - Other.Raw)); }
		constexpr FFixed operator-() const { return FromRaw(Wrap(-int64(Raw))); }
		constexpr FFixed operator*(FFixed Other) const { return FromRaw(Wrap((int64(Raw) * Other.Raw) >> FracBits)); }

		constexpr FFixed operator/(FFixed Other) const
		{
			if (Other.Raw == 0)
			{
				return Raw < 0 ? Min() : Max();
			}
			return FromRaw(Wrap((int64(Raw) << FracBits) / Other.Raw));
		}

		constexpr FFixed& operator+=(FFixed Other) { return *this = *this + Other; }
		constexpr FFixed& operator-=(FFixed Other) { return *this = *this - Other; }

		constexpr bool operator==(FFixed Other) const { return Raw == Other.Raw; }
		constexpr bool operator!=(FFixed Other) const { return Raw != Other.Raw; }
		constexpr bool operator<(FFixed Other) const { return Raw < Other.Raw; }
		constexpr bool operator<=(FFixed Other) const { return Raw <= Other.Raw; }
		constexpr bool operator>(FFixed Other) const { return Raw > Other.Raw; }
		constexpr bool operator>=(FFixed Other) const { return Raw >= Other.Raw; }

	private:
		// Keeps the low 32 bits, going through unsigned so that overflow is defined
		static constexpr int32 Wrap(int64 Value) { return static_cast<int32>(static_cast<uint32>(static_cast<uint64>(Value))); }
	};

	static_assert(sizeof(FFixed) == 4, "FFixed is serialized as 4 bytes");
} // namespace DFSim
