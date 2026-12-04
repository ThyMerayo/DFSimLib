// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#if defined(_MSC_VER) && !defined(__SIZEOF_INT128__)
#include <intrin.h>
#endif

namespace DFSim
{
	// The product of two 64-bit values as 128 bits, folded to 64 by xor of its halves: four of them mix a whole record where a byte-wise hash needs a
	// multiply per byte. The result is the same on every platform; only the way it is computed differs.
	[[nodiscard]] DFSIMCORE_API uint64 FoldedMultiplyPortable(uint64 A, uint64 B);

	[[nodiscard]] DFSIMCORE_API uint64 FoldedMultiply(uint64 A, uint64 B);

	// A hint that the memory at Address is about to be read. It never changes a result.
	DFSIMCORE_API void Prefetch(const void* Address);

	// The hash of a set of items as the wrapping sum of a hash of each, which lets a change cost the change and not the set, and does not depend on the
	// order the items are visited in or on how the work is split. The hash of each item is cached, and the items that changed since the last refresh are
	// marked in a bitset; a refresh visits the marked ones in index order, hashes each once, and moves the sum by the difference to the cached hash.
	//
	// Measured in Scripts/BudgetBench.cpp (see docs/budgets.md): this is 3 to 6 times cheaper than taking the old hash off and putting the new one on at
	// every change when items change several times between two refreshes, and the prefetch of the next items is what keeps a refresh from being slower
	// than the changes themselves.
	//
	// The class does not know what the items are: the caller marks an index whenever the item at that index may have changed (missing one is a desync
	// that nothing detects, so test the sum against one made from scratch) and passes the function that hashes an item.
	class DFSIMCORE_API FIncrementalHash
	{
	public:
		// The items are numbered 0 to Count - 1. All of them are marked, so the first refresh hashes everything.
		void Reset(int32 Count);

		void MarkDirty(int32 Index) { Marks[Index >> 6] |= 1ULL << (Index & 63); }

		// Adds items at the end until there are Count: they are marked, so the next refresh hashes them
		void Grow(int32 Count);

		[[nodiscard]] int32 NumItems() const { return Cache.Num(); }

		// The number of 64-item words of marks: the unit in which the work is split
		[[nodiscard]] int32 NumWords() const { return Marks.Num(); }

		[[nodiscard]] uint64 GetSum() const { return Sum; }

		// Adds what RefreshRange returned to the sum
		void Apply(uint64 Delta) { Sum += Delta; }

		// Brings the items of the words FirstWord to EndWord - 1 up to date and returns the change to the sum (wrapping), without adding it: it only touches
		// its own words of the marks and the cache, so disjoint ranges can run on different threads, and the deltas are added with Apply afterwards.
		// HashItem(Index) returns the hash of one item; PrefetchItem(Index) is called a few items ahead of it, to start the read of the item.
		template <typename HashItem, typename PrefetchItem> [[nodiscard]] uint64 RefreshRange(int32 FirstWord, int32 EndWord, HashItem&& Hash, PrefetchItem&& PrefetchNext)
		{
			constexpr int32 Ahead = 8;
			TArray<int32> Dirty;
			for (int32 Word = FirstWord; Word < EndWord; ++Word)
			{
				uint64 Set = Marks[Word];
				Marks[Word] = 0;
				while (Set != 0)
				{
					Dirty.Add(Word * 64 + LowestBit(Set));
					Set &= Set - 1;
				}
			}
			uint64 Delta = 0;
			for (int32 Slot = 0; Slot < Dirty.Num(); ++Slot)
			{
				if (Slot + Ahead < Dirty.Num())
				{
					PrefetchNext(Dirty[Slot + Ahead]);
					Prefetch(&Cache[Dirty[Slot + Ahead]]);
				}
				const int32 Index = Dirty[Slot];
				const uint64 Fresh = Hash(Index);
				Delta += Fresh - Cache[Index];
				Cache[Index] = Fresh;
			}
			return Delta;
		}

		// Everything marked, on this thread; returns the sum
		template <typename HashItem, typename PrefetchItem> uint64 Refresh(HashItem&& Hash, PrefetchItem&& PrefetchNext)
		{
			Sum += RefreshRange(0, NumWords(), Hash, PrefetchNext);
			return Sum;
		}

		template <typename HashItem> uint64 Refresh(HashItem&& Hash)
		{
			return Refresh(Hash, [](int32) {});
		}

	private:
		// The index of the lowest set bit of a non-zero value, by the de Bruijn multiply, which is the same on every platform
		[[nodiscard]] static int32 LowestBit(uint64 Value);

		TArray<uint64> Cache;
		TArray<uint64> Marks;
		uint64 Sum = 0;
	};
} // namespace DFSim
