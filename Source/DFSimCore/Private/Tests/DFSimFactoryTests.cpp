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
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryWorldTest, "DFSim.Core.Factory.World", DFSIM_FACTORY_TEST_FLAGS)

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryRulesTest, "DFSim.Core.Factory.Rules", DFSIM_FACTORY_TEST_FLAGS)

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactorySaveTest, "DFSim.Core.Factory.Save", DFSIM_FACTORY_TEST_FLAGS)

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
	TestEqual(TEXT("Size"), Snapshot.State.Num(), 4 + 8 + 8 + 4 + 4 + 4 + 4 + FFactorySimulation::TileCount * 5);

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

	// Header: tick 4, state 8, inc 8, three counters 12, tile count 4; the tiles follow, five bytes each
	constexpr int32 TilesAt = 4 + 8 + 8 + 12 + 4;
	{
		TArray<uint8> Bad = Good;
		Bad[4 + 8] = 0; // an even generator increment
		ExpectRefused(TEXT("An even increment"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[4 + 8 + 8 + 12] = 31; // a smaller world
		ExpectRefused(TEXT("Another size"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[TilesAt + 0] = 2; // ore that is neither
		ExpectRefused(TEXT("Odd terrain"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[TilesAt + 1] = static_cast<uint8>(EBuilding::Count);
		ExpectRefused(TEXT("An unknown building"), Bad);
	}
	{
		TArray<uint8> Bad = Good;
		Bad[TilesAt + 2] = static_cast<uint8>(EDirection::Count);
		ExpectRefused(TEXT("An unknown direction"), Bad);
	}

	// A fresh world has no buildings, so any building's tile can be edited into the odd states from there
	FFactorySimulation Empty(Seed);
	FByteWriter EmptyWriter;
	Empty.Save(EmptyWriter);
	int32 BareTile = -1;
	int32 OreTile = -1;
	for (int32 Index = 0; Index < FFactorySimulation::TileCount; ++Index)
	{
		const bool bOre = EmptyWriter.Bytes[TilesAt + Index * 5] != 0;
		if (!bOre && BareTile < 0)
		{
			BareTile = Index;
		}
		if (bOre && OreTile < 0)
		{
			OreTile = Index;
		}
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		Bad[TilesAt + BareTile * 5 + 2] = 1; // a direction with nothing to face
		ExpectRefused(TEXT("A direction on an empty tile"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		Bad[TilesAt + BareTile * 5 + 3] = 1; // an owner of nothing
		ExpectRefused(TEXT("An owner of an empty tile"), Bad);
	}
	{
		TArray<uint8> Bad = EmptyWriter.Bytes;
		Bad[TilesAt + BareTile * 5 + 1] = static_cast<uint8>(EBuilding::Miner); // a miner with no ore
		ExpectRefused(TEXT("A miner on bare ground"), Bad);
	}
	{
		TArray<uint8> Fine = EmptyWriter.Bytes;
		Fine[TilesAt + OreTile * 5 + 1] = static_cast<uint8>(EBuilding::Miner); // a miner with ore
		FFactorySimulation Victim(Seed + 1);
		FByteReader Reader(Fine);
		TestTrue(TEXT("A miner on ore"), Victim.Load(Reader));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
