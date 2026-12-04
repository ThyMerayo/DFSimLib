// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactoryChunks.h"
#include "Math/RandomStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_CHUNKS_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimChunksBasicTest, "DFSim.Factory.Chunks.Basic", DFSIM_CHUNKS_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimChunksRandomTest, "DFSim.Factory.Chunks.Random", DFSIM_CHUNKS_TEST_FLAGS)

namespace
{
	DFSim::FCellBox ChunkBox(int32 X, int32 Y, int32 Level, int32 Width, int32 Depth, int32 Height)
	{
		DFSim::FCellBox Result;
		Result.Corner = { static_cast<int16>(X), static_cast<int16>(Y), static_cast<int16>(Level) };
		Result.Width = static_cast<int16>(Width);
		Result.Depth = static_cast<int16>(Depth);
		Result.Height = static_cast<int16>(Height);
		return Result;
	}

	TArray<DFSim::EntitySlot> ChunkFindAll(const DFSim::FChunkIndex& Index, const DFSim::FCellBox& Query)
	{
		TArray<DFSim::EntitySlot> Slots;
		Index.Find(Query, Slots);
		return Slots;
	}
} // namespace

bool FDFSimChunksBasicTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	FChunkIndex Index;
	TestEqual(TEXT("Empty"), Index.NumEntries(), 0);
	TestTrue(TEXT("Everything is free"), Index.IsFree(ChunkBox(0, 0, 0, 16, 16, 32)));
	TestEqual(TEXT("No structure on a cell"), Index.At({ 5, 5, 0 }), -1);

	// A box inside one chunk is listed once; one across a border in each chunk it touches
	TestTrue(TEXT("A belt"), Index.Add(7, ChunkBox(3, 4, 0, 1, 1, 1)));
	TestEqual(TEXT("One entry"), Index.NumEntries(), 1);
	TestTrue(TEXT("A box across all four chunks around (16, 16)"), Index.Add(9, ChunkBox(12, 12, 0, 8, 8, 2)));
	TestEqual(TEXT("Four more entries"), Index.NumEntries(), 5);
	TestEqual(TEXT("In the first chunk"), Index.GetChunk(0, 0).Num(), 2);
	TestEqual(TEXT("In the chunk to the east"), Index.GetChunk(1, 0).Num(), 1);
	TestEqual(TEXT("In the chunk to the south"), Index.GetChunk(0, 1).Num(), 1);
	TestEqual(TEXT("In the chunk to the south east"), Index.GetChunk(1, 1).Num(), 1);
	TestEqual(TEXT("Not in a chunk it does not touch"), Index.GetChunk(2, 2).Num(), 0);

	// Placement and lookup
	TestFalse(TEXT("On the belt"), Index.IsFree(ChunkBox(3, 4, 0, 1, 1, 1)));
	TestFalse(TEXT("A box overlapping the belt a little"), Index.IsFree(ChunkBox(2, 3, 0, 2, 2, 1)));
	TestTrue(TEXT("Beside the belt"), Index.IsFree(ChunkBox(4, 4, 0, 1, 1, 1)));
	TestTrue(TEXT("On top of the belt, face to face"), Index.IsFree(ChunkBox(3, 4, 1, 1, 1, 1)));
	TestFalse(TEXT("In the corner of the big box across the border"), Index.IsFree(ChunkBox(19, 19, 1, 1, 1, 1)));
	TestTrue(TEXT("Above the big box"), Index.IsFree(ChunkBox(19, 19, 2, 1, 1, 1)));
	TestEqual(TEXT("The belt's cell"), Index.At({ 3, 4, 0 }), 7);
	TestEqual(TEXT("The big box found from the far chunk"), Index.At({ 19, 19, 1 }), 9);
	TestEqual(TEXT("A cell beside"), Index.At({ 4, 4, 0 }), -1);
	TestEqual(TEXT("A cell above"), Index.At({ 3, 4, 1 }), -1);

	// A query finds each structure once, in ascending order, though the big box is in four chunks
	TArray<EntitySlot> Found = ChunkFindAll(Index, ChunkBox(0, 0, 0, 32, 32, 4));
	TestTrue(TEXT("Both, once each, ascending"), Found.Num() == 2 && Found[0] == 7 && Found[1] == 9);
	Found = ChunkFindAll(Index, ChunkBox(18, 18, 0, 2, 2, 1));
	TestTrue(TEXT("Only the big box far from the belt"), Found.Num() == 1 && Found[0] == 9);
	TArray<EntitySlot> Appended = { 100 };
	Index.Find(ChunkBox(0, 0, 0, 32, 32, 4), Appended);
	TestTrue(TEXT("Appends after what is there"), Appended.Num() == 3 && Appended[0] == 100 && Appended[1] == 7 && Appended[2] == 9);

	// What is refused changes nothing
	const int32 Before = Index.NumEntries();
	TestFalse(TEXT("A negative slot"), Index.Add(-1, ChunkBox(40, 40, 0, 1, 1, 1)));
	TestFalse(TEXT("Not in the world"), Index.Add(1, ChunkBox(WorldSide - 1, 0, 0, 2, 1, 1)));
	TestFalse(TEXT("Wider than a chunk"), Index.Add(1, ChunkBox(40, 40, 0, CellsPerChunk + 1, 1, 1)));
	TestFalse(TEXT("Deeper than a chunk"), Index.Add(1, ChunkBox(40, 40, 0, 1, CellsPerChunk + 1, 1)));
	TestFalse(TEXT("Taller than allowed"), Index.Add(1, ChunkBox(40, 40, 0, 1, 1, MaxBoxHeight + 1)));
	TestTrue(TEXT("As tall as allowed"), Index.Add(1, ChunkBox(40, 40, 0, 1, 1, MaxBoxHeight)));
	TestTrue(TEXT("As wide and deep as a chunk"), Index.Add(2, ChunkBox(64, 64, 0, CellsPerChunk, CellsPerChunk, 1)));
	TestTrue(TEXT("A slot goes in"), Index.Add(3, ChunkBox(100, 100, 0, 1, 1, 1)));
	TestFalse(TEXT("The same slot at the same height twice"), Index.Add(3, ChunkBox(100, 100, 0, 1, 1, 1)));
	TestTrue(TEXT("The one that went in is taken out again"), Index.Remove(3, ChunkBox(100, 100, 0, 1, 1, 1)));
	TestEqual(TEXT("Nothing was added by the refusals"), Index.NumEntries(), Before + 1 + 1);
	TestFalse(TEXT("Removing what was not added"), Index.Remove(55, ChunkBox(3, 4, 0, 1, 1, 1)));
	TestFalse(TEXT("Removing with another box"), Index.Remove(7, ChunkBox(3, 5, 0, 1, 1, 1)));
	TestFalse(TEXT("Removing with a box that touches other chunks than it was added to"), Index.Remove(7, ChunkBox(3, 4, 0, 14, 1, 1)));
	TestEqual(TEXT("Still all there"), Index.NumEntries(), Before + 2);

	// Removing takes a structure out of every chunk it was in
	TestTrue(TEXT("Remove the big box"), Index.Remove(9, ChunkBox(12, 12, 0, 8, 8, 2)));
	TestEqual(TEXT("Its four entries are gone"), Index.NumEntries(), Before + 2 - 4);
	TestTrue(TEXT("Its place is free"), Index.IsFree(ChunkBox(12, 12, 0, 8, 8, 2)));
	TestEqual(TEXT("No longer found"), Index.At({ 19, 19, 1 }), -1);
	Index.Reset();
	TestEqual(TEXT("Reset empties it"), Index.NumEntries(), 0);
	TestTrue(TEXT("And everything is free"), Index.IsFree(ChunkBox(3, 4, 0, 1, 1, 1)));
	return true;
}

