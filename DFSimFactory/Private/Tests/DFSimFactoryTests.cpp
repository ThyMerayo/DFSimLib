// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Replay/ReplayRunner.h"
#include "Snapshot/Snapshot.h"
#include "Testing/FactoryReplayGenerator.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_FACTORY_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	FCommand Place(int32 X, int32 Y, int32 Building, int32 Direction, uint16 Player = 0)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Player = Player;
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Building;
		Command.Args[3] = Direction;
		return Command;
	}

	FCommand Remove(int32 X, int32 Y)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Remove);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		return Command;
	}

	// The first tile with ore, and the first without
	bool FindTile(const FFactorySimulation& Sim, bool bOre, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X < FFactorySimulation::Width; ++X)
			{
				if ((Sim.GetTile(X, Y).Ore != 0) == bOre)
				{
					OutX = X;
					OutY = Y;
					return true;
				}
			}
		}
		return false;
	}

	int32 CountOre(const FFactorySimulation& Sim)
	{
		int32 Count = 0;
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X < FFactorySimulation::Width; ++X)
			{
				Count += Sim.GetTile(X, Y).Ore;
			}
		}
		return Count;
	}

	// The layout of a save: tick 4, state 8, inc 8, six counters 24, the hash of the content 8, the head of the free list 4, the number of slots 4; then the
	// terrain, one byte per cell, and the slots, each of SlotSize bytes: generation 4, cell 4, next free 4, the kind (the pack 1, the id 2), direction, owner 2, level 2,
	// the stacks (the pack 1, the id of the item 2 and how many 2, StackCount of them: the most stacks the base content's machines have), progress. The offsets
	// below point at an id, with its pack byte just before it.
	constexpr int32 ContentHashAt = 4 + 8 + 8 + 24;
	constexpr int32 FreeHeadAt = ContentHashAt + 8;
	constexpr int32 SlotCountAt = FreeHeadAt + 4;
	constexpr int32 TerrainAt = SlotCountAt + 4;
	constexpr int32 SlotsAt = TerrainAt + FFactorySimulation::TileCount + 8; // the ore, then the hash of the ground (heights and kinds)
	constexpr int32 StackCount = 8;
	constexpr int32 StackBytes = 1 + 2 + 2;
	constexpr int32 SlotSize = 4 + 4 + 4 + 1 + 2 + 1 + 2 + 2 + StackCount * StackBytes + 1;
	constexpr int32 CellAt = 4;
	constexpr int32 NextFreeAt = 8;
	constexpr int32 KindAt = 13;
	constexpr int32 DirectionAt = 15;
	constexpr int32 OwnerAt = 16;
	constexpr int32 LevelAt = 18;
	constexpr int32 StacksAt = 21;
	constexpr int32 ProgressAt = StacksAt - 1 + StackCount * StackBytes;

	// The first stack of a belt or a furnace takes items in; a furnace's second holds what it makes
	constexpr int32 FirstStackAt = StacksAt;
	constexpr int32 SecondStackAt = StacksAt + StackBytes;

	// What the base content says of the furnace and the chest: what the tests of limits compare with
	FMachineParams FurnaceMachine()
	{
		const FContent Content = FContent::MakeBase();
		return Content.GetMachine(Content.GetDef(static_cast<uint32>(EBuilding::Furnace)));
	}

	// Ticks the furnace's batch takes
	uint8 FurnaceTicks()
	{
		const FContent Content = FContent::MakeBase();
		return Content.GetRecipe(FurnaceMachine())->Ticks;
	}

	uint32 OreStackSize()
	{
		return FContent::MakeBase().GetItem(static_cast<uint32>(EItem::Ore)).StackSize;
	}

	// Adds a slot to the bytes of a world, with the kind and cell given, no next free slot and nothing else, and returns where it starts. Each call counts
	// one more slot, so use it on the save of a world that has fewer than 256.
	int32 AppendSlot(TArray<uint8>& Bytes, uint8 Kind, int32 Cell)
	{
		const int32 At = Bytes.Num();
		for (int32 Index = 0; Index < SlotSize; ++Index)
		{
			Bytes.Add(0);
		}
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Bytes[At + CellAt + Index] = static_cast<uint8>(static_cast<uint32>(Cell) >> (8 * Index));
			Bytes[At + NextFreeAt + Index] = 0xff;
		}
		Bytes[At + KindAt] = Kind;
		++Bytes[SlotCountAt];
		return At;
	}

	// Makes the slot Slot the head of the free list
	void SetFreeHead(TArray<uint8>& Bytes, int32 Slot)
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Bytes[FreeHeadAt + Index] = static_cast<uint8>(static_cast<uint32>(Slot) >> (8 * Index));
		}
	}

	// Steps the world that many ticks with no commands
	void StepTicks(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	// A miner on the first ore tile that has room for Belts belts and one more building after it to the east, all
	// facing east; the miner's column and row come back. The last building is left out when End is None.
	bool BuildLine(FFactorySimulation& Sim, int32 Belts, EBuilding End, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X + Belts + 1 < FFactorySimulation::Width; ++X)
			{
				if (Sim.GetTile(X, Y).Ore == 0)
				{
					continue;
				}
				const int32 East = static_cast<int32>(EDirection::East);
				bool bOk = Sim.Apply(Place(X, Y, static_cast<int32>(EBuilding::Miner), East)) == EFactoryResult::Done;
				for (int32 Belt = 1; Belt <= Belts; ++Belt)
				{
					bOk = Sim.Apply(Place(X + Belt, Y, static_cast<int32>(EBuilding::Belt), East)) == EFactoryResult::Done && bOk;
				}
				if (End != EBuilding::None)
				{
					bOk = Sim.Apply(Place(X + Belts + 1, Y, static_cast<int32>(End), East)) == EFactoryResult::Done && bOk;
				}
				OutX = X;
				OutY = Y;
				return bOk;
			}
		}
		return false;
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryWorldTest, "DFSim.Factory.World", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryWorldTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const FFactorySimulation A(1);
	const FFactorySimulation B(1);
	const FFactorySimulation C(2);
	TestEqual(TEXT("The same seed makes the same world"), A.Hash(), B.Hash());
	TestNotEqual(TEXT("Another seed makes another one"), A.Hash(), C.Hash());

	const int32 Ore = CountOre(A);
	TestTrue(TEXT("There is some ore"), Ore > 0);
	// Eight deposits of at most 13 tiles
	TestTrue(TEXT("But no more than the deposits can hold"), Ore <= FFactorySimulation::DepositCount * 13);
	TestEqual(TEXT("Nothing is built"), A.CountBuildings(), 0);
	TestEqual(TEXT("At tick zero"), A.GetTick(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryRulesTest, "DFSim.Factory.Rules", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryRulesTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	FFactorySimulation Sim(1);
	int32 OreX = 0, OreY = 0, BareX = 0, BareY = 0;
	if (!TestTrue(TEXT("Found ore"), FindTile(Sim, true, OreX, OreY)) || !TestTrue(TEXT("Found bare ground"), FindTile(Sim, false, BareX, BareY)))
	{
		return false;
	}
	const int32 Belt = static_cast<int32>(EBuilding::Belt);
	const int32 Miner = static_cast<int32>(EBuilding::Miner);
	const int32 North = static_cast<int32>(EDirection::North);

	TestEqual(TEXT("Builds"), Sim.Apply(Place(BareX, BareY, Belt, North, 3)), EFactoryResult::Done);
	const FTile& Built = Sim.GetTile(BareX, BareY);
	TestEqual(TEXT("What was built"), int32(Built.Building), Belt);
	TestEqual(TEXT("Facing"), int32(Built.Direction), North);
	TestEqual(TEXT("By"), int32(Built.Owner), 3);

	TestEqual(TEXT("Not on a taken tile"), Sim.Apply(Place(BareX, BareY, Belt, 0)), EFactoryResult::Occupied);
	TestEqual(TEXT("Not off the map, left"), Sim.Apply(Place(-1, 0, Belt, 0)), EFactoryResult::OutOfBounds);
	TestEqual(TEXT("Not off the map, below"), Sim.Apply(Place(0, FFactorySimulation::Height, Belt, 0)), EFactoryResult::OutOfBounds);
	TestEqual(TEXT("Not nothing"), Sim.Apply(Place(OreX, OreY, 0, 0)), EFactoryResult::BadBuilding);
	TestEqual(TEXT("Not something unknown"), Sim.Apply(Place(OreX, OreY, static_cast<int32>(EBuilding::Count), 0)), EFactoryResult::BadBuilding);
	TestEqual(TEXT("Not a negative one"), Sim.Apply(Place(OreX, OreY, -1, 0)), EFactoryResult::BadBuilding);
	TestEqual(TEXT("Not facing nowhere"), Sim.Apply(Place(OreX, OreY, Belt, static_cast<int32>(EDirection::Count))), EFactoryResult::BadDirection);
	TestEqual(TEXT("Not facing a negative way"), Sim.Apply(Place(OreX, OreY, Belt, -1)), EFactoryResult::BadDirection);

	// The check says what placing would say, and changes nothing
	const uint64 HashBefore = Sim.Hash();
	TestEqual(TEXT("The check of a free tile is Done"), Sim.CheckPlace(BareX + 1, BareY, Belt, 0), EFactoryResult::Done);
	TestEqual(TEXT("The check of a taken tile is Occupied"), Sim.CheckPlace(BareX, BareY, Belt, 0), EFactoryResult::Occupied);
	TestEqual(TEXT("The check of a bad kind"), Sim.CheckPlace(OreX, OreY, 0, 0), EFactoryResult::BadBuilding);
	TestEqual(TEXT("The check off the map"), Sim.CheckPlace(-1, 0, Belt, 0), EFactoryResult::OutOfBounds);
	TestEqual(TEXT("The check of a miner off the ore"), Sim.CheckPlace(BareX + 1, BareY, static_cast<int32>(EBuilding::Miner), 0), EFactoryResult::NeedsOre);
	TestEqual(TEXT("The check leaves the world as it was"), Sim.Hash(), HashBefore);
	TestEqual(TEXT("And the tile is still free"), Sim.Apply(Place(BareX + 1, BareY, Belt, 0)), EFactoryResult::Done);
	// Another bare tile, to see the ore rule on its own
	int32 OtherX = BareX, OtherY = BareY;
	for (int32 X = 0; X < FFactorySimulation::Width; ++X)
	{
		if (Sim.GetTile(X, BareY).Ore == 0 && Sim.GetTile(X, BareY).Building == 0)
		{
			OtherX = X;
			break;
		}
	}
	TestEqual(TEXT("A miner needs ore, on a free tile"), Sim.Apply(Place(OtherX, OtherY, Miner, 0)), EFactoryResult::NeedsOre);
	TestEqual(TEXT("A miner goes on ore"), Sim.Apply(Place(OreX, OreY, Miner, 0)), EFactoryResult::Done);
	TestEqual(TEXT("And the ore stays under it"), int32(Sim.GetTile(OreX, OreY).Ore), 1);

	TestEqual(TEXT("Taking down"), Sim.Apply(Remove(OreX, OreY)), EFactoryResult::Done);
	const FTile& Cleared = Sim.GetTile(OreX, OreY);
	TestEqual(TEXT("Nothing is left"), int32(Cleared.Building) + int32(Cleared.Direction) + int32(Cleared.Owner), 0);
	TestEqual(TEXT("But the ore"), int32(Cleared.Ore), 1);
	TestEqual(TEXT("Nothing to take down twice"), Sim.Apply(Remove(OreX, OreY)), EFactoryResult::Empty);
	TestEqual(TEXT("Not off the map"), Sim.Apply(Remove(99, 0)), EFactoryResult::OutOfBounds);

	FCommand Unknown;
	Unknown.Type = 77;
	TestEqual(TEXT("An unknown command"), Sim.Apply(Unknown), EFactoryResult::UnknownCommand);

	// Step counts what was refused and moves on a tick whatever the commands were
	FFactorySimulation Stepped(1);
	const FCommand Commands[] = { Place(BareX, BareY, Belt, 0), Place(BareX, BareY, Belt, 0), Remove(BareX, BareY), Remove(BareX, BareY), Unknown };
	Stepped.Step(Commands, UE_ARRAY_COUNT(Commands));
	TestEqual(TEXT("Placed"), Stepped.GetPlaced(), 1u);
	TestEqual(TEXT("Removed"), Stepped.GetRemoved(), 1u);
	TestEqual(TEXT("Refused"), Stepped.GetRefused(), 3u);
	TestEqual(TEXT("One tick"), Stepped.GetTick(), 1u);
	TestEqual(TEXT("In order, so the last one finds the tile free again"), Stepped.CountBuildings(), 0);

	FFactorySimulation Idle(1);
	const uint64 Before = Idle.Hash();
	Idle.Step(nullptr, 0);
	TestNotEqual(TEXT("A tick without commands is still a tick"), Idle.Hash(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryGoldenTest, "DFSim.Factory.Golden", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryGoldenTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// The first factory game of Tools/ReplayTool/golden.txt, which is recorded outside the engine with a stand-in for Core: the same numbers here are what shows
	// that the stand-in behaves as Core does. They change with the rules, together with golden.txt
	const FReplay Replay = RecordFactoryReplay(1, 20000, 1000, 4);
	TestEqual(TEXT("Commands"), Replay.Commands.Num(), 29947);
	if (TestEqual(TEXT("Checksums"), Replay.Checksums.Num(), 20))
	{
		TestEqual(TEXT("First checksum"), Replay.Checksums[0], static_cast<uint64>(0x66fd5276c23b14c2ull));
		TestEqual(TEXT("Last checksum"), Replay.Checksums[19], static_cast<uint64>(0xd876d7776622625bull));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactorySaveTest, "DFSim.Factory.Save", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactorySaveTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	constexpr uint64 Seed = 5;
	constexpr uint32 Ticks = 800;
	constexpr uint32 Interval = 50;
	const FReplay Replay = RecordFactoryReplay(Seed, Ticks, Interval, 4);
	TestTrue(TEXT("The game has commands"), Replay.Commands.Num() > 100);

	// Played to the end and played in two halves through a snapshot give the same checksums
	FFactorySimulation Whole(Seed);
	TArray<uint64> WholeChecksums;
	TestTrue(TEXT("Plays"), RunReplay(Replay, Whole, WholeChecksums));
	TestEqual(TEXT("Matches the recorded checksums"), FindFirstMismatch(WholeChecksums, Replay.Checksums), -1);
	TestTrue(TEXT("Something was built"), Whole.CountBuildings() > 0);
	TestTrue(TEXT("Some commands were refused"), Whole.GetRefused() > 0);

	FFactorySimulation First(Seed);
	TArray<uint64> Ignored;
	TestTrue(TEXT("First half"), RunReplay(Replay, First, Ignored, 0, 350));
	const FSnapshot Snapshot = FSnapshot::Capture(First, FFactorySimulation::Version);
	TestEqual(TEXT("Size"), Snapshot.State.Num(), SlotsAt + First.GetSlotCount() * SlotSize);

	FFactorySimulation Second(Seed + 9);
	TestTrue(TEXT("Restores"), Snapshot.Restore(Second, FFactorySimulation::Version));
	TestEqual(TEXT("Same state"), Second.Hash(), First.Hash());
	TArray<uint64> Rest;
	TestTrue(TEXT("Second half"), RunReplay(Replay, Second, Rest, 350));
	TestEqual(TEXT("The same game to the end"), Second.Hash(), Whole.Hash());
	TestEqual(TEXT("With the same checksums"), Rest.Num(), Replay.Checksums.Num() - 350 / int32(Interval));

	// What Load refuses leaves the world as it was
	FByteWriter Writer;
	Whole.Save(Writer);
	const TArray<uint8>& Good = Writer.Bytes;

	FFactorySimulation Target(Seed);
	const uint64 Untouched = Target.Hash();
	{
		FByteReader Reader(Good);
		TestTrue(TEXT("The good bytes load"), Target.Load(Reader));
		TestEqual(TEXT("To the saved state"), Target.Hash(), Whole.Hash());
	}

	auto ExpectRefused = [&](const TCHAR* What, const TArray<uint8>& Bytes) {
		FFactorySimulation Victim(Seed);
		FByteReader Reader(Bytes);
		TestFalse(What, Victim.Load(Reader));
		TestEqual(*FString::Printf(TEXT("%s leaves the world alone"), What), Victim.Hash(), Untouched);
	};

	for (int32 Length = 0; Length < Good.Num(); Length += 37)
	{
		TArray<uint8> Cut;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			Cut.Add(Good[Index]);
		}
		ExpectRefused(TEXT("A truncated save"), Cut);
	}

	{
		TArray<uint8> Bad = Good;
		Bad[4 + 8] = 0; // an even generator increment
		ExpectRefused(TEXT("An even increment"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[SlotCountAt] = 0x01; // more slots than cells, 1025
		Bad[SlotCountAt + 1] = 0x04;
		ExpectRefused(TEXT("More slots than cells"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[TerrainAt + 0] = 2; // ore that is neither
		ExpectRefused(TEXT("Odd terrain"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[TerrainAt + FFactorySimulation::TileCount] ^= 1; // the hash of another ground
		ExpectRefused(TEXT("Another ground"), Bad);
	}

	// A fresh world has no slots, so any slot can be added to its save in the odd states from there
	FFactorySimulation Empty(Seed);
	FByteWriter EmptyWriter;
	Empty.Save(EmptyWriter);
	TestEqual(TEXT("A world with nothing built has no slots"), EmptyWriter.Bytes.Num(), SlotsAt);
	int32 BareTile = -1;
	int32 OreTile = -1;
	for (int32 Index = 0; Index < FFactorySimulation::TileCount; ++Index)
	{
		const bool bOre = EmptyWriter.Bytes[TerrainAt + Index] != 0;
		if (!bOre && BareTile < 0)
		{
			BareTile = Index;
		}
		if (bOre && OreTile < 0)
		{
			OreTile = Index;
		}
	}
	const uint8 BeltKind = static_cast<KindIndex>(EBuilding::Belt);
	const uint8 ChestKind = static_cast<KindIndex>(EBuilding::Chest);
	const uint8 FurnaceKind = static_cast<KindIndex>(EBuilding::Furnace);
	const uint8 MinerKind = static_cast<KindIndex>(EBuilding::Miner);
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, static_cast<KindIndex>(EBuilding::Count), BareTile);
		(void)At;
		ExpectRefused(TEXT("An unknown building"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + DirectionAt] = static_cast<uint8>(EDirection::Count);
		ExpectRefused(TEXT("An unknown direction"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, 0, -1);
		SetFreeHead(Bad, 0);
		Bad[At + DirectionAt] = 1; // a direction with nothing to face
		ExpectRefused(TEXT("A direction on a free slot"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, 0, -1);
		SetFreeHead(Bad, 0);
		Bad[At + OwnerAt] = 1; // an owner of nothing
		ExpectRefused(TEXT("An owner of a free slot"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, MinerKind, BareTile); // a miner with no ore
		ExpectRefused(TEXT("A miner on bare ground"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, 0, -1);
		SetFreeHead(Bad, 0);
		Bad[At + FirstStackAt] = static_cast<uint8>(EItem::Ore); // an item with nothing to carry it
		Bad[At + FirstStackAt + 2] = 1;
		ExpectRefused(TEXT("An item in a free slot"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + FirstStackAt] = static_cast<uint8>(EItem::Count); // an item that does not exist
		Bad[At + FirstStackAt + 2] = 1;
		ExpectRefused(TEXT("An unknown item"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + SecondStackAt] = static_cast<uint8>(EItem::Ore); // a belt has one stack
		Bad[At + SecondStackAt + 2] = 1;
		ExpectRefused(TEXT("A stack a machine does not have"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + FirstStackAt] = static_cast<uint8>(EItem::Ore);
		Bad[At + FirstStackAt + 2] = 2; // a belt holds one
		ExpectRefused(TEXT("A belt with two items"), Bad);
	}
	{
		TArray<uint8> Fine = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Fine, BeltKind, BareTile);
		Fine[At + FirstStackAt] = static_cast<uint8>(EItem::Plate);
		Fine[At + FirstStackAt + 2] = 1;
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("An item on a belt"), Victim.Load(Reader));
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, ChestKind, BareTile);
		Bad[At + StacksAt] = static_cast<uint8>(EItem::Ore);
		Bad[At + StacksAt + 2] = static_cast<uint8>(OreStackSize() + 1); // more than a stack holds
		ExpectRefused(TEXT("An overfull stack"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, ChestKind, BareTile);
		Bad[At + StacksAt + 2] = 5; // some of no item
		ExpectRefused(TEXT("A count of nothing"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, ChestKind, BareTile);
		Bad[At + StacksAt] = static_cast<uint8>(EItem::Ore); // an ore stack that holds none
		ExpectRefused(TEXT("An item with no count"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, ChestKind, BareTile);
		Bad[At + StacksAt] = 9; // an item the content does not have
		Bad[At + StacksAt + 2] = 1;
		ExpectRefused(TEXT("An unknown item in a stack"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + FirstStackAt + 1] = 1; // an item id of 256, which is none
		Bad[At + FirstStackAt + 2] = 1;
		ExpectRefused(TEXT("An item that is not one"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, ChestKind, BareTile);
		Bad[At + ProgressAt] = 1; // a batch in a machine that does no work
		ExpectRefused(TEXT("Progress in a chest"), Bad);
	}
	{
		// What leaves a stack leaves it empty, so a chest may have an empty stack before a full one
		TArray<uint8> Fine = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Fine, ChestKind, BareTile);
		Fine[At + StacksAt + 2 * StackBytes] = static_cast<uint8>(EItem::Ore);
		Fine[At + StacksAt + 2 * StackBytes + 2] = static_cast<uint8>(OreStackSize());
		Fine[At + StacksAt + 3 * StackBytes] = static_cast<uint8>(EItem::Plate);
		Fine[At + StacksAt + 3 * StackBytes + 2] = 3;
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("A chest with stacks after an empty one"), Victim.Load(Reader));
		const int32 ChestX = BareTile % FFactorySimulation::Width;
		const int32 ChestY = BareTile / FFactorySimulation::Width;
		TestEqual(TEXT("One slot"), Victim.GetSlotCount(), 1);
		TestEqual(TEXT("Ore in it"), Victim.GetStored(ChestX, ChestY, static_cast<uint32>(EItem::Ore)), OreStackSize());
		TestEqual(TEXT("Plates in it"), Victim.GetStored(ChestX, ChestY, static_cast<uint32>(EItem::Plate)), 3u);
		TestEqual(TEXT("All of it"), Victim.GetTile(ChestX, ChestY).Stored, OreStackSize() + 3u);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, FurnaceKind, BareTile);
		Bad[At + FirstStackAt] = static_cast<uint8>(EItem::Plate); // a furnace takes ore only
		Bad[At + FirstStackAt + 2] = 1;
		ExpectRefused(TEXT("Plates waiting in a furnace"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, FurnaceKind, BareTile);
		Bad[At + FirstStackAt] = static_cast<uint8>(EItem::Ore);
		Bad[At + FirstStackAt + 2] = FurnaceMachine().InputLimit + 1;
		ExpectRefused(TEXT("A furnace with too much ore"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, FurnaceKind, BareTile);
		Bad[At + ProgressAt] = FurnaceTicks();
		ExpectRefused(TEXT("A batch that has finished but was not collected"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, FurnaceKind, BareTile);
		Bad[At + SecondStackAt] = static_cast<uint8>(EItem::Plate);
		Bad[At + SecondStackAt + 2] = FurnaceMachine().OutputLimit + 1;
		ExpectRefused(TEXT("A furnace with too many plates"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, FurnaceKind, BareTile);
		Bad[At + SecondStackAt] = static_cast<uint8>(EItem::Ore); // it makes plates
		Bad[At + SecondStackAt + 2] = 1;
		ExpectRefused(TEXT("Ore in the output of a furnace"), Bad);
	}
	{
		TArray<uint8> Fine = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Fine, FurnaceKind, BareTile);
		Fine[At + FirstStackAt] = static_cast<uint8>(EItem::Ore);
		Fine[At + FirstStackAt + 2] = FurnaceMachine().InputLimit;
		Fine[At + ProgressAt] = FurnaceTicks() - 1;
		Fine[At + SecondStackAt] = static_cast<uint8>(EItem::Plate);
		Fine[At + SecondStackAt + 2] = FurnaceMachine().OutputLimit;
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("A busy furnace"), Victim.Load(Reader));
	}
	{
		TArray<uint8> Fine = EmptyWriter.Bytes;
		AppendSlot(Fine, MinerKind, OreTile); // a miner with ore
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("A miner on ore"), Victim.Load(Reader));
	}

	// What makes a slot and the free list agree with each other and with the map
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, BeltKind, BareTile);
		AppendSlot(Bad, BeltKind, BareTile);
		ExpectRefused(TEXT("Two structures on one cell"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, BeltKind, FFactorySimulation::TileCount);
		ExpectRefused(TEXT("A cell off the map"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, BeltKind, BareTile);
		SetFreeHead(Bad, 0);
		ExpectRefused(TEXT("A structure on the free list"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, BeltKind, BareTile);
		Bad[At + NextFreeAt] = 0; // a taken slot with a next free slot
		Bad[At + NextFreeAt + 1] = 0;
		Bad[At + NextFreeAt + 2] = 0;
		Bad[At + NextFreeAt + 3] = 0;
		ExpectRefused(TEXT("A structure with a next free slot"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, 0, -1);
		ExpectRefused(TEXT("A free slot that is not on the list"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		const int32 At = AppendSlot(Bad, 0, -1);
		SetFreeHead(Bad, 0);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Bad[At + NextFreeAt + Index] = 0; // a free list that leads back to itself
		}
		ExpectRefused(TEXT("A free list that loops"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		AppendSlot(Bad, 0, -1);
		SetFreeHead(Bad, 5);
		ExpectRefused(TEXT("A free list that starts off the slots"), Bad);
	}
	{
		TArray<uint8> Fine = EmptyWriter.Bytes;
		AppendSlot(Fine, 0, -1);
		const int32 SecondFree = AppendSlot(Fine, 0, -1);
		Fine[SecondFree - SlotSize + NextFreeAt] = 1; // slot 0 is followed by slot 1
		Fine[SecondFree - SlotSize + NextFreeAt + 1] = 0;
		Fine[SecondFree - SlotSize + NextFreeAt + 2] = 0;
		Fine[SecondFree - SlotSize + NextFreeAt + 3] = 0;
		SetFreeHead(Fine, 0);
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("Two free slots on the list"), Victim.Load(Reader));
		TestEqual(TEXT("With their slots"), Victim.GetSlotCount(), 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryFlowTest, "DFSim.Factory.Flow", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryFlowTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const int32 Belt = static_cast<int32>(EBuilding::Belt);
	const int32 Chest = static_cast<int32>(EBuilding::Chest);
	const int32 East = static_cast<int32>(EDirection::East);
	const int32 North = static_cast<int32>(EDirection::North);

	{
		// Miner, three belts, chest: the first ore is made in tick 15 (a batch takes 16 ticks) and handed to the first belt in tick 16, hops every fourth tick
		// from there and arrives in tick 28
		FFactorySimulation Sim(1);
		int32 X = 0, Y = 0;
		if (!TestTrue(TEXT("Built the line"), BuildLine(Sim, 3, EBuilding::Chest, X, Y)))
		{
			return false;
		}
		StepTicks(Sim, 16);
		TestEqual(TEXT("Mined the first"), Sim.GetMined(), 1u);
		TestEqual(TEXT("Not there yet"), Sim.GetDelivered(), 0u);
		StepTicks(Sim, 13);
		TestEqual(TEXT("Delivered in tick 28"), Sim.GetDelivered(), 1u);
		TestEqual(TEXT("Into the chest"), Sim.GetStored(X + 4, Y, static_cast<uint32>(EItem::Ore)), 1u);

		// Ore is made at 15, 31, ..., 175 and takes 13 ticks more to arrive: ten have arrived, and the last is still in the miner
		StepTicks(Sim, 176 - 29);
		TestEqual(TEXT("Mined"), Sim.GetMined(), 11u);
		TestEqual(TEXT("Delivered"), Sim.GetDelivered(), 10u);
		TestEqual(TEXT("On the belts"), Sim.CountItemsOnBelts(), 0);
		TestEqual(TEXT("In the miner"), Sim.GetTile(X, Y).Output, 1u);
		TestEqual(TEXT("Nothing is lost"), Sim.GetMined(), Sim.GetDelivered() + static_cast<uint32>(Sim.CountItemsOnBelts()) + Sim.GetTile(X, Y).Output);
	}

	{
		// A belt that leads nowhere backs up to the miner, which then waits
		FFactorySimulation Sim(1);
		int32 X = 0, Y = 0;
		if (!TestTrue(TEXT("Built the line"), BuildLine(Sim, 3, EBuilding::None, X, Y)))
		{
			return false;
		}
		StepTicks(Sim, 400);
		TestEqual(TEXT("Every belt is full"), Sim.CountItemsOnBelts(), 3);
		TestEqual(TEXT("And the miner stopped with one more in it"), Sim.GetMined(), 4u);
		TestEqual(TEXT("Which it holds"), Sim.GetTile(X, Y).Output, 1u);
		TestEqual(TEXT("Nothing arrived"), Sim.GetDelivered(), 0u);
		TestEqual(TEXT("The item at the head is still there"), int32(Sim.GetTile(X + 3, Y).Item), int32(EItem::Ore));
	}

	{
		// A full line does not shift as one: the head leaves in the first move and the gap moves back one belt a move
		FFactorySimulation Sim(1);
		const int32 Row = 10;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			TestEqual(TEXT("Belt"), Sim.Apply(Place(5 + Index, Row, Belt, East)), EFactoryResult::Done);
			TestTrue(TEXT("Loaded"), Sim.Inject(5 + Index, Row, static_cast<uint32>(EItem::Ore)));
		}
		TestEqual(TEXT("Chest"), Sim.Apply(Place(8, Row, Chest, East)), EFactoryResult::Done);
		StepTicks(Sim, 1);
		TestEqual(TEXT("The head left"), Sim.GetDelivered(), 1u);
		TestEqual(TEXT("The others stayed"), Sim.CountItemsOnBelts(), 2);
		TestEqual(TEXT("Second belt still full"), int32(Sim.GetTile(6, Row).Item), 1);
		TestEqual(TEXT("Head belt empty"), int32(Sim.GetTile(7, Row).Item), 0);
		StepTicks(Sim, 4);
		TestEqual(TEXT("The second moved up"), int32(Sim.GetTile(7, Row).Item), 1);
		TestEqual(TEXT("The gap moved back"), int32(Sim.GetTile(6, Row).Item), 0);
		TestEqual(TEXT("The last waited"), int32(Sim.GetTile(5, Row).Item), 1);
	}

	{
		// Two belts face the same free belt: the one with the lower slot goes first, the other follows later
		FFactorySimulation Sim(1);
		const int32 Row = 10;
		const int32 Column = 10;
		TestEqual(TEXT("Target"), Sim.Apply(Place(Column, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Chest"), Sim.Apply(Place(Column + 1, Row, Chest, East)), EFactoryResult::Done);
		TestEqual(TEXT("From the west"), Sim.Apply(Place(Column - 1, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("From the south"), Sim.Apply(Place(Column, Row + 1, Belt, North)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded west"), Sim.Inject(Column - 1, Row, static_cast<uint32>(EItem::Ore)));
		TestTrue(TEXT("Loaded south"), Sim.Inject(Column, Row + 1, static_cast<uint32>(EItem::Ore)));
		StepTicks(Sim, 1);
		TestEqual(TEXT("The west one went"), int32(Sim.GetTile(Column - 1, Row).Item), 0);
		TestEqual(TEXT("The south one waits"), int32(Sim.GetTile(Column, Row + 1).Item), 1);
		TestEqual(TEXT("On the target"), int32(Sim.GetTile(Column, Row).Item), 1);
		StepTicks(Sim, 4);
		TestEqual(TEXT("The target emptied into the chest"), Sim.GetDelivered(), 1u);
		TestEqual(TEXT("It was not free in time for the south one"), int32(Sim.GetTile(Column, Row + 1).Item), 1);
		StepTicks(Sim, 4);
		TestEqual(TEXT("Now it went"), int32(Sim.GetTile(Column, Row).Item), 1);
		StepTicks(Sim, 4);
		TestEqual(TEXT("Both arrived"), Sim.GetDelivered(), 2u);
	}

	{
		// Which belt goes first is the order they were built in, not where they stand: the same belts, built the other way round
		FFactorySimulation Sim(1);
		const int32 Row = 10;
		const int32 Column = 10;
		TestEqual(TEXT("Target"), Sim.Apply(Place(Column, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Chest"), Sim.Apply(Place(Column + 1, Row, Chest, East)), EFactoryResult::Done);
		TestEqual(TEXT("From the south"), Sim.Apply(Place(Column, Row + 1, Belt, North)), EFactoryResult::Done);
		TestEqual(TEXT("From the west"), Sim.Apply(Place(Column - 1, Row, Belt, East)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded west"), Sim.Inject(Column - 1, Row, static_cast<uint32>(EItem::Ore)));
		TestTrue(TEXT("Loaded south"), Sim.Inject(Column, Row + 1, static_cast<uint32>(EItem::Ore)));
		StepTicks(Sim, 1);
		TestEqual(TEXT("The south one went, being the first built"), int32(Sim.GetTile(Column, Row + 1).Item), 0);
		TestEqual(TEXT("The west one waits"), int32(Sim.GetTile(Column - 1, Row).Item), 1);
	}

	{
		// Taking a belt down takes its item, and a new belt there starts empty
		FFactorySimulation Sim(1);
		TestEqual(TEXT("Belt"), Sim.Apply(Place(3, 3, Belt, East)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded"), Sim.Inject(3, 3, static_cast<uint32>(EItem::Ore)));
		TestFalse(TEXT("Not twice"), Sim.Inject(3, 3, static_cast<uint32>(EItem::Ore)));
		TestFalse(TEXT("Not on nothing"), Sim.Inject(4, 4, static_cast<uint32>(EItem::Ore)));
		TestEqual(TEXT("Remove"), Sim.Apply(Remove(3, 3)), EFactoryResult::Done);
		TestEqual(TEXT("Belt again"), Sim.Apply(Place(3, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Empty"), int32(Sim.GetTile(3, 3).Item), 0);
	}

	{
		// A chest that is full takes no more, so the belt in front of it backs up
		FFactorySimulation Sim(1);
		TestEqual(TEXT("Belt"), Sim.Apply(Place(3, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Chest"), Sim.Apply(Place(4, 3, Chest, East)), EFactoryResult::Done);
		FByteWriter Writer;
		Sim.Save(Writer);
		// The chest's stacks are in its slot; fill every one of them to the limit
		const int32 ChestAt = SlotsAt + Sim.FindAt(4, 3).Index * SlotSize + StacksAt;
		TArray<uint8> Bytes = Writer.Bytes;
		const uint32 Max = OreStackSize();
		for (int32 Stack = 0; Stack < StackCount; ++Stack)
		{
			Bytes[ChestAt + Stack * StackBytes] = static_cast<uint8>(EItem::Ore);
			Bytes[ChestAt + Stack * StackBytes + 2] = static_cast<uint8>(Max);
			Bytes[ChestAt + Stack * StackBytes + 3] = static_cast<uint8>(Max >> 8);
		}
		FByteReader Reader(Bytes);
		TestTrue(TEXT("A full chest loads"), Sim.Load(Reader));
		TestTrue(TEXT("Loaded"), Sim.Inject(3, 3, static_cast<uint32>(EItem::Ore)));
		StepTicks(Sim, 20);
		TestEqual(TEXT("Nothing went in"), Sim.GetDelivered(), 0u);
		TestEqual(TEXT("The item waits"), int32(Sim.GetTile(3, 3).Item), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryFurnaceTest, "DFSim.Factory.Furnace", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryFurnaceTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const int32 Belt = static_cast<int32>(EBuilding::Belt);
	const int32 Furnace = static_cast<int32>(EBuilding::Furnace);
	const int32 Chest = static_cast<int32>(EBuilding::Chest);
	const int32 East = static_cast<int32>(EDirection::East);
	const int32 Row = 10;

	{
		// Belt, furnace, belt, chest. The ore enters the furnace in tick 0, which starts the batch; the plate is there
		// after tick 31, leaves in tick 32, the next move, and reaches the chest in tick 36.
		FFactorySimulation Sim(1);
		TestEqual(TEXT("Belt in"), Sim.Apply(Place(5, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Furnace"), Sim.Apply(Place(6, Row, Furnace, East)), EFactoryResult::Done);
		TestEqual(TEXT("Belt out"), Sim.Apply(Place(7, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Chest"), Sim.Apply(Place(8, Row, Chest, East)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded"), Sim.Inject(5, Row, static_cast<uint32>(EItem::Ore)));

		StepTicks(Sim, 1);
		TestEqual(TEXT("The furnace took the ore and started"), int32(Sim.GetTile(6, Row).Progress), 1);
		TestEqual(TEXT("Nothing waiting"), int32(Sim.GetTile(6, Row).Input), 0);
		TestEqual(TEXT("The belt is empty"), int32(Sim.GetTile(5, Row).Item), 0);
		StepTicks(Sim, 30);
		TestEqual(TEXT("Not yet produced"), Sim.GetProduced(), 0u);
		StepTicks(Sim, 1);
		TestEqual(TEXT("Produced in tick 31"), Sim.GetProduced(), 1u);
		TestEqual(TEXT("A plate waits"), int32(Sim.GetTile(6, Row).Output), 1);
		StepTicks(Sim, 1);
		TestEqual(TEXT("It left in tick 32"), int32(Sim.GetTile(6, Row).Output), 0);
		TestEqual(TEXT("Onto the belt as a plate"), int32(Sim.GetTile(7, Row).Item), int32(EItem::Plate));
		StepTicks(Sim, 4);
		TestEqual(TEXT("Into the chest, as a plate"), Sim.GetStored(8, Row, static_cast<uint32>(EItem::Plate)), 1u);
		TestEqual(TEXT("No ore there"), Sim.GetStored(8, Row, static_cast<uint32>(EItem::Ore)), 0u);
		TestEqual(TEXT("Delivered"), Sim.GetDelivered(), 1u);
	}

	{
		// A furnace does not take plates: they wait on the belt in front of it
		FFactorySimulation Sim(1);
		TestEqual(TEXT("Belt"), Sim.Apply(Place(5, Row, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Furnace"), Sim.Apply(Place(6, Row, Furnace, East)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded with a plate"), Sim.Inject(5, Row, static_cast<uint32>(EItem::Plate)));
		StepTicks(Sim, 40);
		TestEqual(TEXT("Still on the belt"), int32(Sim.GetTile(5, Row).Item), int32(EItem::Plate));
		TestEqual(TEXT("Nothing taken"), int32(Sim.GetTile(6, Row).Input) + int32(Sim.GetTile(6, Row).Progress), 0);
	}

	{
		// A furnace with nowhere to put its plates fills up and stops: four waiting, four ore waiting, the rest backed up
		FFactorySimulation Sim(1);
		int32 X = 0, Y = 0;
		if (!TestTrue(TEXT("Built the line"), BuildLine(Sim, 2, EBuilding::Furnace, X, Y)))
		{
			return false;
		}
		StepTicks(Sim, 2000);
		const FTile& Oven = Sim.GetTile(X + 3, Y);
		TestEqual(TEXT("Plates waiting"), int32(Oven.Output), int32(FurnaceMachine().OutputLimit));
		TestEqual(TEXT("Ore waiting"), int32(Oven.Input), int32(FurnaceMachine().InputLimit));
		TestEqual(TEXT("Idle"), int32(Oven.Progress), 0);
		TestEqual(TEXT("Produced as many as it could hold"), Sim.GetProduced(), static_cast<uint32>(FurnaceMachine().OutputLimit));
		TestEqual(TEXT("The belts are full"), Sim.CountItemsOnBelts(), 2);
		TestEqual(TEXT("Every ore is somewhere"), Sim.GetMined(), Sim.GetProduced() + uint32(Oven.Input) + uint32(Sim.CountItemsOnBelts()) + Sim.GetTile(X, Y).Output);
	}

	{
		// A miner can feed a furnace directly, and taking the furnace down takes what is in it
		FFactorySimulation Sim(1);
		int32 X = 0, Y = 0;
		if (!TestTrue(TEXT("Built"), BuildLine(Sim, 0, EBuilding::Furnace, X, Y)))
		{
			return false;
		}
		StepTicks(Sim, 16);
		TestEqual(TEXT("The miner made an ore"), Sim.GetMined(), 1u);
		TestEqual(TEXT("Not in the furnace yet"), int32(Sim.GetTile(X + 1, Y).Progress), 0);
		StepTicks(Sim, 1);
		TestEqual(TEXT("The miner fed the furnace, which started"), int32(Sim.GetTile(X + 1, Y).Progress), 1);
		TestEqual(TEXT("Remove"), Sim.Apply(Remove(X + 1, Y)), EFactoryResult::Done);
		TestEqual(TEXT("Place again"), Sim.Apply(Place(X + 1, Y, Furnace, East)), EFactoryResult::Done);
		const FTile& Fresh = Sim.GetTile(X + 1, Y);
		TestEqual(TEXT("Empty"), int32(Fresh.Input) + int32(Fresh.Progress) + int32(Fresh.Output), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryAssemblerTest, "DFSim.Factory.Assembler", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryAssemblerTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const int32 Belt = static_cast<int32>(EBuilding::Belt);
	const int32 Assembler = static_cast<int32>(EBuilding::Assembler);
	const int32 Chest = static_cast<int32>(EBuilding::Chest);
	const int32 East = static_cast<int32>(EDirection::East);
	const int32 South = static_cast<int32>(EDirection::South);
	const int32 Row = 10;
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	const uint32 Plate = static_cast<uint32>(EItem::Plate);
	const uint32 Gear = static_cast<uint32>(EItem::Gear);

	// An ore belt and a plate belt feed the assembler from two sides, and a belt takes the gears to a chest
	const auto Build = [&](FFactorySimulation& Sim) {
		return Sim.Apply(Place(5, Row, Belt, East)) == EFactoryResult::Done && Sim.Apply(Place(6, Row, Assembler, East)) == EFactoryResult::Done
			&& Sim.Apply(Place(6, Row - 1, Belt, South)) == EFactoryResult::Done && Sim.Apply(Place(7, Row, Belt, East)) == EFactoryResult::Done
			&& Sim.Apply(Place(8, Row, Chest, East)) == EFactoryResult::Done;
	};

	{
		FFactorySimulation Sim(1);
		TestTrue(TEXT("Built"), Build(Sim));
		TestTrue(TEXT("An ore"), Sim.Inject(5, Row, Ore));
		TestTrue(TEXT("A plate"), Sim.Inject(6, Row - 1, Plate));
		StepTicks(Sim, 1);
		TestEqual(TEXT("Both are in, one in each stack"), int32(Sim.GetTile(6, Row).Input), 2);
		TestEqual(TEXT("The ore"), Sim.GetStored(6, Row, Ore), 1u);
		TestEqual(TEXT("The plate"), Sim.GetStored(6, Row, Plate), 1u);
		TestEqual(TEXT("A batch needs two plates, so none has started"), int32(Sim.GetTile(6, Row).Progress), 0);

		// The second plate starts it, whichever tick the belt hands it over
		TestTrue(TEXT("Another plate"), Sim.Inject(6, Row - 1, Plate));
		int32 Waited = 0;
		while (Sim.GetTile(6, Row).Progress == 0 && Waited < 8)
		{
			StepTicks(Sim, 1);
			++Waited;
		}
		TestEqual(TEXT("The batch started"), int32(Sim.GetTile(6, Row).Progress), 1);
		TestEqual(TEXT("It took the ore and both plates"), int32(Sim.GetTile(6, Row).Input), 0);
		StepTicks(Sim, 46);
		TestEqual(TEXT("Not made after 47 ticks of it"), Sim.GetProduced(), 0u);
		StepTicks(Sim, 1);
		TestEqual(TEXT("A gear after 48"), Sim.GetProduced(), 1u);
		TestEqual(TEXT("Waiting in the assembler"), Sim.GetStored(6, Row, Gear), 1u);
		StepTicks(Sim, 12);
		TestEqual(TEXT("It reached the chest as a gear"), Sim.GetStored(8, Row, Gear), 1u);
		TestEqual(TEXT("And nothing else did"), Sim.GetStored(8, Row, Ore) + Sim.GetStored(8, Row, Plate), 0u);
		TestEqual(TEXT("Delivered"), Sim.GetDelivered(), 1u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	{
		// Plates alone make nothing, and a gear is not taken in: it waits on the belt
		FFactorySimulation Sim(1);
		TestTrue(TEXT("Built"), Build(Sim));
		TestTrue(TEXT("A plate"), Sim.Inject(6, Row - 1, Plate));
		StepTicks(Sim, 8);
		TestTrue(TEXT("Another plate"), Sim.Inject(6, Row - 1, Plate));
		StepTicks(Sim, 100);
		TestEqual(TEXT("Both plates are in"), Sim.GetStored(6, Row, Plate), 2u);
		TestEqual(TEXT("Nothing started without the ore"), int32(Sim.GetTile(6, Row).Progress), 0);
		TestTrue(TEXT("A gear on the ore belt"), Sim.Inject(5, Row, Gear));
		StepTicks(Sim, 20);
		TestEqual(TEXT("Still on the belt"), int32(Sim.GetTile(5, Row).Item), int32(Gear));
		TestEqual(TEXT("Not taken in"), Sim.GetStored(6, Row, Gear), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	{
		// Fed steadily, the assembler keeps working, and saved and restored partway the rest of the game is the same
		FFactorySimulation Sim(1);
		TestTrue(TEXT("Built"), Build(Sim));
		for (int32 Round = 0; Round < 12; ++Round)
		{
			(void)Sim.Inject(5, Row, Ore);
			(void)Sim.Inject(6, Row - 1, Plate);
			StepTicks(Sim, 20);
		}
		TestTrue(TEXT("Some gears made"), Sim.GetProduced() >= 1u);
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);
		FFactorySimulation Copy(99);
		TestTrue(TEXT("Restored"), Snapshot.Restore(Copy, FFactorySimulation::Version));
		TestEqual(TEXT("The same state"), Copy.Hash(), Sim.Hash());
		StepTicks(Sim, 200);
		StepTicks(Copy, 200);
		TestEqual(TEXT("The same state 200 ticks on"), Copy.Hash(), Sim.Hash());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryEntitiesTest, "DFSim.Factory.Entities", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryEntitiesTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const int32 Belt = static_cast<int32>(EBuilding::Belt);
	const int32 Chest = static_cast<int32>(EBuilding::Chest);
	const int32 East = static_cast<int32>(EDirection::East);

	{
		// Slots are given out in order, and an id finds its structure
		FFactorySimulation Sim(1);
		TestFalse(TEXT("Nothing stands in a new world"), Sim.FindAt(3, 3).IsValid());
		TestEqual(TEXT("A"), Sim.Apply(Place(3, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("B"), Sim.Apply(Place(4, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("C"), Sim.Apply(Place(5, 3, Belt, East)), EFactoryResult::Done);
		const FEntityId A = Sim.FindAt(3, 3);
		const FEntityId B = Sim.FindAt(4, 3);
		const FEntityId C = Sim.FindAt(5, 3);
		TestEqual(TEXT("First slot"), A.Index, 0);
		TestEqual(TEXT("Second slot"), B.Index, 1);
		TestEqual(TEXT("Third slot"), C.Index, 2);
		TestEqual(TEXT("Three slots"), Sim.GetSlotCount(), 3);
		TestFalse(TEXT("Nothing on the next cell"), Sim.FindAt(6, 3).IsValid());
		TestFalse(TEXT("Nothing off the map"), Sim.FindAt(-1, 3).IsValid());
		TestTrue(TEXT("A stands"), Sim.IsAlive(A));
		TestFalse(TEXT("An id that was never given out"), Sim.IsAlive(FEntityId()));

		// Taking one down leaves the others where they are, and slots are not given back
		TestEqual(TEXT("Remove B"), Sim.Apply(Remove(4, 3)), EFactoryResult::Done);
		TestFalse(TEXT("B is gone"), Sim.IsAlive(B));
		TestTrue(TEXT("A stands still"), Sim.IsAlive(A));
		TestTrue(TEXT("C stands still"), Sim.IsAlive(C));
		TestFalse(TEXT("Nothing on its cell"), Sim.FindAt(4, 3).IsValid());
		TestEqual(TEXT("Still three slots"), Sim.GetSlotCount(), 3);

		// The next building takes the freed slot with a new generation, so the old id does not reach it
		TestEqual(TEXT("Place in the slot of B"), Sim.Apply(Place(6, 3, Chest, East)), EFactoryResult::Done);
		const FEntityId Fresh = Sim.FindAt(6, 3);
		TestEqual(TEXT("In B's slot"), Fresh.Index, B.Index);
		TestNotEqual(TEXT("With another generation"), Fresh.Generation, B.Generation);
		TestTrue(TEXT("The new one stands"), Sim.IsAlive(Fresh));
		TestFalse(TEXT("The old id is still dead"), Sim.IsAlive(B));

		// The slot freed last is taken first
		TestEqual(TEXT("Remove A"), Sim.Apply(Remove(3, 3)), EFactoryResult::Done);
		TestEqual(TEXT("Remove C"), Sim.Apply(Remove(5, 3)), EFactoryResult::Done);
		TestEqual(TEXT("Place 1"), Sim.Apply(Place(7, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Place 2"), Sim.Apply(Place(8, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Place 3"), Sim.Apply(Place(9, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("C's slot first"), Sim.FindAt(7, 3).Index, C.Index);
		TestEqual(TEXT("Then A's"), Sim.FindAt(8, 3).Index, A.Index);
		TestEqual(TEXT("Then a new one"), Sim.FindAt(9, 3).Index, 3);
		TestEqual(TEXT("Four slots"), Sim.GetSlotCount(), 4);
		TestEqual(TEXT("The hash follows"), Sim.Hash(), Sim.HashFromScratch());

		// The free list is saved: a copy made from the bytes gives the next building the same slot as the original does
		TestEqual(TEXT("Free 1"), Sim.Apply(Remove(7, 3)), EFactoryResult::Done);
		TestEqual(TEXT("Free 2"), Sim.Apply(Remove(8, 3)), EFactoryResult::Done);
		FByteWriter Writer;
		Sim.Save(Writer);
		FFactorySimulation Copy(99);
		FByteReader Reader(Writer.Bytes);
		TestTrue(TEXT("Loads"), Copy.Load(Reader));
		TestEqual(TEXT("The copy hashes alike"), Copy.Hash(), Sim.Hash());
		TestEqual(TEXT("Place in the original"), Sim.Apply(Place(10, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Place in the copy"), Copy.Apply(Place(10, 3, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("The same slot"), Copy.FindAt(10, 3).Index, Sim.FindAt(10, 3).Index);
		TestEqual(TEXT("The slot of the structure taken down last"), Sim.FindAt(10, 3).Index, A.Index);
		TestEqual(TEXT("The same generation"), Copy.FindAt(10, 3).Generation, Sim.FindAt(10, 3).Generation);
		TestEqual(TEXT("The same state"), Copy.Hash(), Sim.Hash());
		TestEqual(TEXT("And the copy's hash is right"), Copy.Hash(), Copy.HashFromScratch());
	}

	{
		// A structure faces whatever stands ahead of it, whichever of the two was built first: sources before their targets, targets before their sources
		for (int32 Order = 0; Order < 2; ++Order)
		{
			FFactorySimulation Sim(1);
			if (Order == 0)
			{
				TestEqual(TEXT("Belt"), Sim.Apply(Place(5, 10, Belt, East)), EFactoryResult::Done);
				TestEqual(TEXT("Belt"), Sim.Apply(Place(6, 10, Belt, East)), EFactoryResult::Done);
				TestEqual(TEXT("Chest"), Sim.Apply(Place(7, 10, Chest, East)), EFactoryResult::Done);
			}
			else
			{
				TestEqual(TEXT("Chest"), Sim.Apply(Place(7, 10, Chest, East)), EFactoryResult::Done);
				TestEqual(TEXT("Belt"), Sim.Apply(Place(6, 10, Belt, East)), EFactoryResult::Done);
				TestEqual(TEXT("Belt"), Sim.Apply(Place(5, 10, Belt, East)), EFactoryResult::Done);
			}
			TestTrue(TEXT("Loaded"), Sim.Inject(5, 10, static_cast<uint32>(EItem::Ore)));
			StepTicks(Sim, 9);
			TestEqual(TEXT("It arrived"), Sim.GetDelivered(), 1u);
			TestEqual(TEXT("The hash follows"), Sim.Hash(), Sim.HashFromScratch());
		}

		// A target taken down leaves the belt before it with nowhere to go, and a new one there is found again
		FFactorySimulation Sim(1);
		TestEqual(TEXT("Belt"), Sim.Apply(Place(5, 10, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Belt"), Sim.Apply(Place(6, 10, Belt, East)), EFactoryResult::Done);
		TestEqual(TEXT("Chest"), Sim.Apply(Place(7, 10, Chest, East)), EFactoryResult::Done);
		TestTrue(TEXT("Loaded"), Sim.Inject(5, 10, static_cast<uint32>(EItem::Ore)));
		TestEqual(TEXT("Take the middle one down"), Sim.Apply(Remove(6, 10)), EFactoryResult::Done);
		StepTicks(Sim, 12);
		TestEqual(TEXT("The item waits"), int32(Sim.GetTile(5, 10).Item), 1);
		TestEqual(TEXT("Nothing arrived"), Sim.GetDelivered(), 0u);
		TestEqual(TEXT("Put one back"), Sim.Apply(Place(6, 10, Belt, East)), EFactoryResult::Done);
		StepTicks(Sim, 8);
		TestEqual(TEXT("Now it arrives"), Sim.GetDelivered(), 1u);
		TestEqual(TEXT("The hash follows"), Sim.Hash(), Sim.HashFromScratch());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryHashTest, "DFSim.Factory.Hash", DFSIM_FACTORY_TEST_FLAGS)

bool FDFSimFactoryHashTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	// The hash that follows the changes must be the one made from scratch, after every tick of games with every kind of change in them: building and
	// removing, items on belts, ore going into chests and furnaces, smelting, and a world loaded from a save
	{
		FFactorySimulation Idle(3);
		TestEqual(TEXT("A new world"), Idle.Hash(), Idle.HashFromScratch());
	}

	for (const uint64 Seed : { 5ULL, 6ULL, 31337ULL })
	{
		const FReplay Replay = RecordFactoryReplay(Seed, 1500, 100, 4);
		FFactorySimulation Sim(Seed);
		int32 Next = 0;
		int32 Checked = 0;
		for (uint32 Tick = 0; Tick < Replay.TickCount; ++Tick)
		{
			const int32 Begin = Next;
			while (Next < Replay.Commands.Num() && Replay.Commands[Next].Tick == Tick)
			{
				++Next;
			}
			Sim.Step(Replay.Commands.GetData() + Begin, Next - Begin);
			// Asked every tick, and every few ticks to let changes pile up between two questions
			if (Tick % 7 == 0 || Tick % 3 != 0)
			{
				if (Sim.Hash() != Sim.HashFromScratch())
				{
					AddError(FString::Printf(TEXT("Seed %llu, tick %u: the hash that follows the changes is not the one made from scratch"), Seed, Tick));
					return false;
				}
				++Checked;
			}
		}
		TestTrue(TEXT("Checked often"), Checked > 1000);
		TestEqual(TEXT("At the end"), Sim.Hash(), Sim.HashFromScratch());
	}

	{
		// A line with a miner, belts, a furnace and a chest moves items, fills and smelts
		FFactorySimulation Sim(1);
		int32 X = 0, Y = 0;
		if (!TestTrue(TEXT("Built"), BuildLine(Sim, 3, EBuilding::Furnace, X, Y)))
		{
			return false;
		}
		TestTrue(TEXT("A chest after the furnace"), Sim.Apply(Place(X + 5, Y, static_cast<int32>(EBuilding::Belt), static_cast<int32>(EDirection::East))) == EFactoryResult::Done);
		TestTrue(TEXT("A chest"), Sim.Apply(Place(X + 6, Y, static_cast<int32>(EBuilding::Chest), 0)) == EFactoryResult::Done);
		for (int32 Tick = 0; Tick < 600; ++Tick)
		{
			Sim.Step(nullptr, 0);
			if (Sim.Hash() != Sim.HashFromScratch())
			{
				AddError(FString::Printf(TEXT("The line, tick %d: the hash differs from the one made from scratch"), Tick));
				return false;
			}
		}
		TestTrue(TEXT("Plates reached the chest"), Sim.GetDelivered() > 0);

		// Saved and loaded into another world: the loaded one hashes alike, and goes on alike
		FByteWriter Writer;
		Sim.Save(Writer);
		FFactorySimulation Loaded(99);
		(void)Loaded.Hash();
		FByteReader Reader(Writer.Bytes);
		TestTrue(TEXT("Loads"), Loaded.Load(Reader));
		TestEqual(TEXT("Loaded world, its own hash"), Loaded.Hash(), Loaded.HashFromScratch());
		TestEqual(TEXT("Loaded world, the saved one's hash"), Loaded.Hash(), Sim.Hash());
		for (int32 Tick = 0; Tick < 100; ++Tick)
		{
			Sim.Step(nullptr, 0);
			Loaded.Step(nullptr, 0);
		}
		TestEqual(TEXT("They go on alike"), Loaded.Hash(), Sim.Hash());
		TestEqual(TEXT("And the loaded one's hash is still right"), Loaded.Hash(), Loaded.HashFromScratch());

		// An item put on a belt directly is a change too
		FFactorySimulation Belts(2);
		TestTrue(TEXT("Belt"), Belts.Apply(Place(4, 4, static_cast<int32>(EBuilding::Belt), 0)) == EFactoryResult::Done);
		(void)Belts.Hash();
		TestTrue(TEXT("Inject"), Belts.Inject(4, 4, static_cast<uint32>(EItem::Ore)));
		TestEqual(TEXT("After Inject"), Belts.Hash(), Belts.HashFromScratch());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
