// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include <compare>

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

		[[nodiscard]] static constexpr FFixed FromRaw(int32 InRaw)
		{
			FFixed Result;
			Result.Raw = InRaw;
			return Result;
		}

		[[nodiscard]] static constexpr FFixed FromInt(int32 Value) { return FromRaw(Wrap(int64(Value) << FracBits)); }

		// Numerator / Denominator rounded toward zero, for authoring rates such as "3 items per 7 ticks"
		[[nodiscard]] static constexpr FFixed FromRatio(int32 Numerator, int32 Denominator) { return FromInt(Numerator) / FromInt(Denominator); }

		[[nodiscard]] static constexpr FFixed Max() { return FromRaw(MAX_int32); }
		[[nodiscard]] static constexpr FFixed Min() { return FromRaw(MIN_int32); }

		// Rounds toward negative infinity
		[[nodiscard]] constexpr int32 ToIntFloor() const { return Raw >> FracBits; }

		[[nodiscard]] constexpr FFixed operator-() const { return FromRaw(Wrap(-int64(Raw))); }

		constexpr FFixed& operator+=(FFixed Other) { return *this = *this + Other; }
		constexpr FFixed& operator-=(FFixed Other) { return *this = *this - Other; }

		// The operators that do not modify their operands are hidden friends: found through the arguments only,
		// and symmetric in them, so the integer scaling below works with the integer on either side
		[[nodiscard]] friend constexpr FFixed operator+(FFixed A, FFixed B) { return FromRaw(Wrap(int64(A.Raw) + B.Raw)); }
		[[nodiscard]] friend constexpr FFixed operator-(FFixed A, FFixed B) { return FromRaw(Wrap(int64(A.Raw) - B.Raw)); }
		[[nodiscard]] friend constexpr FFixed operator*(FFixed A, FFixed B) { return FromRaw(Wrap((int64(A.Raw) * B.Raw) >> FracBits)); }

		[[nodiscard]] friend constexpr FFixed operator/(FFixed A, FFixed B)
		{
			if (B.Raw == 0)
			{
				return A.Raw < 0 ? Min() : Max();
			}
			return FromRaw(Wrap((int64(A.Raw) << FracBits) / B.Raw));
		}

		// Exact scaling by a whole number, with no rounding
		[[nodiscard]] friend constexpr FFixed operator*(FFixed A, int32 Scalar) { return FromRaw(Wrap(int64(A.Raw) * Scalar)); }
		[[nodiscard]] friend constexpr FFixed operator*(int32 Scalar, FFixed A) { return A * Scalar; }

		[[nodiscard]] friend constexpr bool operator==(const FFixed&, const FFixed&) = default;
		[[nodiscard]] friend constexpr auto operator<=>(const FFixed&, const FFixed&) = default;

	private:
		// Keeps the low 32 bits, going through unsigned so that overflow is defined
		static constexpr int32 Wrap(int64 Value) { return static_cast<int32>(static_cast<uint32>(static_cast<uint64>(Value))); }
	};

	static_assert(sizeof(FFixed) == 4, "FFixed is serialized as 4 bytes");
} // namespace DFSim