bool FDFSimChunksRandomTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// A crowded corner of the world (a few chunks, with the borders in it), and boxes of all sizes at all heights, against a plain list of boxes
	FRandomStream Random(2025);
	struct FPlaced
	{
		EntitySlot Slot;
		FCellBox Box;
	};
	TArray<FPlaced> Placed;
	FChunkIndex Index;
	FChunkIndex Reversed;
	EntitySlot NextSlot = 0;
	const auto RandomBox = [&]() {
		return ChunkBox(Random.RandRange(0, 60), Random.RandRange(0, 60), Random.RandRange(0, 70), Random.RandRange(1, CellsPerChunk), Random.RandRange(1, CellsPerChunk), Random.RandRange(1, 6));
	};
	const auto BruteFree = [&](const FCellBox& Query) {
		for (const FPlaced& Other : Placed)
		{
			if (Overlaps(Other.Box, Query))
			{
				return false;
			}
		}
		return true;
	};

	bool bFreeAgrees = true;
	for (int32 Try = 0; Try < 3000; ++Try)
	{
		const FCellBox Candidate = RandomBox();
		// What the index says of a placement is what a plain search says
		bFreeAgrees = bFreeAgrees && Index.IsFree(Candidate) == BruteFree(Candidate);
		if (BruteFree(Candidate))
		{
			if (!Index.Add(NextSlot, Candidate))
			{
				AddError(TEXT("A box of a legal size was refused"));
				return false;
			}
			Placed.Add({ NextSlot++, Candidate });
		}
		else if (Random.RandRange(0, 3) == 0 && !Placed.IsEmpty())
		{
			// Some are taken down again
			const int32 Which = Random.RandRange(0, Placed.Num() - 1);
			if (!Index.Remove(Placed[Which].Slot, Placed[Which].Box))
			{
				AddError(TEXT("A structure that was added could not be removed"));
				return false;
			}
			Placed.RemoveAtSwap(Which);
		}
	}
	TestTrue(TEXT("IsFree agrees with a search of every box"), bFreeAgrees);
	TestTrue(TEXT("A good number were placed"), Placed.Num() > 100);

	// Queries of all sizes find what a search of every box finds, once each and ascending
	bool bFindAgrees = true;
	for (int32 Try = 0; Try < 400; ++Try)
	{
		const FCellBox Query = ChunkBox(Random.RandRange(0, 70), Random.RandRange(0, 70), Random.RandRange(0, 75), Random.RandRange(1, 40), Random.RandRange(1, 40), Random.RandRange(1, 12));
		TArray<EntitySlot> Expected;
		for (const FPlaced& Other : Placed)
		{
			if (Overlaps(Other.Box, Query))
			{
				Expected.Add(Other.Slot);
			}
		}
		Expected.Sort();
		bFindAgrees = bFindAgrees && ChunkFindAll(Index, Query) == Expected;
	}
	TestTrue(TEXT("Find agrees with a search of every box"), bFindAgrees);

	// A lookup by cell finds the structure that has it, and no structure's cells are shared
	bool bAtAgrees = true;
	for (int32 Try = 0; Try < 2000; ++Try)
	{
		const FCell Cell = { static_cast<int16>(Random.RandRange(0, 75)), static_cast<int16>(Random.RandRange(0, 75)), static_cast<int16>(Random.RandRange(0, 80)) };
		EntitySlot Expected = -1;
		for (const FPlaced& Other : Placed)
		{
			if (Contains(Other.Box, Cell))
			{
				Expected = Other.Slot;
			}
		}
		bAtAgrees = bAtAgrees && Index.At(Cell) == Expected;
	}
	TestTrue(TEXT("At agrees with a search of every box"), bAtAgrees);

	// What the index holds does not depend on the order things were added in: the same structures added backwards hold the same chunks, entry for entry
	for (int32 Which = Placed.Num() - 1; Which >= 0; --Which)
	{
		if (!Reversed.Add(Placed[Which].Slot, Placed[Which].Box))
		{
			AddError(TEXT("The reversed index refused a box"));
			return false;
		}
	}
	TestEqual(TEXT("The same number of entries"), Reversed.NumEntries(), Index.NumEntries());
	bool bSame = true;
	bool bSorted = true;
	for (int32 Y = 0; Y < 6; ++Y)
	{
		for (int32 X = 0; X < 6; ++X)
		{
			const TConstArrayView<FChunkEntry> A = Index.GetChunk(X, Y);
			const TConstArrayView<FChunkEntry> B = Reversed.GetChunk(X, Y);
			bSame = bSame && A.Num() == B.Num();
			for (int32 At = 0; bSame && At < A.Num(); ++At)
			{
				bSame = A[At].Slot == B[At].Slot && A[At].Box.Corner == B[At].Box.Corner;
			}
			for (int32 At = 1; At < A.Num(); ++At)
			{
				bSorted = bSorted && (A[At - 1].Level() < A[At].Level() || (A[At - 1].Level() == A[At].Level() && A[At - 1].Slot < A[At].Slot));
			}
		}
	}
	TestTrue(TEXT("The chunks are the same whichever order the structures went in"), bSame);
	TestTrue(TEXT("Each chunk is in order of the height of the bottom and then the slot"), bSorted);

	// Taking everything out leaves it empty
	for (const FPlaced& Other : Placed)
	{
		if (!Index.Remove(Other.Slot, Other.Box))
		{
			AddError(TEXT("Removing everything failed"));
			return false;
		}
	}
	TestEqual(TEXT("Empty again"), Index.NumEntries(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
