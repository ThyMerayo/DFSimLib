// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Replay/ByteStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_INCLINE_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineContentTest, "DFSim.Factory.Inclines.Content", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclinePlaceTest, "DFSim.Factory.Inclines.Place", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineFlowTest, "DFSim.Factory.Inclines.Flow", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineRemoveTest, "DFSim.Factory.Inclines.Remove", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineBudgetTest, "DFSim.Factory.Inclines.Budget", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineSurfaceTest, "DFSim.Factory.Inclines.Surface", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineTerrainTest, "DFSim.Factory.Inclines.Terrain", DFSIM_INCLINE_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInclineSaveTest, "DFSim.Factory.Inclines.Save", DFSIM_INCLINE_TEST_FLAGS)

namespace
{
	using namespace DFSim;

	// The kinds these tests add to the base game's: an incline that climbs a level in two cells (2 by 1 and two levels tall: its input is on the west face at the
	// bottom, its output on the east face a level up), a belt that may hang, and the incline that descends
	constexpr int32 InclineKind = 7;
	constexpr int32 HangingBeltKind = 8;
	constexpr int32 DescentKind = 9;

	constexpr int32 PlainBelt = static_cast<int32>(EBuilding::Belt);
	constexpr int32 PlainChest = static_cast<int32>(EBuilding::Chest);

	FPortDef SlopePort(uint8 X, uint8 Y, uint8 Level, EPortDirection Direction, bool bOutput)
	{
		FPortDef Port;
		Port.X = X;
		Port.Y = Y;
		Port.Level = Level;
		Port.Direction = static_cast<uint8>(Direction);
		Port.bOutput = bOutput;
		return Port;
	}

	FStructureDef MakeSlope(const FContent& Content, KindId Id, uint8 Width, uint8 Height, uint8 InLevel, uint8 OutLevel)
	{
		FStructureDef Def;
		Def.Id = Id;
		Def.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Belt)).Machine;
		Def.Width = Width;
		Def.Height = Height;
		Def.bHanging = true;
		Def.NumPorts = 2;
		Def.Ports[0] = SlopePort(0, 0, InLevel, EPortDirection::West, false);
		Def.Ports[1] = SlopePort(static_cast<uint8>(Width - 1), 0, OutLevel, EPortDirection::East, true);
		return Def;
	}

	FContent MakeInclineContent(bool bHanging = true)
	{
		FContent Content = FContent::MakeBase();
		(void)Content.AddKind(MakeSlope(Content, 7, 2, 2, 0, 1));
		FStructureDef Belt;
		Belt.Id = 8;
		Belt.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Belt)).Machine;
		Belt.bHanging = bHanging;
		(void)Content.AddKind(Belt);
		(void)Content.AddKind(MakeSlope(Content, 9, 2, 2, 1, 0));
		return Content;
	}

	FCommand InclinePlace(int32 X, int32 Y, int32 Kind, int32 Level)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = static_cast<int32>(EDirection::East) + 256 * Level;
		return Command;
	}

	FCommand InclineRemove(int32 X, int32 Y, int32 Level)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Remove);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Level;
		return Command;
	}

	void InclineStep(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	// A line from a belt on the ground up an incline, along two belts a level up, and down again to a chest on the ground, in the slots in this order: belt (3,4),
	// incline (4..5,4), belts (6,4) and (7,4) at level 1, descent (8..9,4), chest (10,4)
	bool BuildLine(FFactorySimulation& Sim)
	{
		const FCommand Builds[] = { InclinePlace(3, 4, PlainBelt, 0), InclinePlace(4, 4, InclineKind, 0), InclinePlace(6, 4, HangingBeltKind, 1),
			InclinePlace(7, 4, HangingBeltKind, 1), InclinePlace(8, 4, DescentKind, 0), InclinePlace(10, 4, PlainChest, 0) };
		Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
		return Sim.CountBuildings() == 6;
	}
} // namespace

