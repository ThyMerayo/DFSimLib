// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Replay/ByteStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_BOXES_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBoxesContentTest, "DFSim.Factory.Boxes.Content", DFSIM_BOXES_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBoxesPlaceTest, "DFSim.Factory.Boxes.Place", DFSIM_BOXES_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBoxesLinkTest, "DFSim.Factory.Boxes.Link", DFSIM_BOXES_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBoxesSaveTest, "DFSim.Factory.Boxes.Save", DFSIM_BOXES_TEST_FLAGS)

namespace
{
	using namespace DFSim;

	// The runtime indices of the kinds the content of these tests adds to the base game's: a chest 3 wide and 2 deep (and 2 tall), and a miner 2 by 2
	constexpr int32 WideChestKind = 6;
	constexpr int32 WideMinerKind = 7;

	FContent MakeBoxContent()
	{
		FContent Content = FContent::MakeBase();
		FStructureDef Chest;
		Chest.Id = 6;
		Chest.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Chest.Width = 3;
		Chest.Depth = 2;
		Chest.Height = 2;
		Content.AddKind(Chest);
		FStructureDef Miner;
		Miner.Id = 7;
		Miner.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Miner)).Machine;
		Miner.bRequiresOre = true;
		Miner.Width = 2;
		Miner.Depth = 2;
		Content.AddKind(Miner);
		return Content;
	}

	FCommand BoxCommand(EFactoryCommand Type, int32 X, int32 Y, int32 Kind = 0, int32 Direction = 0)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(Type);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = Direction;
		return Command;
	}

	EFactoryResult PlaceBox(FFactorySimulation& Sim, int32 X, int32 Y, int32 Kind, int32 Direction)
	{
		return Sim.Apply(BoxCommand(EFactoryCommand::Place, X, Y, Kind, Direction));
	}

	EFactoryResult RemoveBox(FFactorySimulation& Sim, int32 X, int32 Y)
	{
		return Sim.Apply(BoxCommand(EFactoryCommand::Remove, X, Y));
	}

	void StepBoxes(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	constexpr int32 BoxEast = static_cast<int32>(EDirection::East);
	constexpr int32 BoxNorth = static_cast<int32>(EDirection::North);
	constexpr int32 BoxWest = static_cast<int32>(EDirection::West);
	constexpr int32 BoxBelt = static_cast<int32>(EBuilding::Belt);
} // namespace

bool FDFSimBoxesContentTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeBoxContent();
	TestTrue(TEXT("The base content has boxes of one cell"), FContent::MakeBase().GetDef(static_cast<uint32>(EBuilding::Furnace)).Width == 1);
	TestTrue(TEXT("Content with boxes is valid"), Content.Validate() == EContentError::None);
	TestNotEqual(TEXT("The boxes are part of the hash of the content"), Content.Hash(), FContent::MakeBase().Hash());

	// A box is a cell or more and fits a chunk (16 cells) and MaxBoxHeight levels
	const auto Sized = [](int32 Width, int32 Depth, int32 Height) {
		FContent Sized = FContent::MakeBase();
		FStructureDef Def;
		Def.Id = 6;
		Def.Machine = Sized.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Def.Width = static_cast<uint8>(Width);
		Def.Depth = static_cast<uint8>(Depth);
		Def.Height = static_cast<uint8>(Height);
		Sized.AddKind(Def);
		return Sized.Validate();
	};
	TestTrue(TEXT("The largest box"), Sized(CellsPerChunk, CellsPerChunk, MaxBoxHeight) == EContentError::None);
	TestTrue(TEXT("No width"), Sized(0, 1, 1) == EContentError::BadSize);
	TestTrue(TEXT("No depth"), Sized(1, 0, 1) == EContentError::BadSize);
	TestTrue(TEXT("No height"), Sized(1, 1, 0) == EContentError::BadSize);
	TestTrue(TEXT("Wider than a chunk"), Sized(CellsPerChunk + 1, 1, 1) == EContentError::BadSize);
	TestTrue(TEXT("Deeper than a chunk"), Sized(1, CellsPerChunk + 1, 1) == EContentError::BadSize);
	TestTrue(TEXT("Taller than the most"), Sized(1, 1, MaxBoxHeight + 1) == EContentError::BadSize);
	return true;
}

