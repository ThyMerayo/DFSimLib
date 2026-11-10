// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Replay/ByteStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_PORTS_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimPortsContentTest, "DFSim.Factory.Ports.Content", DFSIM_PORTS_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimPortsPlaceTest, "DFSim.Factory.Ports.Place", DFSIM_PORTS_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimPortsLinkTest, "DFSim.Factory.Ports.Link", DFSIM_PORTS_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimPortsSaveTest, "DFSim.Factory.Ports.Save", DFSIM_PORTS_TEST_FLAGS)

namespace
{
	using namespace DFSim;

	// The kinds the content of these tests adds to the base game's: a chest 2 wide that takes items in only at its west end, from the west, and a belt 2 deep that
	// hands on only from its south end, to the south
	constexpr int32 PortChestKind = 6;
	constexpr int32 SideBeltKind = 7;

	FPortDef MakePort(int32 X, int32 Y, int32 Level, EPortDirection Direction, bool bOutput)
	{
		FPortDef Port;
		Port.X = static_cast<uint8>(X);
		Port.Y = static_cast<uint8>(Y);
		Port.Level = static_cast<uint8>(Level);
		Port.Direction = static_cast<uint8>(Direction);
		Port.bOutput = bOutput;
		return Port;
	}

	FContent MakePortContent()
	{
		FContent Content = FContent::MakeBase();
		FStructureDef Chest;
		Chest.Id = 6;
		Chest.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Chest.Width = 2;
		Chest.NumPorts = 1;
		Chest.Ports[0] = MakePort(0, 0, 0, EPortDirection::West, false);
		Content.AddKind(Chest);
		FStructureDef Belt;
		Belt.Id = 7;
		Belt.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Belt)).Machine;
		Belt.Depth = 2;
		Belt.NumPorts = 1;
		Belt.Ports[0] = MakePort(0, 1, 0, EPortDirection::South, true);
		Content.AddKind(Belt);
		return Content;
	}

	// A plain chest-machine kind with the ports given, in a copy of the base content
	EContentError ValidateWith(int32 Width, int32 Depth, int32 Height, std::initializer_list<FPortDef> Ports)
	{
		FContent Content = FContent::MakeBase();
		FStructureDef Def;
		Def.Id = 6;
		Def.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Def.Width = static_cast<uint8>(Width);
		Def.Depth = static_cast<uint8>(Depth);
		Def.Height = static_cast<uint8>(Height);
		for (const FPortDef& Port : Ports)
		{
			Def.Ports[Def.NumPorts++] = Port;
		}
		Content.AddKind(Def);
		return Content.Validate();
	}

	FCommand PortCommand(EFactoryCommand Type, int32 X, int32 Y, int32 Kind = 0, int32 Direction = 0)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(Type);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = Direction;
		return Command;
	}

	bool PlaceAt(FFactorySimulation& Sim, int32 X, int32 Y, int32 Kind, EDirection Direction)
	{
		return Sim.Apply(PortCommand(EFactoryCommand::Place, X, Y, Kind, static_cast<int32>(Direction))) == EFactoryResult::Done;
	}

	void StepPorts(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	uint32 OreIn(const FFactorySimulation& Sim, int32 X, int32 Y)
	{
		return Sim.GetStored(X, Y, static_cast<uint32>(EItem::Ore));
	}

	constexpr int32 BeltRow = static_cast<int32>(EBuilding::Belt);
} // namespace

