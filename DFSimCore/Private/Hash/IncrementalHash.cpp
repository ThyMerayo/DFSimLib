// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Hash/IncrementalHash.h"

namespace DFSim
{
	uint64 FoldedMultiplyPortable(uint64 A, uint64 B)
	{
		const uint64 ALow = A & 0xffffffffULL;
		const uint64 AHigh = A >> 32;
		const uint64 BLow = B & 0xffffffffULL;
		const uint64 BHigh = B >> 32;
		const uint64 LowLow = ALow * BLow;
		const uint64 HighLow = AHigh * BLow;
		const uint64 LowHigh = ALow * BHigh;
		const uint64 HighHigh = AHigh * BHigh;
		const uint64 Cross = (LowLow >> 32) + (HighLow & 0xffffffffULL) + LowHigh;
		const uint64 Low = (Cross << 32) | (LowLow & 0xffffffffULL);
		const uint64 High = HighHigh + (HighLow >> 32) + (Cross >> 32);
		return Low ^ High;
	}

	uint64 FoldedMultiply(uint64 A, uint64 B)
	{
#if defined(__SIZEOF_INT128__)
		const unsigned __int128 Product = static_cast<unsigned __int128>(A) * B;
		return static_cast<uint64>(Product) ^ static_cast<uint64>(Product >> 64);
#elif defined(_MSC_VER) && defined(_M_X64)
		uint64 High = 0;
		const uint64 Low = _umul128(A, B, &High);
		return Low ^ High;
#elif defined(_MSC_VER) && defined(_M_ARM64)
		return (A * B) ^ __umulh(A, B);
#else
		return FoldedMultiplyPortable(A, B);
#endif
	}

	void Prefetch(const void* Address)
	{
#if defined(__GNUC__) || defined(__clang__)
		__builtin_prefetch(Address);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
		_mm_prefetch(static_cast<const char*>(Address), _MM_HINT_T0);
#else
		(void)Address;
#endif
	}

	void FIncrementalHash::Reset(int32 Count)
	{
		Cache.Reset();
		Cache.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Cache.Add(0);
		}
		const int32 Words = (Count + 63) / 64;
		Marks.Reset();
		Marks.Reserve(Words);
		for (int32 Word = 0; Word < Words; ++Word)
		{
			Marks.Add(~0ULL);
		}
		if ((Count & 63) != 0)
		{
			Marks[Words - 1] = (1ULL << (Count & 63)) - 1;
		}
		Sum = 0;
	}

	void FIncrementalHash::Grow(int32 Count)
	{
		for (int32 Index = Cache.Num(); Index < Count; ++Index)
		{
			Cache.Add(0);
			if ((Index & 63) == 0)
			{
				Marks.Add(0);
			}
			MarkDirty(Index);
		}
	}

	int32 FIncrementalHash::LowestBit(uint64 Value)
	{
		static constexpr uint8 Table[64] = { 0, 1, 48, 2, 57, 49, 28, 3, 61, 58, 50, 42, 38, 29, 17, 4, 62, 55, 59, 36, 53, 51, 43, 22, 45, 39, 33, 30, 24, 18, 12, 5, 63, 47, 56, 27, 60, 41, 37, 16,
			54, 35, 52, 21, 44, 32, 23, 11, 46, 26, 40, 15, 34, 20, 31, 10, 25, 14, 19, 9, 13, 8, 7, 6 };
		constexpr uint64 DeBruijn = 0x03f79d71b4cb0a89ULL;
		return Table[((Value & (~Value + 1)) * DeBruijn) >> 58];
	}
} // namespace DFSim