bool FDFSimBoxesPlaceTest::RunTest(const FString& Parameters)
{
	FFactorySimulation Sim(11, MakeBoxContent());

	// The box turns a quarter at a time: width and depth swap facing north or south
	TestEqual(TEXT("BoxEast: wide"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxEast).Width), 3);
	TestEqual(TEXT("BoxEast: deep"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxEast).Depth), 2);
	TestEqual(TEXT("BoxNorth: narrow"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxNorth).Width), 2);
	TestEqual(TEXT("BoxNorth: deeper"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxNorth).Depth), 3);
	TestEqual(TEXT("BoxWest: as east"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxWest).Width), 3);
	TestEqual(TEXT("The height does not turn"), static_cast<int32>(Sim.BoxFor(4, 4, WideChestKind, BoxNorth).Height), 2);

	// A structure is on every cell of its box and on no other
	TestTrue(TEXT("Builds"), PlaceBox(Sim, 4, 4, WideChestKind, BoxEast) == EFactoryResult::Done);
	bool bAllCells = true;
	bool bNoOthers = true;
	const FEntityId Id = Sim.FindAt(4, 4);
	for (int32 Y = 3; Y <= 6; ++Y)
	{
		for (int32 X = 3; X <= 7; ++X)
		{
			const bool bInside = X >= 4 && X <= 6 && Y >= 4 && Y <= 5;
			const FEntityId There = Sim.FindAt(X, Y);
			if (bInside)
			{
				bAllCells = bAllCells && There.Index == Id.Index && Sim.GetTile(X, Y).Building == WideChestKind;
			}
			else
			{
				bNoOthers = bNoOthers && !There.IsValid();
			}
		}
	}
	TestTrue(TEXT("Every cell of the box has the structure"), bAllCells);
	TestTrue(TEXT("No cell around it does"), bNoOthers);
	TestEqual(TEXT("One structure"), Sim.CountBuildings(), 1);

	// Refused where the box meets another, from any side and by any kind
	TestTrue(TEXT("A belt on its middle cell"), PlaceBox(Sim, 5, 4, BoxBelt, BoxEast) == EFactoryResult::Occupied);
	TestTrue(TEXT("A belt on its far corner"), PlaceBox(Sim, 6, 5, BoxBelt, BoxEast) == EFactoryResult::Occupied);
	TestTrue(TEXT("Another that shares one cell"), PlaceBox(Sim, 6, 5, WideChestKind, BoxEast) == EFactoryResult::Occupied);
	TestTrue(TEXT("Another that shares one cell, from the other corner"), PlaceBox(Sim, 2, 3, WideChestKind, BoxEast) == EFactoryResult::Occupied);
	TestTrue(TEXT("Another turned across it"), PlaceBox(Sim, 5, 2, WideChestKind, BoxNorth) == EFactoryResult::Occupied);
	TestTrue(TEXT("Beside it, face to face"), PlaceBox(Sim, 7, 4, WideChestKind, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("Above it, face to face"), PlaceBox(Sim, 4, 2, WideChestKind, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("Turned, below it"), PlaceBox(Sim, 4, 6, WideChestKind, BoxNorth) == EFactoryResult::Done);

	// The edges of the map are the box's, not only its corner's
	TestTrue(TEXT("The corner on the last column, 3 wide"), PlaceBox(Sim, FFactorySimulation::Width - 1, 20, WideChestKind, BoxEast) == EFactoryResult::OutOfBounds);
	TestTrue(TEXT("Just fits, 3 wide"), PlaceBox(Sim, FFactorySimulation::Width - 3, 20, WideChestKind, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("Turned it is 3 deep: past the last row"), PlaceBox(Sim, 20, FFactorySimulation::Height - 2, WideChestKind, BoxNorth) == EFactoryResult::OutOfBounds);
	TestTrue(TEXT("Turned, just fits"), PlaceBox(Sim, 20, FFactorySimulation::Height - 3, WideChestKind, BoxNorth) == EFactoryResult::Done);
	TestTrue(TEXT("A corner off the map"), PlaceBox(Sim, -1, 0, WideChestKind, BoxEast) == EFactoryResult::OutOfBounds);
	TestTrue(TEXT("CheckPlace says what Place did"), Sim.CheckPlace(5, 4, BoxBelt, BoxEast) == EFactoryResult::Occupied);

	// Taking down from any cell takes down all of it, and its cells are free again
	const int32 Before = Sim.CountBuildings();
	TestTrue(TEXT("Remove from a cell that is not the corner"), RemoveBox(Sim, 6, 5) == EFactoryResult::Done);
	TestEqual(TEXT("One fewer"), Sim.CountBuildings(), Before - 1);
	TestFalse(TEXT("The corner is empty"), Sim.FindAt(4, 4).IsValid());
	TestFalse(TEXT("The far cell is empty"), Sim.FindAt(6, 5).IsValid());
	TestFalse(TEXT("The old id is stale"), Sim.IsAlive(Id));
	TestTrue(TEXT("Taking it down again finds nothing"), RemoveBox(Sim, 5, 4) == EFactoryResult::Empty);
	TestTrue(TEXT("The space takes another"), PlaceBox(Sim, 4, 4, WideChestKind, BoxEast) == EFactoryResult::Done);

	// A kind that needs ore needs it under every cell
	int32 OreX = -1;
	int32 OreY = -1;
	int32 PartialX = -1;
	int32 PartialY = -1;
	for (int32 Y = 0; Y + 1 < FFactorySimulation::Height; ++Y)
	{
		for (int32 X = 0; X + 1 < FFactorySimulation::Width; ++X)
		{
			const int32 Count = Sim.GetTile(X, Y).Ore + Sim.GetTile(X + 1, Y).Ore + Sim.GetTile(X, Y + 1).Ore + Sim.GetTile(X + 1, Y + 1).Ore;
			if (Count == 4 && OreX < 0 && Sim.CheckPlace(X, Y, BoxBelt, BoxEast) == EFactoryResult::Done && Sim.CheckPlace(X + 1, Y + 1, BoxBelt, BoxEast) == EFactoryResult::Done)
			{
				OreX = X;
				OreY = Y;
			}
			if (Count > 0 && Count < 4 && PartialX < 0)
			{
				PartialX = X;
				PartialY = Y;
			}
		}
	}
	if (TestTrue(TEXT("Found ore under a 2 by 2 and ore under part of one"), OreX >= 0 && PartialX >= 0))
	{
		TestTrue(TEXT("Ore under only some cells is not enough"), Sim.CheckPlace(PartialX, PartialY, WideMinerKind, BoxEast) != EFactoryResult::Done);
		TestTrue(TEXT("Ore under all of them is"), PlaceBox(Sim, OreX, OreY, WideMinerKind, BoxEast) == EFactoryResult::Done);
	}
	return true;
}

bool FDFSimBoxesLinkTest::RunTest(const FString& Parameters)
{
	FFactorySimulation Sim(11, MakeBoxContent());
	const uint32 Ore = static_cast<uint32>(EItem::Ore);

	// A belt faces a cell of the box and so delivers into it, whichever cell it is
	TestTrue(TEXT("A belt first"), PlaceBox(Sim, 3, 5, BoxBelt, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("Then the chest across from it, which has its corner a row above"), PlaceBox(Sim, 4, 4, WideChestKind, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("An ore on the belt"), Sim.Inject(3, 5, Ore));
	StepBoxes(Sim, 40);
	TestEqual(TEXT("It reached the chest, and is counted on any of its cells"), Sim.GetStored(6, 4, Ore), 1u);
	TestEqual(TEXT("The belt is empty"), Sim.GetTile(3, 5).Stored, 0u);

	// Taking the chest down leaves the belt facing nothing: the next ore stays
	TestTrue(TEXT("Taken down by its far cell"), RemoveBox(Sim, 6, 5) == EFactoryResult::Done);
	TestTrue(TEXT("Another ore"), Sim.Inject(3, 5, Ore));
	StepBoxes(Sim, 40);
	TestEqual(TEXT("It waits on the belt"), Sim.GetTile(3, 5).Stored, 1u);

	// Placing it again, with the belt across from a different cell of it, links it again
	TestTrue(TEXT("The chest back, one row lower"), PlaceBox(Sim, 4, 5, WideChestKind, BoxEast) == EFactoryResult::Done);
	StepBoxes(Sim, 40);
	TestEqual(TEXT("The waiting ore went in"), Sim.GetStored(4, 5, Ore), 1u);

	// The incremental hash agrees with one from scratch through all of it
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimBoxesSaveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeBoxContent();
	FFactorySimulation Sim(11, Content);
	TestTrue(TEXT("A wide chest"), PlaceBox(Sim, 4, 4, WideChestKind, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("A wide chest turned"), PlaceBox(Sim, 10, 10, WideChestKind, BoxNorth) == EFactoryResult::Done);
	TestTrue(TEXT("A belt against the first"), PlaceBox(Sim, 3, 5, BoxBelt, BoxEast) == EFactoryResult::Done);
	TestTrue(TEXT("An ore on it"), Sim.Inject(3, 5, static_cast<uint32>(EItem::Ore)));
	StepBoxes(Sim, 40);

	FByteWriter Saved;
	Sim.Save(Saved);
	FFactorySimulation Same(99, Content);
	FByteReader Reader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	if (!TestTrue(TEXT("Loads"), Same.Load(Reader)))
	{
		return false;
	}
	TestEqual(TEXT("The same hash"), Same.Hash(), Sim.Hash());
	TestTrue(TEXT("The boxes are known again: a cell of the first"), Same.FindAt(6, 5).IsValid() && Same.FindAt(6, 5).Index == Sim.FindAt(4, 4).Index);
	TestTrue(TEXT("A cell of the turned one"), Same.FindAt(11, 12).IsValid());
	TestTrue(TEXT("Nothing builds over them"), Same.CheckPlace(5, 4, BoxBelt, BoxEast) == EFactoryResult::Occupied);
	StepBoxes(Sim, 20);
	StepBoxes(Same, 20);
	TestEqual(TEXT("They go on the same"), Same.Hash(), Sim.Hash());

	// Saved boxes that overlap, or leave the map, are refused. The slots are the last bytes, all of one size, and a slot's cell is at the fifth byte.
	FFactorySimulation Empty(11, Content);
	FByteWriter EmptyBytes;
	Empty.Save(EmptyBytes);
	const int32 SlotsAt = EmptyBytes.Bytes.Num();
	const int32 SlotSize = (Saved.Bytes.Num() - SlotsAt) / Sim.GetSlotCount();
	const int32 CellAt = 4;
	const auto SetCell = [&](TArray<uint8>& Bytes, int32 Slot, int32 X, int32 Y) {
		const uint32 Cell = static_cast<uint32>(FFactorySimulation::IndexOf(X, Y));
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Bytes[SlotsAt + Slot * SlotSize + CellAt + Index] = static_cast<uint8>(Cell >> (8 * Index));
		}
	};
	const auto Refused = [&](const TArray<uint8>& Bytes) {
		FFactorySimulation Target(99, Content);
		FByteReader BadReader(Bytes.GetData(), Bytes.Num());
		return !Target.Load(BadReader);
	};
	{
		TArray<uint8> Fine = Saved.Bytes;
		SetCell(Fine, 0, 5, 20); // the first chest moved to clear ground: still a good save
		TestFalse(TEXT("Moved clear of everything it is fine"), Refused(Fine));
	}
	{
		TArray<uint8> Bad = Saved.Bytes;
		SetCell(Bad, 2, 5, 5); // the belt inside the first chest
		TestTrue(TEXT("A belt inside a chest"), Refused(Bad));
	}
	{
		TArray<uint8> Bad = Saved.Bytes;
		SetCell(Bad, 0, 9, 11); // 3 by 2 at 9, 11 meets the turned one, which is 2 by 3 at 10, 10
		TestTrue(TEXT("A chest over a chest"), Refused(Bad));
	}
	{
		TArray<uint8> Bad = Saved.Bytes;
		SetCell(Bad, 0, FFactorySimulation::Width - 1, 4); // 3 wide from the last column
		TestTrue(TEXT("A chest off the east edge"), Refused(Bad));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