bool FDFSimPortsContentTest::RunTest(const FString& Parameters)
{
	using enum EPortDirection;
	TestTrue(TEXT("Content with ports is valid"), MakePortContent().Validate() == EContentError::None);
	TestNotEqual(TEXT("The ports are part of the hash of the content"), MakePortContent().Hash(), FContent::MakeBase().Hash());
	TestTrue(TEXT("The base content has no ports"), FContent::MakeBase().GetDef(static_cast<uint32>(EBuilding::Belt)).NumPorts == 0);

	// A port is on the face of the box it points out of
	TestTrue(TEXT("East face of a 3 wide box"), ValidateWith(3, 2, 1, { MakePort(2, 1, 0, East, false) }) == EContentError::None);
	TestTrue(TEXT("North face"), ValidateWith(3, 2, 1, { MakePort(1, 0, 0, North, false) }) == EContentError::None);
	TestTrue(TEXT("West face"), ValidateWith(3, 2, 1, { MakePort(0, 1, 0, West, false) }) == EContentError::None);
	TestTrue(TEXT("South face"), ValidateWith(3, 2, 1, { MakePort(0, 1, 0, South, false) }) == EContentError::None);
	TestTrue(TEXT("Top face of a 2 tall box"), ValidateWith(1, 1, 2, { MakePort(0, 0, 1, Up, false) }) == EContentError::None);
	TestTrue(TEXT("Bottom face"), ValidateWith(1, 1, 2, { MakePort(0, 0, 0, Down, true) }) == EContentError::None);
	TestTrue(TEXT("East, but not on the east face"), ValidateWith(3, 2, 1, { MakePort(1, 0, 0, East, false) }) == EContentError::BadPort);
	TestTrue(TEXT("South, but not on the south face"), ValidateWith(3, 2, 1, { MakePort(0, 0, 0, South, false) }) == EContentError::BadPort);
	TestTrue(TEXT("Up, but not on the top"), ValidateWith(1, 1, 2, { MakePort(0, 0, 0, Up, false) }) == EContentError::BadPort);
	TestTrue(TEXT("Outside the box"), ValidateWith(3, 2, 1, { MakePort(3, 0, 0, East, false) }) == EContentError::BadPort);
	TestTrue(TEXT("A level outside the box"), ValidateWith(1, 1, 1, { MakePort(0, 0, 1, East, false) }) == EContentError::BadPort);
	TestTrue(TEXT("A direction that does not exist"), ValidateWith(1, 1, 1, { MakePort(0, 0, 0, Count, false) }) == EContentError::BadPort);

	FPortDef OddType = MakePort(0, 0, 0, East, false);
	OddType.Type = static_cast<uint8>(EPortType::Count);
	TestTrue(TEXT("A type that does not exist"), ValidateWith(1, 1, 1, { OddType }) == EContentError::BadPort);
	TestTrue(TEXT("The same port twice"), ValidateWith(1, 1, 1, { MakePort(0, 0, 0, East, false), MakePort(0, 0, 0, East, true) }) == EContentError::BadPort);
	TestTrue(TEXT("Two ports on one cell facing two ways"), ValidateWith(1, 1, 1, { MakePort(0, 0, 0, East, false), MakePort(0, 0, 0, North, false) }) == EContentError::None);
	TestTrue(TEXT("One output"), ValidateWith(2, 1, 1, { MakePort(1, 0, 0, East, true), MakePort(0, 0, 0, West, false) }) == EContentError::None);
	TestTrue(TEXT("Two outputs"), ValidateWith(2, 1, 1, { MakePort(1, 0, 0, East, true), MakePort(0, 0, 0, West, true) }) == EContentError::BadPort);
	return true;
}

