// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Hash/IncrementalHash.h"
#include "Random/Pcg32.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_HASH_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFoldedMultiplyTest, "DFSim.Core.Hash.FoldedMultiply", DFSIM_HASH_TEST_FLAGS)

bool FDFSimFoldedMultiplyTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// Products known by hand: (2^64 - 1)^2 = 0xfffffffffffffffe_0000000000000001, and 2^32 * 2^32 = 2^64
	TestEqual(TEXT("Zero"), FoldedMultiply(0, 0x123456789abcdef0ULL), uint64(0));
	TestEqual(TEXT("One"), FoldedMultiply(1, 1), uint64(1));
	TestEqual(TEXT("The largest"), FoldedMultiply(0xffffffffffffffffULL, 0xffffffffffffffffULL), uint64(0xffffffffffffffffULL));
	TestEqual(TEXT("A carry into the high half"), FoldedMultiply(1ULL << 32, 1ULL << 32), uint64(1));
	TestEqual(TEXT("Portable, the largest"), FoldedMultiplyPortable(0xffffffffffffffffULL, 0xffffffffffffffffULL), uint64(0xffffffffffffffffULL));

	// The way it is computed on this platform agrees with the portable one
	FPcg32 Rng(7, 3);
	for (int32 Round = 0; Round < 20000; ++Round)
	{
		const uint64 A = static_cast<uint64>(Rng.Next()) << 32 | Rng.Next();
		const uint64 B = static_cast<uint64>(Rng.Next()) << 32 | Rng.Next();
		if (FoldedMultiply(A, B) != FoldedMultiplyPortable(A, B))
		{
			AddError(FString::Printf(TEXT("Differs for %llu and %llu"), A, B));
			return false;
		}
	}
	return true;
}

namespace DFSim::Tests
{
	// A stand-in for the items: an array of values, hashed by index and value
	struct FValues
	{
		TArray<uint64> Values;

		explicit FValues(int32 Count) { Values.Init(0, Count); }

		[[nodiscard]] static uint64 HashOf(int32 Index, uint64 Value) { return FoldedMultiply(Value ^ 0xa0761d6478bd642fULL, (static_cast<uint64>(Index) * 2 + 1) ^ 0xe7037ed1a0b428dbULL); }

		[[nodiscard]] uint64 FromScratch() const
		{
			uint64 Sum = 0;
			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				Sum += HashOf(Index, Values[Index]);
			}
			return Sum;
		}
	};
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimIncrementalHashTest, "DFSim.Core.Hash.Incremental", DFSIM_HASH_TEST_FLAGS)

bool FDFSimIncrementalHashTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	// A size that is not a multiple of 64, so that the last word of marks is partly used
	constexpr int32 Count = 1000;
	FValues Items(Count);
	FIncrementalHash Hash;
	Hash.Reset(Count);
	TestEqual(TEXT("Items"), Hash.NumItems(), Count);
	TestEqual(TEXT("Words"), Hash.NumWords(), 16);

	int32 Calls = 0;
	auto HashItem = [&](int32 Index) {
		++Calls;
		return FValues::HashOf(Index, Items.Values[Index]);
	};

	TestEqual(TEXT("The first refresh hashes everything"), Hash.Refresh(HashItem), Items.FromScratch());
	TestEqual(TEXT("Once each, and none past the end"), Calls, Count);
	Calls = 0;
	TestEqual(TEXT("Nothing changed"), Hash.Refresh(HashItem), Items.FromScratch());
	TestEqual(TEXT("So nothing is hashed"), Calls, 0);

	// Random rounds in which items change, some several times: the sum follows, and only the changed items are hashed, each once
	FPcg32 Rng(11, 5);
	for (int32 Round = 0; Round < 200; ++Round)
	{
		TArray<uint8> Touched;
		Touched.Init(0, Count);
		int32 Distinct = 0;
		const int32 Changes = static_cast<int32>(Rng.NextBounded(120));
		for (int32 Change = 0; Change < Changes; ++Change)
		{
			const int32 Index = static_cast<int32>(Rng.NextBounded(Count));
			Items.Values[Index] += 1 + Rng.Next();
			Hash.MarkDirty(Index);
			Distinct += Touched[Index] == 0 ? 1 : 0;
			Touched[Index] = 1;
		}
		Calls = 0;
		const uint64 Sum = Hash.Refresh(HashItem);
		if (Sum != Items.FromScratch() || Calls != Distinct)
		{
			AddError(FString::Printf(TEXT("Round %d: the sum is %s, and %d items were hashed for %d changed"), Round, Sum == Items.FromScratch() ? TEXT("right") : TEXT("wrong"), Calls, Distinct));
			return false;
		}
	}

	// The same operations split over ranges of words, in any order, give the same sum: this is what lets the work run on several threads
	FValues SplitItems(Count);
	FIncrementalHash Split;
	Split.Reset(Count);
	auto SplitHash = [&](int32 Index) { return FValues::HashOf(Index, SplitItems.Values[Index]); };
	Split.Apply(Split.RefreshRange(0, 7, SplitHash, [](int32) {}));
	Split.Apply(Split.RefreshRange(7, Split.NumWords(), SplitHash, [](int32) {}));
	for (int32 Round = 0; Round < 100; ++Round)
	{
		const int32 Changes = static_cast<int32>(Rng.NextBounded(200));
		for (int32 Change = 0; Change < Changes; ++Change)
		{
			const int32 Index = static_cast<int32>(Rng.NextBounded(Count));
			SplitItems.Values[Index] += 1 + Rng.Next();
			Split.MarkDirty(Index);
		}
		// Three ranges, the last one first
		const int32 Cut1 = static_cast<int32>(Rng.NextBounded(Split.NumWords()));
		const int32 Cut2 = Cut1 + static_cast<int32>(Rng.NextBounded(Split.NumWords() - Cut1 + 1));
		const uint64 Third = Split.RefreshRange(Cut2, Split.NumWords(), SplitHash, [](int32) {});
		const uint64 First = Split.RefreshRange(0, Cut1, SplitHash, [](int32) {});
		const uint64 Second = Split.RefreshRange(Cut1, Cut2, SplitHash, [](int32) {});
		Split.Apply(Third);
		Split.Apply(First);
		Split.Apply(Second);
		if (Split.GetSum() != SplitItems.FromScratch())
		{
			AddError(FString::Printf(TEXT("Split round %d: the sum is wrong"), Round));
			return false;
		}
	}

	// All 64 bits of a word are found, and a size of exactly one word has no spare marks
	{
		TArray<int32> Visits;
		Visits.Init(0, 64);
		FIncrementalHash One;
		One.Reset(64);
		(void)One.Refresh([&](int32 Index) {
			++Visits[Index];
			return uint64(Index);
		});
		bool bEach = true;
		for (int32 Visit : Visits)
		{
			bEach = bEach && Visit == 1;
		}
		TestTrue(TEXT("Each of the 64 items once"), bEach);
		TestEqual(TEXT("Sum of the hashes"), One.GetSum(), uint64(63 * 64 / 2));
	}

	// Items added at the end are marked, so the next refresh hashes them, across the end of a word of marks and from an empty set
	{
		FValues Grown(0);
		FIncrementalHash GrownHash;
		GrownHash.Reset(0);
		auto HashGrown = [&](int32 Index) { return FValues::HashOf(Index, Grown.Values[Index]); };
		TestEqual(TEXT("Nothing to hash"), GrownHash.Refresh(HashGrown), uint64(0));
		for (const int32 Target : { 1, 10, 64, 65, 200 })
		{
			Grown.Values.SetNumZeroed(Target);
			GrownHash.Grow(Target);
			TestEqual(TEXT("Items"), GrownHash.NumItems(), Target);
			TestEqual(TEXT("Words"), GrownHash.NumWords(), (Target + 63) / 64);
			Grown.Values[Target - 1] = 5;
			GrownHash.MarkDirty(Target - 1);
			if (GrownHash.Refresh(HashGrown) != Grown.FromScratch())
			{
				AddError(FString::Printf(TEXT("Grown to %d: the sum is wrong"), Target));
				return false;
			}
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