bool FDFSimInclineContentTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Content with inclines is valid"), MakeInclineContent().Validate() == EContentError::None);
	TestNotEqual(TEXT("Hanging is part of the hash of the content"), MakeInclineContent(true).Hash(), MakeInclineContent(false).Hash());

	// The slope: at most one level of rise to two cells of run, counting the cell of each port
	const auto ValidateWith = [](const FStructureDef& Def) {
		FContent Content = FContent::MakeBase();
		(void)Content.AddKind(Def);
		return Content.Validate();
	};
	const FContent Base = FContent::MakeBase();
	TestTrue(TEXT("One level in two cells"), ValidateWith(MakeSlope(Base, 7, 2, 2, 0, 1)) == EContentError::None);
	TestTrue(TEXT("One level down in two cells"), ValidateWith(MakeSlope(Base, 7, 2, 2, 1, 0)) == EContentError::None);
	TestTrue(TEXT("One level in three cells, which is gentler"), ValidateWith(MakeSlope(Base, 7, 3, 2, 0, 1)) == EContentError::None);
	TestTrue(TEXT("Two levels in four cells"), ValidateWith(MakeSlope(Base, 7, 4, 3, 0, 2)) == EContentError::None);
	TestTrue(TEXT("One level in one cell is too steep"), ValidateWith(MakeSlope(Base, 7, 1, 2, 0, 1)) == EContentError::BadSlope);
	TestTrue(TEXT("Two levels in three cells is too steep"), ValidateWith(MakeSlope(Base, 7, 3, 3, 0, 2)) == EContentError::BadSlope);
	TestTrue(TEXT("Steep and descending is too steep too"), ValidateWith(MakeSlope(Base, 7, 1, 2, 1, 0)) == EContentError::BadSlope);
	FStructureDef Steep = MakeSlope(Base, 7, 1, 2, 0, 1);
	Steep.bHanging = false;
	TestTrue(TEXT("The slope is the rule of a kind that hangs: a machine with ports at two levels is free"), ValidateWith(Steep) == EContentError::None);

	FStructureDef Both = MakeSlope(Base, 7, 2, 2, 0, 1);
	Both.bSurface = true;
	TestTrue(TEXT("A kind that hangs is not a surface"), ValidateWith(Both) == EContentError::BadStacking);
	TestTrue(TEXT("The belt of the base game hangs, and nothing else in it does"), [&Base] {
		for (int32 Index = 1; Index <= Base.Num(); ++Index)
		{
			if (Base.GetDef(static_cast<uint32>(Index)).bHanging != (Index == static_cast<int32>(EBuilding::Belt)))
			{
				return false;
			}
		}
		return true;
	}());
	return true;
}

bool FDFSimInclinePlaceTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content);
	TestTrue(TEXT("An incline on the ground"), Sim.Apply(InclinePlace(4, 4, InclineKind, 0)) == EFactoryResult::Done);
	const FEntityId Incline = Sim.FindAt(5, 4, 1);
	TestTrue(TEXT("It fills its box: both cells at both levels"), Incline.IsValid() && Sim.FindAt(4, 4, 0).Index == Incline.Index && Sim.FindAt(5, 4, 0).Index == Incline.Index);

	// A belt that hangs, a level up where the output of the incline lands
	TestTrue(TEXT("A belt that may hang, on the ground past the top, stands like any"), Sim.Apply(InclinePlace(6, 4, HangingBeltKind, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("It comes down again"), Sim.Apply(InclineRemove(6, 4, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("CheckPlace says Done for the belt where the incline lands"), Sim.CheckPlace(6, 4, HangingBeltKind, 0, 1) == EFactoryResult::Done);
	TestTrue(TEXT("A belt that hangs where the incline hands on"), Sim.Apply(InclinePlace(6, 4, HangingBeltKind, 1)) == EFactoryResult::Done);
	const FEntityId Held = Sim.FindAt(6, 4, 1);
	TestEqual(TEXT("It stands on nothing"), Sim.GetParent(Held.Index), static_cast<EntitySlot>(-1));
	TestEqual(TEXT("Nor is anything on the incline"), Sim.GetChildCount(Incline.Index), 0);
	TestTrue(TEXT("The next one along, held by the first"), Sim.Apply(InclinePlace(7, 4, HangingBeltKind, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("And the next, at the end of the belts a level up"), Sim.Apply(InclinePlace(8, 4, HangingBeltKind, 1)) == EFactoryResult::Done);

	// What is refused
	TestTrue(TEXT("A piece that hangs with nothing to hold it"), Sim.Apply(InclinePlace(6, 8, HangingBeltKind, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("On a level the belts are not on"), Sim.Apply(InclinePlace(9, 4, HangingBeltKind, 2)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Beside a belt, which hands on past its end and not to its side"), Sim.Apply(InclinePlace(6, 5, HangingBeltKind, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("A belt of the base game hangs too"), Sim.CheckPlace(9, 4, PlainBelt, 0, 1) == EFactoryResult::Done);
	TestTrue(TEXT("A chest cannot either"), Sim.Apply(InclinePlace(9, 5, PlainChest, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("A belt that hangs inside the incline"), Sim.Apply(InclinePlace(5, 4, HangingBeltKind, 1)) == EFactoryResult::Occupied);
	TestTrue(TEXT("Before the incline a level up, where it takes nothing in"), Sim.Apply(InclinePlace(3, 4, HangingBeltKind, 1)) == EFactoryResult::Unsupported);

	// A kind that cannot hang is not held, where one that can would be
	{
		FFactorySimulation Sturdy(1, MakeInclineContent(false));
		TestTrue(TEXT("The same incline"), Sturdy.Apply(InclinePlace(4, 4, InclineKind, 0)) == EFactoryResult::Done);
		TestTrue(TEXT("Needs a belt that may hang, and this one cannot"), Sturdy.Apply(InclinePlace(6, 4, HangingBeltKind, 1)) == EFactoryResult::Unsupported);
	}

	// The descent takes in from the belts a level up, so it is built where they end
	TestTrue(TEXT("The descent where the belts end"), Sim.Apply(InclinePlace(9, 4, DescentKind, 0)) == EFactoryResult::Done);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimInclineFlowTest::RunTest(const FString& Parameters)
{
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content);
	if (!TestTrue(TEXT("The line is built"), BuildLine(Sim)))
	{
		return false;
	}
	TestTrue(TEXT("Ore on the first belt"), Sim.Inject(3, 4, Ore, 0));
	InclineStep(Sim, 4);
	TestTrue(TEXT("And a second, once the belt has room"), Sim.Inject(3, 4, Ore, 0));
	InclineStep(Sim, 400);
	TestEqual(TEXT("Both went up the incline, along a level up and down to the chest"), Sim.GetStored(10, 4, Ore, 0), 2u);
	TestEqual(TEXT("Nothing is left on the belts"), Sim.CountItemsOnBelts(), 0);

	// Taking away the end of the line stops it: the items wait where they are
	TestTrue(TEXT("The chest comes down"), Sim.Apply(InclineRemove(10, 4, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("Ore on the first belt again"), Sim.Inject(3, 4, Ore, 0));
	InclineStep(Sim, 400);
	TestEqual(TEXT("It waits, with nothing to hand on to"), Sim.CountItemsOnBelts(), 1);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimInclineRemoveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content);
	if (!TestTrue(TEXT("The line is built"), BuildLine(Sim)))
	{
		return false;
	}

	// The belts a level up are held at both ends, by the incline and by the descent, which stand
	TestTrue(TEXT("The first belt up there comes down: the other still has the descent"), Sim.Apply(InclineRemove(6, 4, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("The descent is all that holds the other now"), Sim.Apply(InclineRemove(8, 4, 0)) == EFactoryResult::Holds);
	TestEqual(TEXT("Nothing came down"), Sim.CountBuildings(), 5);
	TestTrue(TEXT("Built again, the first belt is held by the incline as well"), Sim.Apply(InclinePlace(6, 4, HangingBeltKind, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("Either end can go while the other holds: the incline"), Sim.Apply(InclineRemove(4, 4, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("Now the descent is all that holds the belts"), Sim.Apply(InclineRemove(9, 4, 0)) == EFactoryResult::Holds);
	TestTrue(TEXT("And the belt next to it cannot go while it holds the other"), Sim.Apply(InclineRemove(7, 4, 1)) == EFactoryResult::Holds);
	TestTrue(TEXT("The far one can"), Sim.Apply(InclineRemove(6, 4, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("Then the other"), Sim.Apply(InclineRemove(7, 4, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("And the descent, which holds nothing now"), Sim.Apply(InclineRemove(8, 4, 0)) == EFactoryResult::Done);
	TestEqual(TEXT("A belt and a chest are left"), Sim.CountBuildings(), 2);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimInclineBudgetTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content);
	if (!TestTrue(TEXT("The line is built"), BuildLine(Sim)))
	{
		return false;
	}
	TestEqual(TEXT("The search has a budget of ten thousand pieces"), Sim.GetSupportSearchBudget(), 10000);

	// Taking down the first belt a level up is allowed because the other still reaches the descent, which stands: two pieces are visited to find that. With a budget
	// of one the search runs out first, and the removal is refused though it would have been fine.
	Sim.SetSupportSearchBudget(1);
	TestTrue(TEXT("Refused when the search runs out"), Sim.Apply(InclineRemove(6, 4, 1)) == EFactoryResult::Holds);
	TestEqual(TEXT("Nothing came down"), Sim.CountBuildings(), 6);
	Sim.SetSupportSearchBudget(2);
	TestTrue(TEXT("Done with just enough"), Sim.Apply(InclineRemove(6, 4, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());

	// Many searches in a row, each marking the pieces it visits, give the same answers as the first
	Sim.SetSupportSearchBudget(FFactorySimulation::DefaultSupportSearchBudget);
	for (int32 Round = 0; Round < 20; ++Round)
	{
		TestTrue(TEXT("A belt put back"), Sim.Apply(InclinePlace(6, 4, HangingBeltKind, 1)) == EFactoryResult::Done);
		TestTrue(TEXT("And taken down again"), Sim.Apply(InclineRemove(6, 4, 1)) == EFactoryResult::Done);
		TestTrue(TEXT("The descent that holds the other is kept"), Sim.Apply(InclineRemove(8, 4, 0)) == EFactoryResult::Holds);
	}
	return true;
}

bool FDFSimInclineSurfaceTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeInclineContent();
	constexpr int32 FloorKind = static_cast<int32>(EBuilding::Floor);

	// Belts over a floor that carry on to a decline that stands on the ground: the floor can be taken down, since they have another way to a structure that stands
	{
		FFactorySimulation Sim(1, Content);
		const FCommand Builds[] = { InclinePlace(10, 10, FloorKind, 0), InclinePlace(10, 11, PlainBelt, 1), InclinePlace(11, 11, PlainBelt, 1), InclinePlace(12, 11, PlainBelt, 1),
			InclinePlace(13, 11, DescentKind, 0), InclinePlace(15, 11, PlainBelt, 0) };
		Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
		TestEqual(TEXT("The floor, three belts over it, the decline and a belt on the ground"), Sim.CountBuildings(), 6);
		TestEqual(TEXT("The belts over the floor are not counted among what stands on it"), Sim.GetChildCount(Sim.FindAt(10, 10, 0).Index), 0);
		TestTrue(TEXT("The floor is taken down: the belts are held by the decline"), Sim.Apply(InclineRemove(11, 10, 0)) == EFactoryResult::Done);
		TestEqual(TEXT("And the belts are where they were"), Sim.CountBuildings(), 5);
		TestTrue(TEXT("The belt that was over the floor still hands on"), Sim.Inject(10, 11, static_cast<uint32>(EItem::Ore), 1));
		InclineStep(Sim, 400);
		TestEqual(TEXT("Down the decline to the belt on the ground"), Sim.GetStored(15, 11, static_cast<uint32>(EItem::Ore), 0), 1u);
		TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	}

	// With nothing at the other end the floor holds them up, and stays
	{
		FFactorySimulation Sim(1, Content);
		const FCommand Builds[] = { InclinePlace(10, 10, FloorKind, 0), InclinePlace(10, 11, PlainBelt, 1), InclinePlace(11, 11, PlainBelt, 1) };
		Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
		TestEqual(TEXT("Three stand"), Sim.CountBuildings(), 3);
		TestTrue(TEXT("The floor is not taken down from under belts that nothing else holds"), Sim.Apply(InclineRemove(11, 10, 0)) == EFactoryResult::Holds);
		TestTrue(TEXT("The belts come down"), Sim.Apply(InclineRemove(11, 11, 1)) == EFactoryResult::Done && Sim.Apply(InclineRemove(10, 11, 1)) == EFactoryResult::Done);
		TestTrue(TEXT("And then the floor"), Sim.Apply(InclineRemove(11, 10, 0)) == EFactoryResult::Done);
	}

	// Belts first, then the floor under them: a belt in the middle of the line is held by the floor when it is there, and by nothing before
	{
		FFactorySimulation Sim(1, Content);
		const FCommand Builds[] = { InclinePlace(13, 11, DescentKind, 0), InclinePlace(12, 11, PlainBelt, 1), InclinePlace(11, 11, PlainBelt, 1), InclinePlace(10, 11, PlainBelt, 1) };
		Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
		TestEqual(TEXT("A decline and three belts held by it"), Sim.CountBuildings(), 4);
		TestTrue(TEXT("The belt in the middle is held by the one beside it: the far one would hang"), Sim.Apply(InclineRemove(11, 11, 1)) == EFactoryResult::Holds);
		TestTrue(TEXT("A floor under the belts"), Sim.Apply(InclinePlace(10, 10, FloorKind, 0)) == EFactoryResult::Done);
		TestEqual(TEXT("Nothing stands on it as far as it counts"), Sim.GetChildCount(Sim.FindAt(10, 10, 0).Index), 0);
		TestTrue(TEXT("The belt in the middle comes down: each neighbor is over the floor"), Sim.Apply(InclineRemove(11, 11, 1)) == EFactoryResult::Done);
		TestTrue(TEXT("The floor goes: what is left over it is held by the decline's line, or not"), Sim.Apply(InclineRemove(11, 10, 0)) == EFactoryResult::Holds);
		TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	}
	return true;
}

bool FDFSimInclineTerrainTest::RunTest(const FString& Parameters)
{
	// Ground one level up from the tenth column of points on: the cell on the step (the ninth) has ground of both heights under it
	FTerrain Terrain(FFactorySimulation::Width, FFactorySimulation::Height);
	for (int32 Y = 0; Y <= Terrain.Depth; ++Y)
	{
		for (int32 X = 9; X <= Terrain.Width; ++X)
		{
			Terrain.Heights[Y * (Terrain.Width + 1) + X] = 1;
		}
	}
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content, Terrain);

	// An incline on the low ground, whose top is level with the ground above
	TestTrue(TEXT("An incline on the low ground"), Sim.Apply(InclinePlace(6, 4, InclineKind, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("A belt on the low ground for it to be fed by"), Sim.Apply(InclinePlace(5, 4, PlainBelt, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("A belt that hangs over the step, a level up"), Sim.Apply(InclinePlace(8, 4, HangingBeltKind, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("A belt on the high ground, which stands"), Sim.Apply(InclinePlace(9, 4, PlainBelt, 1)) == EFactoryResult::Done);
	TestTrue(TEXT("A chest on the high ground"), Sim.Apply(InclinePlace(10, 4, PlainChest, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("The belt on the high ground stands on the ground"), Sim.GetParent(Sim.FindAt(9, 4, 1).Index), static_cast<EntitySlot>(-1));

	// Not inside the ground: level 0 on the high ground is under it
	TestTrue(TEXT("A piece that hangs inside the ground"), Sim.Apply(InclinePlace(10, 6, HangingBeltKind, 0)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Even beside what is built"), Sim.Apply(InclinePlace(11, 4, HangingBeltKind, 0)) == EFactoryResult::Unsupported);

	TestTrue(TEXT("Ore on the low belt"), Sim.Inject(5, 4, Ore, 0));
	InclineStep(Sim, 400);
	TestEqual(TEXT("It climbed the incline onto the higher ground"), Sim.GetStored(10, 4, Ore, 1), 1u);

	// The belt over the step is held by the incline and by the belt on the high ground, which stands
	TestTrue(TEXT("The incline can go: the belt over the step is held by the one on the high ground"), Sim.Apply(InclineRemove(6, 4, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("Then the belt over the step"), Sim.Apply(InclineRemove(8, 4, 1)) == EFactoryResult::Done);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimInclineSaveTest::RunTest(const FString& Parameters)
{
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	const FContent Content = MakeInclineContent();
	FFactorySimulation Sim(1, Content);
	if (!TestTrue(TEXT("The line is built"), BuildLine(Sim)))
	{
		return false;
	}
	TestTrue(TEXT("Ore on the first belt"), Sim.Inject(3, 4, Ore, 0));
	InclineStep(Sim, 20);

	FByteWriter Saved;
	Sim.Save(Saved);
	FFactorySimulation Same(2, Content);
	FByteReader Reader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	if (!TestTrue(TEXT("A world with belts that hang loads"), Same.Load(Reader)))
	{
		return false;
	}
	TestEqual(TEXT("With the same hash"), Same.Hash(), Sim.Hash());
	InclineStep(Sim, 400);
	InclineStep(Same, 400);
	TestEqual(TEXT("They play on the same"), Same.Hash(), Sim.Hash());
	TestEqual(TEXT("And the ore got to the chest"), Same.GetStored(10, 4, Ore, 0), 1u);

	// A belt that hangs from nothing is refused. The slots are at their place in the bytes: the counters and the terrain, then the bytes of each slot before it.
	const int32 Header = 60 + FFactorySimulation::TileCount + 8;
	const int32 SlotBytes = 21 + 5 * Content.MaxStacks();
	{
		// The first belt up there (slot 2) is given the level 3, where nothing is near it
		TArray<uint8> Bad = Saved.Bytes;
		const int32 LevelAt = Header + 2 * SlotBytes + 18;
		Bad[LevelAt] = 3;
		Bad[LevelAt + 1] = 0;
		FFactorySimulation Other(3, Content);
		FByteReader BadReader(Bad.GetData(), Bad.Num());
		TestFalse(TEXT("A belt that hangs two levels over the line is refused"), Other.Load(BadReader));
	}
	{
		// The incline (slot 1) and the descent (slot 4) are moved away, and the two belts a level up have only each other
		TArray<uint8> Bad = Saved.Bytes;
		const uint32 Incline = static_cast<uint32>(FFactorySimulation::IndexOf(20, 24));
		const uint32 Descent = static_cast<uint32>(FFactorySimulation::IndexOf(20, 20));
		const int32 InclineAt = Header + 1 * SlotBytes + 4;
		const int32 DescentAt = Header + 4 * SlotBytes + 4;
		Bad[InclineAt] = static_cast<uint8>(Incline & 0xff);
		Bad[InclineAt + 1] = static_cast<uint8>((Incline >> 8) & 0xff);
		Bad[InclineAt + 2] = 0;
		Bad[InclineAt + 3] = 0;
		Bad[DescentAt] = static_cast<uint8>(Descent & 0xff);
		Bad[DescentAt + 1] = static_cast<uint8>((Descent >> 8) & 0xff);
		Bad[DescentAt + 2] = 0;
		Bad[DescentAt + 3] = 0;
		FFactorySimulation Other(3, Content);
		FByteReader BadReader(Bad.GetData(), Bad.Num());
		TestFalse(TEXT("With nothing that stands holding them the belts a level up are refused"), Other.Load(BadReader));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