bool FDFSimPortsPlaceTest::RunTest(const FString& Parameters)
{
	// A kind 3 wide and 2 deep with a port at its east end, on the second row
	FStructureDef Def;
	Def.Width = 3;
	Def.Depth = 2;
	const FPortDef Port = MakePort(2, 1, 0, EPortDirection::East, true);

	// Turned a quarter at a time, the port stays on the same end of the box and faces out of the face that was east
	const FPlacedPort East = PlacePort(Def, Port, 10, 10, 0);
	TestTrue(TEXT("East: the far column, second row, facing east"), East.Cell.X == 12 && East.Cell.Y == 11 && East.Direction == 0);
	const FPlacedPort North = PlacePort(Def, Port, 10, 10, 1);
	TestTrue(TEXT("North: the box is 2 wide and 3 deep, the port is on its north row, second column"), North.Cell.X == 11 && North.Cell.Y == 10 && North.Direction == 1);
	const FPlacedPort West = PlacePort(Def, Port, 10, 10, 2);
	TestTrue(TEXT("West: the near column, first row, facing west"), West.Cell.X == 10 && West.Cell.Y == 10 && West.Direction == 2);
	const FPlacedPort South = PlacePort(Def, Port, 10, 10, 3);
	TestTrue(TEXT("South: the box is 2 wide and 3 deep, the port is on its south row, first column"), South.Cell.X == 10 && South.Cell.Y == 12 && South.Direction == 3);

	// Every turn puts the port in the box and on the face it points out of
	bool bOnFace = true;
	for (uint8 Facing = 0; Facing < 4; ++Facing)
	{
		FCellBox Box;
		Box.Corner.X = 10;
		Box.Corner.Y = 10;
		Box.Width = static_cast<int16>(Facing % 2 == 0 ? Def.Width : Def.Depth);
		Box.Depth = static_cast<int16>(Facing % 2 == 0 ? Def.Depth : Def.Width);
		const FPlacedPort Placed = PlacePort(Def, Port, 10, 10, Facing);
		const bool bInside = Contains(Box, Placed.Cell);
		const bool bFace = (Placed.Direction == 0 && Placed.Cell.X == 10 + Box.Width - 1) || (Placed.Direction == 1 && Placed.Cell.Y == 10) || (Placed.Direction == 2 && Placed.Cell.X == 10)
			|| (Placed.Direction == 3 && Placed.Cell.Y == 10 + Box.Depth - 1);
		bOnFace = bOnFace && bInside && bFace;
	}
	TestTrue(TEXT("Inside the box and on the right face, whichever way it faces"), bOnFace);

	// Up and down do not turn
	const FPortDef Top = MakePort(0, 0, 0, EPortDirection::Up, false);
	TestTrue(TEXT("Up stays up"), PlacePort(Def, Top, 0, 0, 2).Direction == static_cast<uint8>(EPortDirection::Up));
	return true;
}

