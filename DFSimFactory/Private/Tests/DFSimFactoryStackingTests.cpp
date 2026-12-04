// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Replay/ByteStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_STACKING_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimStackingContentTest, "DFSim.Factory.Stacking.Content", DFSIM_STACKING_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimStackingPlaceTest, "DFSim.Factory.Stacking.Place", DFSIM_STACKING_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimStackingRemoveTest, "DFSim.Factory.Stacking.Remove", DFSIM_STACKING_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimStackingLinkTest, "DFSim.Factory.Stacking.Link", DFSIM_STACKING_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimStackingSaveTest, "DFSim.Factory.Stacking.Save", DFSIM_STACKING_TEST_FLAGS)

namespace
{
	using namespace DFSim;

	// The kinds the content of these tests adds to the base game's: a floor 3 by 3 and one level tall, and a platform 2 by 2 and two levels tall, both with a surface
	constexpr int32 FloorKind = 7;
	constexpr int32 PlatformKind = 8;

	FContent MakeStackContent(bool bSurface = true)
	{
		FContent Content = FContent::MakeBase();
		FStructureDef Floor;
		Floor.Id = 7;
		Floor.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Floor.Width = 3;
		Floor.Depth = 3;
		Floor.bSurface = bSurface;
		Content.AddKind(Floor);
		FStructureDef Platform;
		Platform.Id = 8;
		Platform.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Platform.Width = 2;
		Platform.Depth = 2;
		Platform.Height = 2;
		Platform.bSurface = true;
		Content.AddKind(Platform);
		return Content;
	}

	constexpr int32 StackChest = static_cast<int32>(EBuilding::Chest);
	constexpr int32 StackBelt = static_cast<int32>(EBuilding::Belt);
	constexpr int32 StackMiner = static_cast<int32>(EBuilding::Miner);

	FCommand StackPlace(int32 X, int32 Y, int32 Kind, EDirection Direction, int32 Level)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = static_cast<int32>(Direction) + 256 * Level;
		return Command;
	}

	FCommand StackRemove(int32 X, int32 Y, int32 Level)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Remove);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Level;
		return Command;
	}

	void StackStep(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	constexpr EDirection StackEast = EDirection::East;
} // namespace

bool FDFSimStackingContentTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Content with surfaces is valid"), MakeStackContent().Validate() == EContentError::None);
	TestNotEqual(TEXT("A surface is part of the hash of the content"), MakeStackContent(true).Hash(), MakeStackContent(false).Hash());
	TestTrue(TEXT("The base game has one kind with a surface, the floor"), [] {
		const FContent Base = FContent::MakeBase();
		for (int32 Index = 1; Index <= Base.Num(); ++Index)
		{
			if (Base.GetDef(static_cast<uint32>(Index)).bSurface != (Index == static_cast<int32>(EBuilding::Floor)))
			{
				return false;
			}
		}
		return true;
	}());
	return true;
}

bool FDFSimStackingPlaceTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeStackContent();
	FFactorySimulation Sim(1, Content);
	TestTrue(TEXT("A floor on the ground"), Sim.Apply(StackPlace(4, 4, FloorKind, StackEast, 0)) == EFactoryResult::Done);

	// A structure stands on the floor wherever its whole footprint is over the floor
	TestTrue(TEXT("A chest on the floor"), Sim.Apply(StackPlace(4, 4, StackChest, StackEast, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("At the far corner of it"), Sim.Apply(StackPlace(6, 6, StackChest, StackEast, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("The floor is where it was"), static_cast<int32>(Sim.GetTile(4, 4, 0).Building), FloorKind);
	TestEqual(TEXT("And the chest is on the level above"), static_cast<int32>(Sim.GetTile(4, 4, 1).Building), StackChest);
	const FEntityId Floor = Sim.FindAt(4, 4, 0);
	const FEntityId Chest = Sim.FindAt(4, 4, 1);
	TestTrue(TEXT("They are two structures"), Floor.IsValid() && Chest.IsValid() && Floor.Index != Chest.Index);
	TestEqual(TEXT("The chest stands on the floor"), Sim.GetParent(Chest.Index), Floor.Index);
	TestEqual(TEXT("The floor has two on it"), Sim.GetChildCount(Floor.Index), 2);
	TestEqual(TEXT("The floor stands on the ground"), Sim.GetParent(Floor.Index), static_cast<EntitySlot>(-1));
	TestEqual(TEXT("The box of the chest is a level up"), static_cast<int32>(Sim.GetBox(Chest.Index).Corner.Level), 1);

	// What is refused
	TestTrue(TEXT("Past the edge of the floor"), Sim.Apply(StackPlace(7, 4, StackChest, StackEast, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Over nothing"), Sim.Apply(StackPlace(3, 4, StackChest, StackEast, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("On a floor but one level too high"), Sim.Apply(StackPlace(5, 5, StackChest, StackEast, 2)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("On a structure that has no surface"), Sim.Apply(StackPlace(4, 4, StackChest, StackEast, 2)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("On the same cell as another"), Sim.Apply(StackPlace(4, 4, StackChest, StackEast, 1)) == EFactoryResult::Occupied);
	TestTrue(TEXT("On the ground where the floor is"), Sim.Apply(StackPlace(5, 5, StackChest, StackEast, 0)) == EFactoryResult::Occupied);
	TestTrue(TEXT("A miner, which needs the ore of the ground, above it"), Sim.Apply(StackPlace(5, 4, StackMiner, StackEast, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Over half of the floor and half of nothing"), Sim.Apply(StackPlace(6, 4, PlatformKind, StackEast, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Above the build height"), Sim.Apply(StackPlace(5, 5, StackChest, StackEast, MaxLevels)) == EFactoryResult::OutOfBounds);
	TestTrue(TEXT("A direction that is none is still refused as it was"), Sim.Apply(StackPlace(5, 5, StackChest, static_cast<EDirection>(4), 1)) == EFactoryResult::BadDirection);
	FCommand Negative = StackPlace(5, 5, StackChest, StackEast, 1);
	Negative.Args[3] = -1;
	TestTrue(TEXT("And so is a negative one"), Sim.Apply(Negative) == EFactoryResult::BadDirection);
	TestEqual(TEXT("Nothing was built by any of them"), Sim.CountBuildings(), 3);

	// The ghost's question is the same as the command's
	TestTrue(TEXT("CheckPlace says Done for a free place on the floor"), Sim.CheckPlace(5, 5, StackChest, 0, 1) == EFactoryResult::Done);
	TestTrue(TEXT("And what the command says for another"), Sim.CheckPlace(7, 4, StackChest, 0, 1) == EFactoryResult::Unsupported);

	// A platform two levels tall: what stands on it stands at its top, and surfaces stack
	TestTrue(TEXT("A platform on the floor"), Sim.Apply(StackPlace(4, 5, PlatformKind, StackEast, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("A chest at the level of its middle is inside it"), Sim.Apply(StackPlace(4, 5, StackChest, StackEast, 2)) == EFactoryResult::Occupied);
	TestTrue(TEXT("A chest on its top"), Sim.Apply(StackPlace(4, 5, StackChest, StackEast, 3)) == EFactoryResult::Done);
	TestEqual(TEXT("The structure under it is the platform, not the floor"), Sim.GetParent(Sim.FindAt(4, 5, 3).Index), Sim.FindAt(4, 5, 1).Index);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimStackingRemoveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeStackContent();
	FFactorySimulation Sim(1, Content);
	TestTrue(TEXT("A floor"), Sim.Apply(StackPlace(4, 4, FloorKind, StackEast, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("A chest on it"), Sim.Apply(StackPlace(5, 5, StackChest, StackEast, 1)) == EFactoryResult::Done);

	// What others stand on stays until they are down
	TestTrue(TEXT("The floor is not taken down from below"), Sim.Apply(StackRemove(4, 4, 0)) == EFactoryResult::HasChildren);
	TestTrue(TEXT("Nor from under the chest"), Sim.Apply(StackRemove(5, 5, 0)) == EFactoryResult::HasChildren);
	TestEqual(TEXT("Both stand"), Sim.CountBuildings(), 2);
	TestTrue(TEXT("Nothing on a level nothing stands on"), Sim.Apply(StackRemove(5, 5, 2)) == EFactoryResult::Empty);
	const EntitySlot FloorSlot = Sim.FindAt(4, 4, 0).Index;

	TestTrue(TEXT("The chest comes down first"), Sim.Apply(StackRemove(5, 5, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("And the floor has nothing on it"), Sim.GetChildCount(FloorSlot), 0);
	TestTrue(TEXT("Then the floor"), Sim.Apply(StackRemove(5, 5, 0)) == EFactoryResult::Done);
	TestEqual(TEXT("Nothing is left"), Sim.CountBuildings(), 0);

	// Built again, the slots are reused and what was derived starts clean
	TestTrue(TEXT("A floor again"), Sim.Apply(StackPlace(4, 4, FloorKind, StackEast, 0)) == EFactoryResult::Done);
	TestEqual(TEXT("With no children"), Sim.GetChildCount(Sim.FindAt(4, 4, 0).Index), 0);
	TestTrue(TEXT("A chest on it"), Sim.Apply(StackPlace(4, 4, StackChest, StackEast, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("Taken down from the top first as always"), Sim.Apply(StackRemove(4, 4, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimStackingLinkTest::RunTest(const FString& Parameters)
{
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	const FContent Content = MakeStackContent();
	FFactorySimulation Sim(1, Content);
	const FCommand Builds[] = { StackPlace(4, 4, FloorKind, StackEast, 0), StackPlace(4, 5, StackBelt, StackEast, 1), StackPlace(5, 5, StackChest, StackEast, 1),
		StackPlace(3, 5, StackBelt, StackEast, 0) };
	Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
	TestEqual(TEXT("All four stand"), Sim.CountBuildings(), 4);

	// A belt on the floor hands on to the chest on the floor, on its own level
	TestTrue(TEXT("Ore on the belt on the floor"), Sim.Inject(4, 5, Ore, 1));
	StackStep(Sim, 30);
	TestEqual(TEXT("It reached the chest on the floor"), Sim.GetStored(5, 5, Ore, 1), 1u);
	TestEqual(TEXT("And the belt is empty"), Sim.GetStored(4, 5, Ore, 1), 0u);

	// A belt on the ground facing the floor hands on to the floor, which is on its level, and not to the chest above
	TestTrue(TEXT("Ore on the belt on the ground"), Sim.Inject(3, 5, Ore, 0));
	StackStep(Sim, 30);
	TestEqual(TEXT("It reached the floor"), Sim.GetStored(4, 5, Ore, 0), 1u);
	TestEqual(TEXT("And the chest above has only what it had"), Sim.GetStored(5, 5, Ore, 1), 1u);

	// Take the chest down: the belt above has nothing to face, and keeps its ore
	TestTrue(TEXT("The chest comes down"), Sim.Apply(StackRemove(5, 5, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("Ore on the belt on the floor again"), Sim.Inject(4, 5, Ore, 1));
	StackStep(Sim, 30);
	TestEqual(TEXT("It stays on the belt"), Sim.GetStored(4, 5, Ore, 1), 1u);

	// Built again, the belt faces it again
	TestTrue(TEXT("A chest again"), Sim.Apply(StackPlace(5, 5, StackChest, StackEast, 1)) == EFactoryResult::Done);
	StackStep(Sim, 30);
	TestEqual(TEXT("And it delivers"), Sim.GetStored(5, 5, Ore, 1), 1u);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimStackingSaveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeStackContent();
	FFactorySimulation Sim(1, Content);
	const FCommand Builds[] = { StackPlace(4, 4, FloorKind, StackEast, 0), StackPlace(4, 4, StackChest, StackEast, 1), StackPlace(5, 5, StackBelt, StackEast, 1),
		StackPlace(8, 8, PlatformKind, StackEast, 0), StackPlace(8, 8, StackChest, StackEast, 2) };
	Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
	TestEqual(TEXT("Five structures stand"), Sim.CountBuildings(), 5);
	StackStep(Sim, 5);

	FByteWriter Saved;
	Sim.Save(Saved);
	FFactorySimulation Same(2, Content);
	FByteReader Reader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	if (!TestTrue(TEXT("A world with stacks loads"), Same.Load(Reader)))
	{
		return false;
	}
	TestEqual(TEXT("With the same hash"), Same.Hash(), Sim.Hash());
	TestEqual(TEXT("The chest is on the floor again"), Same.GetParent(Same.FindAt(4, 4, 1).Index), Same.FindAt(4, 4, 0).Index);
	TestEqual(TEXT("The floor has the chest on it, and not the belt, which is held by the floor or its links"), Same.GetChildCount(Same.FindAt(4, 4, 0).Index), 1);
	TestEqual(TEXT("The chest on the platform stands on its top"), Same.GetParent(Same.FindAt(8, 8, 2).Index), Same.FindAt(8, 8, 0).Index);
	StackStep(Sim, 5);
	StackStep(Same, 5);
	TestEqual(TEXT("They play on the same"), Same.Hash(), Sim.Hash());

	// A level is part of the state: moved, the chest of slot 1 floats above nothing, or lands inside the floor, and the world is refused. The slot is at its place in
	// the bytes: the counters and the terrain, then the bytes of each slot before it
	const int32 Header = 60 + FFactorySimulation::TileCount + 8;
	const int32 SlotBytes = 21 + 5 * Content.MaxStacks();
	const int32 LevelAt = Header + 1 * SlotBytes + 18;
	for (const uint8 Moved : { static_cast<uint8>(3), static_cast<uint8>(0) })
	{
		TArray<uint8> Bad = Saved.Bytes;
		Bad[LevelAt] = Moved;
		Bad[LevelAt + 1] = Moved;
		FFactorySimulation Other(3, Content);
		FByteReader BadReader(Bad.GetData(), Bad.Num());
		TestFalse(*FString::Printf(TEXT("A chest with the level %d is refused"), static_cast<int32>(Moved) * 257), Other.Load(BadReader));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
