// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactoryContent.h"
#include "Factory/FactorySimulation.h"
#include "Snapshot/Snapshot.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_CONTENT_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests::ContentTests
{
	// The runtime indices and the ids of the items of MakeCustom, which are not the same
	constexpr uint32 OreItem = 1;
	constexpr uint32 PlateItem = 2;
	constexpr int32 OreId = 10;
	constexpr int32 PlateId = 20;

	// The runtime indices of the kinds of MakeCustom, in the order they are added
	constexpr int32 FastBelt = 1;
	constexpr int32 SmallChest = 2;
	constexpr int32 DrillKind = 3;
	constexpr int32 Crusher = 4;
	constexpr int32 BigChest = 5;
	constexpr int32 SlowBelt = 6;
	constexpr int32 SlowBeltId = 7;
	constexpr int32 PairChest = 7;
	constexpr int32 PairChestId = 8;
	constexpr int32 Pipe = 8;

	// A kind of structure that is the machine in a row of the table
	FStructureDef KindOf(uint16 Id, int32 Row, bool bRequiresOre = false)
	{
		FStructureDef Def;
		Def.Id = Id;
		Def.Machine = static_cast<ParamRow>(Row);
		Def.bRequiresOre = bRequiresOre;
		return Def;
	}

	// A machine that holds one item and hands it on, as a belt does
	FMachineParams RelayMachine(uint8 Interval, uint8 Limit)
	{
		FMachineParams Machine;
		Machine.InputSlots = 1;
		Machine.InputLimit = Limit;
		Machine.HandOnInterval = Interval;
		return Machine;
	}

	// A machine that keeps what it takes in, as a chest does
	FMachineParams StoreMachine(uint8 Slots)
	{
		FMachineParams Machine;
		Machine.InputSlots = Slots;
		return Machine;
	}

	// Content that is not the base: ore that stacks to two and plates to three, a belt that moves every tick, a chest with one stack, a miner that works every
	// second tick, a machine that turns plates into ore in three ticks, a chest with four stacks, a belt as slow as the base one, with an id that is not its
	// index, a chest with two stacks, and a pipe that holds up to five of anything, which is more than a stack does
	FContent MakeCustom()
	{
		FContent Content;
		FItemDef OreDef;
		OreDef.Id = OreId;
		OreDef.StackSize = 2;
		(void)Content.AddItem(OreDef);
		FItemDef PlateDef;
		PlateDef.Id = PlateId;
		PlateDef.StackSize = 3;
		(void)Content.AddItem(PlateDef);

		const int32 Fast = Content.AddMachine(RelayMachine(1, 1));
		const int32 Small = Content.AddMachine(StoreMachine(1));
		FMachineParams DrillMachine;
		DrillMachine.OutputItem = static_cast<ItemIndex>(OreItem);
		DrillMachine.OutputSlots = 1;
		DrillMachine.OutputLimit = 1;
		DrillMachine.Ticks = 2;
		DrillMachine.HandOnInterval = 1;
		const int32 Drill = Content.AddMachine(DrillMachine);
		FMachineParams CrusherMachine;
		CrusherMachine.InputItem = static_cast<ItemIndex>(PlateItem);
		CrusherMachine.InputSlots = 1;
		CrusherMachine.InputLimit = 2;
		CrusherMachine.OutputItem = static_cast<ItemIndex>(OreItem);
		CrusherMachine.OutputSlots = 1;
		CrusherMachine.OutputLimit = 1;
		CrusherMachine.Ticks = 3;
		CrusherMachine.HandOnInterval = 1;
		const int32 Crush = Content.AddMachine(CrusherMachine);
		const int32 Big = Content.AddMachine(StoreMachine(4));
		const int32 Slow = Content.AddMachine(RelayMachine(4, 1));
		const int32 Pair = Content.AddMachine(StoreMachine(2));
		const int32 Wide = Content.AddMachine(RelayMachine(1, 5));

		(void)Content.AddKind(KindOf(1, Fast));
		(void)Content.AddKind(KindOf(2, Small));
		(void)Content.AddKind(KindOf(3, Drill, true));
		(void)Content.AddKind(KindOf(4, Crush));
		(void)Content.AddKind(KindOf(5, Big));
		(void)Content.AddKind(KindOf(SlowBeltId, Slow));
		(void)Content.AddKind(KindOf(PairChestId, Pair));
		(void)Content.AddKind(KindOf(9, Wide));
		return Content;
	}

	FCommand PlaceKind(int32 X, int32 Y, int32 Kind)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = static_cast<int32>(EDirection::East);
		return Command;
	}

	// The first row with Length cells in a row that have no ore
	bool FindBareRun(const FFactorySimulation& Sim, int32 Length, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X + Length <= FFactorySimulation::Width; ++X)
			{
				bool bBare = true;
				for (int32 Offset = 0; Offset < Length; ++Offset)
				{
					bBare = bBare && Sim.GetTile(X + Offset, Y).Ore == 0;
				}
				if (bBare)
				{
					OutX = X;
					OutY = Y;
					return true;
				}
			}
		}
		return false;
	}

	// An ore cell with a cell after it to the east
	bool FindOreWithRoom(const FFactorySimulation& Sim, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X + 1 < FFactorySimulation::Width; ++X)
			{
				if (Sim.GetTile(X, Y).Ore != 0)
				{
					OutX = X;
					OutY = Y;
					return true;
				}
			}
		}
		return false;
	}

	void StepTicks(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	// The items of the base content, for tables that need some
	void AddBaseItems(FContent& Content)
	{
		FItemDef Ore;
		Ore.Id = 1;
		(void)Content.AddItem(Ore);
		FItemDef Plate;
		Plate.Id = 2;
		(void)Content.AddItem(Plate);
	}

	// A table of the base items, the machine given and one kind that is it
	FContent WithMachine(const FMachineParams& Machine)
	{
		FContent Content;
		AddBaseItems(Content);
		(void)Content.AddMachine(Machine);
		(void)Content.AddKind(KindOf(1, 0));
		return Content;
	}

	// A machine that works: takes ore and makes plates in two ticks, as a furnace does
	FMachineParams FineWorker()
	{
		FMachineParams Machine;
		Machine.InputItem = static_cast<ItemIndex>(EItem::Ore);
		Machine.InputSlots = 1;
		Machine.OutputItem = static_cast<ItemIndex>(EItem::Plate);
		Machine.OutputSlots = 1;
		Machine.Ticks = 2;
		Machine.HandOnInterval = 1;
		return Machine;
	}

	// A machine that makes ore out of nothing, as a miner does
	FMachineParams FineSource()
	{
		FMachineParams Machine;
		Machine.OutputItem = static_cast<ItemIndex>(EItem::Ore);
		Machine.OutputSlots = 1;
		Machine.Ticks = 2;
		Machine.HandOnInterval = 1;
		return Machine;
	}

	// Where the first slot of a save starts, and where its kind and its first stack are
	constexpr int32 FirstSlotAt = 4 + 8 + 8 + 24 + 8 + 4 + 4 + FFactorySimulation::TileCount;
	constexpr int32 KindOffset = 12;
	constexpr int32 FirstStackOffset = 17;
} // namespace DFSim::Tests::ContentTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentTest, "DFSim.Core.Factory.Content", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	// The base content is valid, and its kinds are those the enum names, at the indices the enum gives
	const FContent Base = FContent::MakeBase();
	TestEqual(TEXT("The base content is valid"), Base.Validate(), EContentError::None);
	TestEqual(TEXT("Four kinds"), Base.Num(), static_cast<int32>(EBuilding::Count) - 1);
	TestEqual(TEXT("Two items"), Base.NumItems(), static_cast<int32>(EItem::Count) - 1);
	for (uint32 Item = 1; Item < static_cast<uint32>(EItem::Count); ++Item)
	{
		TestTrue(TEXT("Is an item"), Base.IsItem(Item));
		TestEqual(TEXT("Its id is its index"), static_cast<uint32>(Base.GetItem(Item).Id), Item);
		TestEqual(TEXT("Found by id"), Base.FindItemById(Item), Item);
	}
	TestTrue(TEXT("0 is not an item"), !Base.IsItem(0));
	TestTrue(TEXT("Nor one past the end"), !Base.IsItem(static_cast<uint32>(EItem::Count)));
	TestEqual(TEXT("No item has id 0"), Base.FindItemById(0), 0u);
	TestEqual(TEXT("The most stacks is the chest's"), Base.MaxStacks(), 8);
	for (uint32 Kind = 1; Kind < static_cast<uint32>(EBuilding::Count); ++Kind)
	{
		TestTrue(TEXT("Is a kind"), Base.IsKind(Kind));
		TestEqual(TEXT("Its id is its index"), static_cast<uint32>(Base.GetDef(Kind).Id), Kind);
		TestEqual(TEXT("Found by id"), Base.FindById(Kind), Kind);
	}
	TestTrue(TEXT("0 is not a kind"), !Base.IsKind(0));
	TestTrue(TEXT("Nor one past the end"), !Base.IsKind(static_cast<uint32>(EBuilding::Count)));
	TestEqual(TEXT("No row has id 0"), Base.FindById(0), 0u);
	TestEqual(TEXT("Nor an id that is not there"), Base.FindById(static_cast<uint32>(EBuilding::Count)), 0u);
	TestTrue(TEXT("Only a miner needs ore"), Base.GetDef(static_cast<uint32>(EBuilding::Miner)).bRequiresOre && !Base.GetDef(static_cast<uint32>(EBuilding::Belt)).bRequiresOre);

	// What the machines of the base content are, said by their numbers: a belt hands on what it takes, a miner makes from nothing, a furnace makes from an input,
	// a chest keeps
	{
		const FMachineParams& Belt = Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Belt)));
		const FMachineParams& Miner = Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Miner)));
		const FMachineParams& Furnace = Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Furnace)));
		const FMachineParams& Chest = Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Chest)));
		TestTrue(TEXT("A belt is a relay"), Belt.IsRelay() && !Belt.IsStore());
		TestTrue(TEXT("A chest is a store"), Chest.IsStore() && !Chest.IsRelay());
		TestTrue(TEXT("A miner and a furnace are neither"), !Miner.IsRelay() && !Miner.IsStore() && !Furnace.IsRelay() && !Furnace.IsStore());
		TestEqual(TEXT("A miner has no input"), static_cast<int32>(Miner.InputSlots), 0);
		TestEqual(TEXT("A furnace takes ore"), static_cast<uint32>(Furnace.InputItem), static_cast<uint32>(EItem::Ore));
		TestEqual(TEXT("And makes plates"), static_cast<uint32>(Furnace.OutputItem), static_cast<uint32>(EItem::Plate));
		TestEqual(TEXT("A belt's one stack holds one"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), Belt.InputLimit)), 1);
		TestEqual(TEXT("A chest's holds the stack size"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), Chest.InputLimit)), 100);
		TestEqual(TEXT("No limit goes past the stack size"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), 250)), 100);
	}

	// The hash is the same for the same table and changes with any parameter
	TestEqual(TEXT("Same table, same hash"), Base.Hash(), FContent::MakeBase().Hash());
	TestTrue(TEXT("Another interval, another hash"), WithMachine(RelayMachine(4, 1)).Hash() != WithMachine(RelayMachine(5, 1)).Hash());
	TestTrue(TEXT("Another number of stacks, another hash"), WithMachine(StoreMachine(10)).Hash() != WithMachine(StoreMachine(11)).Hash());
	TestTrue(TEXT("Another table, another hash"), Base.Hash() != MakeCustom().Hash());
	{
		FContent Other = MakeCustom();
		FContent Same = MakeCustom();
		TestEqual(TEXT("Same items, same hash"), Other.Hash(), Same.Hash());
		FItemDef Extra;
		Extra.Id = 30;
		(void)Same.AddItem(Extra);
		TestTrue(TEXT("Another item, another hash"), Other.Hash() != Same.Hash());
	}

	// What a table must be to be accepted
	TestEqual(TEXT("Custom content is valid"), MakeCustom().Validate(), EContentError::None);
	TestEqual(TEXT("No kinds"), FContent().Validate(), EContentError::NoKinds);
	{
		FContent Content = WithMachine(StoreMachine(1));
		FItemDef Item;
		Item.Id = 0;
		(void)Content.AddItem(Item);
		TestEqual(TEXT("An item with id 0"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		FItemDef Item;
		Item.Id = 1;
		(void)Content.AddItem(Item);
		TestEqual(TEXT("An item id that goes down"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content;
		FItemDef Item;
		Item.Id = 5;
		(void)Content.AddItem(Item);
		(void)Content.AddMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(1, 0));
		TestEqual(TEXT("An item"), Content.Validate(), EContentError::None);
		(void)Content.AddItem(Item);
		TestEqual(TEXT("The same item id twice"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content;
		FItemDef Item;
		Item.Id = 5;
		Item.StackSize = 0;
		(void)Content.AddItem(Item);
		(void)Content.AddMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(1, 0));
		TestEqual(TEXT("A stack that holds nothing"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(0, 0));
		TestEqual(TEXT("An id of 0"), Content.Validate(), EContentError::BadId);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(1, 0));
		TestEqual(TEXT("The same id twice"), Content.Validate(), EContentError::IdsNotAscending);
	}
	{
		FContent Content;
		(void)Content.AddMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(0xffff, 0));
		(void)Content.AddKind(KindOf(2, 0));
		TestEqual(TEXT("Ids that go down"), Content.Validate(), EContentError::IdsNotAscending);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(2, 1)); // there is no row 1
		TestEqual(TEXT("A machine row that is not there"), Content.Validate(), EContentError::BadReference);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(2, -2));
		TestEqual(TEXT("A negative row that is not the none"), Content.Validate(), EContentError::BadReference);
	}
	{
		FContent Content = WithMachine(StoreMachine(1));
		(void)Content.AddKind(KindOf(2, -1));
		TestEqual(TEXT("A kind with no machine"), Content.Validate(), EContentError::NoMachine);
	}

	// What a machine must be to be accepted
	TestEqual(TEXT("A relay"), WithMachine(RelayMachine(1, 1)).Validate(), EContentError::None);
	TestEqual(TEXT("A relay with no limit"), WithMachine(RelayMachine(4, 0)).Validate(), EContentError::None);
	TestEqual(TEXT("A store"), WithMachine(StoreMachine(1)).Validate(), EContentError::None);
	TestEqual(TEXT("A worker"), WithMachine(FineWorker()).Validate(), EContentError::None);
	TestEqual(TEXT("A source"), WithMachine(FineSource()).Validate(), EContentError::None);
	TestEqual(TEXT("A machine that holds nothing"), WithMachine(FMachineParams()).Validate(), EContentError::BadParameter);
	{
		FMachineParams Machine = StoreMachine(1);
		Machine.InputItem = 3; // there are two items
		TestEqual(TEXT("An input item that does not exist"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = StoreMachine(1);
		Machine.InputItem = static_cast<ItemIndex>(EItem::Ore);
		TestEqual(TEXT("A store of one item"), WithMachine(Machine).Validate(), EContentError::None);
		Machine = RelayMachine(1, 1);
		Machine.OutputItem = static_cast<ItemIndex>(EItem::Ore); // an output item and no output
		TestEqual(TEXT("An output item with no output stacks"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = StoreMachine(1);
		Machine.InputSlots = 0;
		Machine.InputLimit = 3; // a limit and no stacks
		Machine.OutputSlots = 1;
		TestEqual(TEXT("An input limit with no input stacks"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = StoreMachine(1);
		Machine.OutputSlots = 1; // output stacks, but nothing is made to put in them
		TestEqual(TEXT("Output stacks of a machine that does no work"), WithMachine(Machine).Validate(), EContentError::BadParameter);
	}
	{
		FMachineParams Machine = FineWorker();
		Machine.Ticks = 1;
		TestEqual(TEXT("A batch of one tick, which progress cannot count"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = FineWorker();
		Machine.OutputSlots = 0;
		Machine.OutputItem = 0;
		TestEqual(TEXT("Work that makes nothing"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = FineWorker();
		Machine.OutputItem = 0;
		TestEqual(TEXT("Work that makes no item in particular"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = FineWorker();
		Machine.InputItem = 0;
		TestEqual(TEXT("Work that takes no item in particular"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = FineWorker();
		Machine.OutputItem = 3;
		TestEqual(TEXT("Work that makes an item that does not exist"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = FineWorker();
		Machine.HandOnInterval = 0;
		TestEqual(TEXT("A worker that never hands on is fine, it just fills up"), WithMachine(Machine).Validate(), EContentError::None);
	}

	// The runtime index is the position, and the id is what the table says
	const FContent Custom = MakeCustom();
	TestEqual(TEXT("Eight kinds"), Custom.Num(), Pipe);
	TestEqual(TEXT("Two items, with ids that are not their indices"), Custom.NumItems(), 2);
	TestEqual(TEXT("Ore has the index 1"), Custom.FindItemById(OreId), OreItem);
	TestEqual(TEXT("Plates the index 2"), Custom.FindItemById(PlateId), PlateItem);
	TestEqual(TEXT("Id 1 is no item"), Custom.FindItemById(1), 0u);
	TestEqual(TEXT("Ore stacks to two"), static_cast<int32>(Custom.GetItem(OreItem).StackSize), 2);
	TestEqual(TEXT("Plates to three"), static_cast<int32>(Custom.GetItem(PlateItem).StackSize), 3);
	TestEqual(TEXT("The most stacks is the big chest's"), Custom.MaxStacks(), 4);
	TestEqual(TEXT("The slow belt has the index 6"), Custom.FindById(SlowBeltId), static_cast<uint32>(SlowBelt));
	TestEqual(TEXT("And the id 7"), static_cast<int32>(Custom.GetDef(SlowBelt).Id), SlowBeltId);
	TestEqual(TEXT("Id 6 is nothing"), Custom.FindById(6), 0u);
	TestEqual(TEXT("A limit beyond the stack size is the stack size"), static_cast<int32>(Custom.StackLimit(static_cast<ItemIndex>(OreItem), 5)), 2);
	TestEqual(TEXT("Under it, the limit"), static_cast<int32>(Custom.StackLimit(static_cast<ItemIndex>(PlateItem), 2)), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentRunTest, "DFSim.Core.Factory.ContentRun", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentRunTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	// A relay that hands on every tick takes an item along three belts to a chest in three ticks; the base belt, which moves every fourth, has not
	{
		FFactorySimulation Fast(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Fast, 4, X, Y));
		for (int32 Offset = 0; Offset < 3; ++Offset)
		{
			TestEqual(TEXT("A fast belt"), Fast.Apply(PlaceKind(X + Offset, Y, FastBelt)), EFactoryResult::Done);
		}
		TestEqual(TEXT("A chest"), Fast.Apply(PlaceKind(X + 3, Y, BigChest)), EFactoryResult::Done);
		TestTrue(TEXT("An item on the first"), Fast.Inject(X, Y, OreItem));
		StepTicks(Fast, 3);
		TestEqual(TEXT("Delivered in three ticks"), Fast.GetDelivered(), 1u);
		TestEqual(TEXT("To the chest"), Fast.GetStored(X + 3, Y, OreItem), 1u);
		TestEqual(TEXT("Nothing is left on the belts"), Fast.CountItemsOnBelts(), 0);
		TestEqual(TEXT("Incremental hash"), Fast.Hash(), Fast.HashFromScratch());

		FFactorySimulation Slow(1);
		for (int32 Offset = 0; Offset < 3; ++Offset)
		{
			TestEqual(TEXT("A base belt"), Slow.Apply(PlaceKind(X + Offset, Y, static_cast<int32>(EBuilding::Belt))), EFactoryResult::Done);
		}
		TestEqual(TEXT("A base chest"), Slow.Apply(PlaceKind(X + 3, Y, static_cast<int32>(EBuilding::Chest))), EFactoryResult::Done);
		TestTrue(TEXT("An item on the first"), Slow.Inject(X, Y, static_cast<uint32>(EItem::Ore)));
		StepTicks(Slow, 3);
		TestEqual(TEXT("Not delivered yet"), Slow.GetDelivered(), 0u);
		TestEqual(TEXT("It is on the second belt"), Slow.GetTile(X + 1, Y).Item, static_cast<ItemIndex>(EItem::Ore));
	}

	// A chest of this content has one stack, which holds two ore, and what it cannot take stays where it is
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A small chest"), Sim.Apply(PlaceKind(X + 1, Y, SmallChest)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 3; ++Round)
		{
			TestTrue(TEXT("An item on the belt"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("It took two"), Sim.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("The third waits on the belt"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(OreItem));
		StepTicks(Sim, 5);
		TestEqual(TEXT("And is not taken later"), Sim.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("Nor does a plate fit in the one stack"), Sim.GetStored(X + 1, Y, PlateItem), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	// A chest of two stacks fills the first stack of an item before it starts the second, and a stack holds one kind of item only
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest of two stacks"), Sim.Apply(PlaceKind(X + 1, Y, PairChest)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 5; ++Round)
		{
			TestTrue(TEXT("An ore on the belt"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("Four ore fit, two stacks of two"), Sim.GetStored(X + 1, Y, OreItem), 4u);
		TestEqual(TEXT("The fifth waits"), static_cast<int32>(Sim.GetTile(X, Y).Item), static_cast<int32>(OreItem));
		TestEqual(TEXT("Stored in all"), Sim.GetTile(X + 1, Y).Stored, 4u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		FFactorySimulation Mixed(1, MakeCustom());
		TestEqual(TEXT("A belt"), Mixed.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest of two stacks"), Mixed.Apply(PlaceKind(X + 1, Y, PairChest)), EFactoryResult::Done);
		TestTrue(TEXT("A plate on the belt"), Mixed.Inject(X, Y, PlateItem));
		StepTicks(Mixed, 1);
		for (int32 Round = 0; Round < 3; ++Round)
		{
			TestTrue(TEXT("An ore on the belt"), Mixed.Inject(X, Y, OreItem));
			StepTicks(Mixed, 1);
		}
		TestEqual(TEXT("A plate took a stack"), Mixed.GetStored(X + 1, Y, PlateItem), 1u);
		TestEqual(TEXT("Ore took the other and no more"), Mixed.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("The third ore waits, for the plate's stack is not for ore"), static_cast<int32>(Mixed.GetTile(X, Y).Item), static_cast<int32>(OreItem));
	}

	// A relay can hold several items, as many as its limit and the stack size of each item allow
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 1, X, Y));
		TestEqual(TEXT("A pipe"), Sim.Apply(PlaceKind(X, Y, Pipe)), EFactoryResult::Done);
		TestTrue(TEXT("An ore"), Sim.Inject(X, Y, OreItem));
		TestTrue(TEXT("Another, for an ore stacks to two"), Sim.Inject(X, Y, OreItem));
		TestFalse(TEXT("Not a third, though the limit is five"), Sim.Inject(X, Y, OreItem));
		TestFalse(TEXT("Nor a plate, the only stack being ore's"), Sim.Inject(X, Y, PlateItem));
		TestEqual(TEXT("Two on the belt"), Sim.CountItemsOnBelts(), 2);
		TestEqual(TEXT("And the tile says ore"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(OreItem));

		FFactorySimulation Plates(1, MakeCustom());
		TestEqual(TEXT("A pipe"), Plates.Apply(PlaceKind(X, Y, Pipe)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 3; ++Round)
		{
			TestTrue(TEXT("A plate"), Plates.Inject(X, Y, PlateItem));
		}
		TestFalse(TEXT("Not a fourth: a plate stacks to three"), Plates.Inject(X, Y, PlateItem));
		TestEqual(TEXT("Incremental hash"), Plates.Hash(), Plates.HashFromScratch());
	}

	// A miner that works every second tick makes one in two ticks, but hands on and holds one only: of eight ticks, four made, the last still in it
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("An ore cell"), FindOreWithRoom(Sim, X, Y));
		TestEqual(TEXT("A drill"), Sim.Apply(PlaceKind(X, Y, DrillKind)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 1, Y, BigChest)), EFactoryResult::Done);
		StepTicks(Sim, 8);
		TestEqual(TEXT("Four made"), Sim.GetMined(), 4u);
		TestEqual(TEXT("Three in the chest"), Sim.GetStored(X + 1, Y, OreItem), 3u);
		TestEqual(TEXT("The fourth still in the drill"), Sim.GetTile(X, Y).Output, 1u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		int32 BareX = 0;
		int32 BareY = 0;
		TestTrue(TEXT("A bare cell"), FindBareRun(Sim, 1, BareX, BareY));
		TestEqual(TEXT("A drill needs ore here too"), Sim.Apply(PlaceKind(BareX, BareY, DrillKind)), EFactoryResult::NeedsOre);

		// The base miner takes sixteen ticks to make one, and hands it on in the next
		FFactorySimulation BaseSim(1);
		TestEqual(TEXT("A base miner"), BaseSim.Apply(PlaceKind(X, Y, static_cast<int32>(EBuilding::Miner))), EFactoryResult::Done);
		TestEqual(TEXT("A base chest"), BaseSim.Apply(PlaceKind(X + 1, Y, static_cast<int32>(EBuilding::Chest))), EFactoryResult::Done);
		StepTicks(BaseSim, 15);
		TestEqual(TEXT("None made in fifteen ticks"), BaseSim.GetMined(), 0u);
		StepTicks(BaseSim, 1);
		TestEqual(TEXT("One in sixteen"), BaseSim.GetMined(), 1u);
		StepTicks(BaseSim, 1);
		TestEqual(TEXT("In the chest the tick after"), BaseSim.GetStored(X + 1, Y, static_cast<uint32>(EItem::Ore)), 1u);
	}

	// A machine of this content turns plates into ore, and refuses ore
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 3, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A crusher"), Sim.Apply(PlaceKind(X + 1, Y, Crusher)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 2, Y, BigChest)), EFactoryResult::Done);
		TestTrue(TEXT("A plate on the belt"), Sim.Inject(X, Y, PlateItem));
		StepTicks(Sim, 4);
		TestEqual(TEXT("One batch made"), Sim.GetSmelted(), 1u);
		TestEqual(TEXT("It came out as ore"), Sim.GetStored(X + 2, Y, OreItem), 1u);
		TestEqual(TEXT("And not as plates"), Sim.GetStored(X + 2, Y, PlateItem), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		TestTrue(TEXT("Ore on the belt"), Sim.Inject(X, Y, OreItem));
		StepTicks(Sim, 6);
		TestEqual(TEXT("Not taken by the crusher"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(OreItem));
		TestEqual(TEXT("Which holds nothing"), Sim.GetTile(X + 1, Y).Input, 0u);
	}

	// A placement of a kind the content does not have is refused
	{
		FFactorySimulation Sim(1, MakeCustom());
		TestEqual(TEXT("Not index 0"), Sim.Apply(PlaceKind(0, 0, 0)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not one past the end"), Sim.Apply(PlaceKind(0, 0, Pipe + 1)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not the id of the last"), Sim.Apply(PlaceKind(0, 0, 9)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not a negative"), Sim.Apply(PlaceKind(0, 0, -1)), EFactoryResult::BadBuilding);
	}

	// A save names its kinds and items by id and its content by hash, and loads into the same content only
	{
		FFactorySimulation Sim(5, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A slow belt"), Sim.Apply(PlaceKind(X, Y, SlowBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 1, Y, BigChest)), EFactoryResult::Done);
		StepTicks(Sim, 10);

		TestTrue(TEXT("An ore on the belt"), Sim.Inject(X, Y, OreItem));
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);
		TestEqual(TEXT("The item is saved as its id, not its index"), static_cast<int32>(Snapshot.State[FirstSlotAt + FirstStackOffset]), OreId);
		TestEqual(TEXT("In two bytes"), static_cast<int32>(Snapshot.State[FirstSlotAt + FirstStackOffset + 1]), 0);
		TestEqual(TEXT("The belt is saved as its id"), static_cast<int32>(Snapshot.State[FirstSlotAt + KindOffset]), SlowBeltId);
		TestEqual(TEXT("In two bytes"), static_cast<int32>(Snapshot.State[FirstSlotAt + KindOffset + 1]), 0);

		FFactorySimulation Same(77, MakeCustom());
		TestTrue(TEXT("Loads into the same content"), Snapshot.Restore(Same, FFactorySimulation::Version));
		TestEqual(TEXT("The same state"), Same.Hash(), Sim.Hash());
		TestEqual(TEXT("Its belt is the same kind"), static_cast<int32>(Same.GetTile(X, Y).Building), SlowBelt);
		TestEqual(TEXT("Carrying the same item"), static_cast<uint32>(Same.GetTile(X, Y).Item), OreItem);

		FFactorySimulation Other(77);
		const uint64 OtherHash = Other.Hash();
		TestTrue(TEXT("Refused by other content"), !Snapshot.Restore(Other, FFactorySimulation::Version));
		TestEqual(TEXT("Which is left as it was"), Other.Hash(), OtherHash);

		FFactorySimulation Base(5);
		const FSnapshot BaseSnapshot = FSnapshot::Capture(Base, FFactorySimulation::Version);
		FFactorySimulation Custom(5, MakeCustom());
		TestTrue(TEXT("A base save is refused by custom content"), !BaseSnapshot.Restore(Custom, FFactorySimulation::Version));

		// The content is part of the hash: the same commands on other content do not agree
		FFactorySimulation Twin(5);
		TestTrue(TEXT("Other content, other hash"), Twin.Hash() != FFactorySimulation(5, MakeCustom()).Hash());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