bool FDFSimPortsLinkTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakePortContent();
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	FFactorySimulation Sim(11, Content);
	using enum EDirection;

	// A chest that takes in only at its west end, from the west: it covers (10, 5) and (11, 5)
	TestTrue(TEXT("The chest"), PlaceAt(Sim, 10, 5, PortChestKind, East));
	TestTrue(TEXT("A belt on its west, facing it"), PlaceAt(Sim, 9, 5, BeltRow, East));
	TestTrue(TEXT("A belt on its east, facing it"), PlaceAt(Sim, 12, 5, BeltRow, West));
	TestTrue(TEXT("A belt below its west end, facing it"), PlaceAt(Sim, 10, 6, BeltRow, North));
	TestTrue(TEXT("A belt above its west end, facing it"), PlaceAt(Sim, 10, 4, BeltRow, South));
	TestTrue(TEXT("A belt below its east end, facing it"), PlaceAt(Sim, 11, 6, BeltRow, North));
	TestTrue(TEXT("Ore on the belt at its west"), Sim.Inject(9, 5, Ore));
	TestTrue(TEXT("Ore on the belt at its east"), Sim.Inject(12, 5, Ore));
	TestTrue(TEXT("Ore on the belt below its west end"), Sim.Inject(10, 6, Ore));
	TestTrue(TEXT("Ore on the belt above its west end"), Sim.Inject(10, 4, Ore));
	TestTrue(TEXT("Ore on the belt below its east end"), Sim.Inject(11, 6, Ore));
	StepPorts(Sim, 60);
	TestEqual(TEXT("Only the one at the port got in"), OreIn(Sim, 11, 5), 1u);
	TestEqual(TEXT("The west belt gave its ore"), Sim.GetTile(9, 5).Stored, 0u);
	TestEqual(TEXT("The belt at the east end keeps its ore"), Sim.GetTile(12, 5).Stored, 1u);
	TestEqual(TEXT("The belt below the west end keeps its ore"), Sim.GetTile(10, 6).Stored, 1u);
	TestEqual(TEXT("The belt above it keeps its ore"), Sim.GetTile(10, 4).Stored, 1u);
	TestEqual(TEXT("The belt below the east end keeps its ore"), Sim.GetTile(11, 6).Stored, 1u);

	// Turned, the port turns with it: facing north the chest covers (20, 5) and (20, 6), and the port is on its south cell, facing south
	TestTrue(TEXT("The chest facing north"), PlaceAt(Sim, 20, 5, PortChestKind, North));
	TestTrue(TEXT("A belt below it, facing up into the port"), PlaceAt(Sim, 20, 7, BeltRow, North));
	TestTrue(TEXT("A belt beside the other cell, facing it"), PlaceAt(Sim, 19, 5, BeltRow, East));
	TestTrue(TEXT("Ore below"), Sim.Inject(20, 7, Ore));
	TestTrue(TEXT("Ore beside"), Sim.Inject(19, 5, Ore));
	StepPorts(Sim, 60);
	TestEqual(TEXT("The one into the turned port got in"), OreIn(Sim, 20, 5), 1u);
	TestEqual(TEXT("The one at the side did not"), Sim.GetTile(19, 5).Stored, 1u);

	// A belt that hands on through a port at one end of its box, in place of past its front: 1 wide and 2 deep, facing east it covers (30, 8) and (30, 9), and the
	// port is on the south cell, facing south
	TestTrue(TEXT("The belt with a port"), PlaceAt(Sim, 30, 8, SideBeltKind, East));
	TestTrue(TEXT("A chest where its front would go"), PlaceAt(Sim, 31, 8, static_cast<int32>(EBuilding::Chest), East));
	TestTrue(TEXT("A chest below the port"), PlaceAt(Sim, 30, 10, static_cast<int32>(EBuilding::Chest), East));
	TestTrue(TEXT("Ore on it"), Sim.Inject(30, 8, Ore));
	StepPorts(Sim, 60);
	TestEqual(TEXT("It went through the port"), OreIn(Sim, 30, 10), 1u);
	TestEqual(TEXT("Not past the front"), OreIn(Sim, 31, 8), 0u);

	// Taking the target away and building it back links again, and a hash from scratch agrees all along
	TestTrue(TEXT("Taking the chest below the port away"), Sim.Apply(PortCommand(EFactoryCommand::Remove, 30, 10)) == EFactoryResult::Done);
	TestTrue(TEXT("More ore"), Sim.Inject(30, 9, Ore));
	StepPorts(Sim, 60);
	TestEqual(TEXT("It waits"), Sim.GetTile(30, 8).Stored, 1u);
	TestTrue(TEXT("A chest again"), PlaceAt(Sim, 30, 10, static_cast<int32>(EBuilding::Chest), East));
	StepPorts(Sim, 60);
	TestEqual(TEXT("It went in"), OreIn(Sim, 30, 10), 1u);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimPortsSaveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakePortContent();
	const uint32 Ore = static_cast<uint32>(EItem::Ore);
	FFactorySimulation Sim(11, Content);
	TestTrue(TEXT("The chest"), PlaceAt(Sim, 10, 5, PortChestKind, EDirection::East));
	TestTrue(TEXT("A belt at its port"), PlaceAt(Sim, 9, 5, BeltRow, EDirection::East));
	TestTrue(TEXT("A belt that is not at it"), PlaceAt(Sim, 12, 5, BeltRow, EDirection::West));
	TestTrue(TEXT("Ore on both"), Sim.Inject(9, 5, Ore) && Sim.Inject(12, 5, Ore));

	// Saved at once, so the ore is still on the belts: the load has to link them as before
	FByteWriter Saved;
	Sim.Save(Saved);
	FFactorySimulation Same(99, Content);
	FByteReader Reader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	if (!TestTrue(TEXT("Loads"), Same.Load(Reader)))
	{
		return false;
	}
	StepPorts(Sim, 60);
	StepPorts(Same, 60);
	TestEqual(TEXT("The same hash after both play on"), Same.Hash(), Sim.Hash());
	TestEqual(TEXT("The belt at the port gave its ore"), OreIn(Same, 10, 5), 1u);
	TestEqual(TEXT("The other did not"), Same.GetTile(12, 5).Stored, 1u);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
