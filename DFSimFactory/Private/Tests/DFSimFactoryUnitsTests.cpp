// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactoryUnits.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_UNITS_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimUnitsFloorTest, "DFSim.Factory.Units.Floor", DFSIM_UNITS_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimUnitsBoxTest, "DFSim.Factory.Units.Box", DFSIM_UNITS_TEST_FLAGS)

namespace
{
	DFSim::FCellBox Box(int32 X, int32 Y, int32 Level, int32 Width, int32 Depth, int32 Height)
	{
		DFSim::FCellBox Result;
		Result.Corner = { static_cast<int16>(X), static_cast<int16>(Y), static_cast<int16>(Level) };
		Result.Width = static_cast<int16>(Width);
		Result.Depth = static_cast<int16>(Depth);
		Result.Height = static_cast<int16>(Height);
		return Result;
	}
} // namespace

bool FDFSimUnitsFloorTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// Division that rounds down, around zero and at the chunk borders, where rounding toward zero would put -1 in chunk 0
	TestEqual(TEXT("0 / 16"), FloorDiv(0, 16), 0);
	TestEqual(TEXT("15 / 16"), FloorDiv(15, 16), 0);
	TestEqual(TEXT("16 / 16"), FloorDiv(16, 16), 1);
	TestEqual(TEXT("-1 / 16 is chunk -1, not 0"), FloorDiv(-1, 16), -1);
	TestEqual(TEXT("-15 / 16"), FloorDiv(-15, 16), -1);
	TestEqual(TEXT("-16 / 16 is exactly -1"), FloorDiv(-16, 16), -1);
	TestEqual(TEXT("-17 / 16"), FloorDiv(-17, 16), -2);
	TestEqual(TEXT("The last cell's chunk"), FloorDiv(WorldSide - 1, 16), ChunksPerSide - 1);
	TestEqual(TEXT("The lowest int32 does not overflow"), FloorDiv(MIN_int32, 16), MIN_int32 / 16);
	TestEqual(TEXT("A divisor of 1 changes nothing"), FloorDiv(-7, 1), -7);

	// The remainder is never negative, and quotient and remainder put the value back together
	TestEqual(TEXT("-1 mod 16"), FloorMod(-1, 16), 15);
	TestEqual(TEXT("-16 mod 16"), FloorMod(-16, 16), 0);
	TestEqual(TEXT("17 mod 16"), FloorMod(17, 16), 1);
	bool bAgrees = true;
	for (int32 Value = -100; Value <= 100; ++Value)
	{
		const int32 Quotient = FloorDiv(Value, 16);
		const int32 Remainder = FloorMod(Value, 16);
		bAgrees = bAgrees && Remainder >= 0 && Remainder < 16 && Quotient * 16 + Remainder == Value;
	}
	TestTrue(TEXT("Quotient * divisor + remainder is the value, for -100 to 100"), bAgrees);

	// Chunks of a column or row of cells
	TestEqual(TEXT("Cell 0 is in chunk 0"), ChunkOf(0), 0);
	TestEqual(TEXT("Cell 4095 is in chunk 255"), ChunkOf(4095), 255);
	TestEqual(TEXT("A place inside the chunk"), CellInChunk(35), 3);
	TestEqual(TEXT("A chunk is 16 cells and a world has 256 on a side"), CellsPerChunk * ChunksPerSide, WorldSide);
	return true;
}

bool FDFSimUnitsBoxTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// What is in the world: the far side within the limits on every axis, and a box has at least one cell
	TestTrue(TEXT("A cell at the origin"), IsInWorld(Box(0, 0, 0, 1, 1, 1)));
	TestTrue(TEXT("The last cell of the world"), IsInWorld(Box(WorldSide - 1, WorldSide - 1, MaxLevels - 1, 1, 1, 1)));
	TestFalse(TEXT("One cell too wide at the east edge"), IsInWorld(Box(WorldSide - 1, 0, 0, 2, 1, 1)));
	TestFalse(TEXT("One cell too deep at the south edge"), IsInWorld(Box(0, WorldSide - 1, 0, 1, 2, 1)));
	TestFalse(TEXT("One level too high"), IsInWorld(Box(0, 0, MaxLevels - 1, 1, 1, 2)));
	TestFalse(TEXT("A corner below zero"), IsInWorld(Box(-1, 0, 0, 2, 1, 1)));
	TestFalse(TEXT("A level below zero"), IsInWorld(Box(0, 0, -1, 1, 1, 2)));
	TestFalse(TEXT("No width"), IsInWorld(Box(0, 0, 0, 0, 1, 1)));
	TestFalse(TEXT("No height"), IsInWorld(Box(0, 0, 0, 1, 1, 0)));

	// Cells inside a box: the far side is outside
	const FCellBox Block = Box(4, 5, 2, 3, 2, 2);
	TestTrue(TEXT("The corner is inside"), Contains(Block, { 4, 5, 2 }));
	TestTrue(TEXT("The far corner's last cell is inside"), Contains(Block, { 6, 6, 3 }));
	TestFalse(TEXT("One past in width"), Contains(Block, { 7, 5, 2 }));
	TestFalse(TEXT("One past in depth"), Contains(Block, { 4, 7, 2 }));
	TestFalse(TEXT("One past in height"), Contains(Block, { 4, 5, 4 }));
	TestFalse(TEXT("One before"), Contains(Block, { 3, 5, 2 }));

	// Overlap: a shared cell, on every axis at once. Face to face is not an overlap
	TestTrue(TEXT("A box overlaps itself"), Overlaps(Block, Block));
	TestTrue(TEXT("Sharing one cell at a corner"), Overlaps(Block, Box(6, 6, 3, 2, 2, 2)));
	TestFalse(TEXT("Touching in x"), Overlaps(Block, Box(7, 5, 2, 1, 1, 1)));
	TestFalse(TEXT("Touching in y"), Overlaps(Block, Box(4, 7, 2, 1, 1, 1)));
	TestFalse(TEXT("Standing on top is not an overlap"), Overlaps(Block, Box(4, 5, 4, 3, 2, 1)));
	TestFalse(TEXT("Standing under is not an overlap"), Overlaps(Block, Box(4, 5, 1, 3, 2, 1)));
	TestTrue(TEXT("One inside another"), Overlaps(Box(0, 0, 0, 16, 16, 10), Box(3, 3, 3, 1, 1, 1)));
	TestTrue(TEXT("It does not matter which is asked"), Overlaps(Box(3, 3, 3, 1, 1, 1), Box(0, 0, 0, 16, 16, 10)));
	TestFalse(TEXT("Far apart"), Overlaps(Box(0, 0, 0, 1, 1, 1), Box(100, 100, 100, 1, 1, 1)));

	// The chunks a box touches: at most four for a box up to a chunk wide
	FChunkRange Range = ChunksTouched(Box(0, 0, 0, 16, 16, 1));
	TestTrue(TEXT("A whole chunk touches one"), Range.Count() == 1 && Range.MinX == 0 && Range.MaxX == 0);
	Range = ChunksTouched(Box(16, 16, 0, 16, 16, 1));
	TestTrue(TEXT("The next chunk, exactly"), Range.Count() == 1 && Range.MinX == 1 && Range.MinY == 1);
	Range = ChunksTouched(Box(8, 8, 0, 16, 16, 1));
	TestTrue(TEXT("Straddling both borders touches four"), Range.Count() == 4 && Range.MinX == 0 && Range.MaxX == 1 && Range.MinY == 0 && Range.MaxY == 1);
	Range = ChunksTouched(Box(15, 3, 0, 2, 1, 1));
	TestTrue(TEXT("Straddling one border touches two"), Range.Count() == 2 && Range.MinX == 0 && Range.MaxX == 1 && Range.MinY == 0 && Range.MaxY == 0);
	Range = ChunksTouched(Box(WorldSide - 1, WorldSide - 1, 0, 1, 1, 1));
	TestTrue(TEXT("The last cell is in the last chunk"), Range.Count() == 1 && Range.MinX == ChunksPerSide - 1 && Range.MinY == ChunksPerSide - 1);

	// Areas, volumes and distances are 64 bits: the largest sizes would overflow 32 bits
	TestEqual(TEXT("Footprint"), Footprint(Box(0, 0, 0, 3, 2, 5)), static_cast<int64>(6));
	TestEqual(TEXT("Volume"), Volume(Box(0, 0, 0, 3, 2, 5)), static_cast<int64>(30));
	TestEqual(TEXT("The largest footprint does not overflow"), Footprint(Box(0, 0, 0, MAX_int16, MAX_int16, 1)), static_cast<int64>(MAX_int16) * MAX_int16);
	TestEqual(TEXT("The largest volume does not overflow"), Volume(Box(0, 0, 0, MAX_int16, MAX_int16, MAX_int16)), static_cast<int64>(MAX_int16) * MAX_int16 * MAX_int16);
	TestEqual(TEXT("Distance squared"), DistanceSquared({ 0, 0, 0 }, { 3, 4, 12 }), static_cast<int64>(169));
	TestEqual(TEXT("Across the whole world"), DistanceSquared({ 0, 0, 0 }, { WorldSide - 1, WorldSide - 1, MaxLevels - 1 }),
		static_cast<int64>(WorldSide - 1) * (WorldSide - 1) * 2 + static_cast<int64>(MaxLevels - 1) * (MaxLevels - 1));
	TestEqual(TEXT("Both ways are the same"), DistanceSquared({ 9, 1, 0 }, { 2, 5, 1 }), DistanceSquared({ 2, 5, 1 }, { 9, 1, 0 }));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
