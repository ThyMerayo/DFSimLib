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
	constexpr int32 Mill = 9;
	constexpr int32 MillId = 12;

	// A kind of structure that is the machine in a row of the table
	FStructureDef KindOf(uint16 Id, int32 Row, bool bRequiresOre = false)
	{
		FStructureDef Def;
		Def.Id = Id;
		Def.Machine = static_cast<ParamRow>(Row);
		Def.bRequiresOre = bRequiresOre;
		return Def;
	}

	// A recipe that makes one item out of nothing
	FRecipe SourceRecipe(uint32 Out, uint8 Ticks)
	{
		FRecipe Recipe;
		Recipe.Ticks = Ticks;
		Recipe.NumOutputs = 1;
		Recipe.Outputs[0].Item = static_cast<ItemIndex>(Out);
		Recipe.Outputs[0].Amount = 1;
		return Recipe;
	}

	// A recipe that turns one item into one other
	FRecipe ConvertRecipe(uint32 In, uint32 Out, uint8 Ticks)
	{
		FRecipe Recipe = SourceRecipe(Out, Ticks);
		Recipe.NumInputs = 1;
		Recipe.Inputs[0].Item = static_cast<ItemIndex>(In);
		Recipe.Inputs[0].Amount = 1;
		return Recipe;
	}

	// A recipe with two inputs and two outputs: two ore and a plate make two plates and an ore
	FRecipe MillRecipe(uint8 Ticks)
	{
		FRecipe Recipe;
		Recipe.Ticks = Ticks;
		Recipe.NumInputs = 2;
		Recipe.Inputs[0].Item = static_cast<ItemIndex>(OreItem);
		Recipe.Inputs[0].Amount = 2;
		Recipe.Inputs[1].Item = static_cast<ItemIndex>(PlateItem);
		Recipe.Inputs[1].Amount = 1;
		Recipe.NumOutputs = 2;
		Recipe.Outputs[0].Item = static_cast<ItemIndex>(PlateItem);
		Recipe.Outputs[0].Amount = 2;
		Recipe.Outputs[1].Item = static_cast<ItemIndex>(OreItem);
		Recipe.Outputs[1].Amount = 1;
		return Recipe;
	}

	// A machine that works the recipe in a row, with a stack for each of its lines, and hands on every tick
	FMachineParams WorkerOf(int32 Row, uint8 Inputs, uint8 Outputs, uint8 InputLimit, uint8 OutputLimit)
	{
		FMachineParams Machine;
		Machine.InputSlots = Inputs;
		Machine.InputLimit = InputLimit;
		Machine.OutputSlots = Outputs;
		Machine.OutputLimit = OutputLimit;
		Machine.Recipe = static_cast<ParamRow>(Row);
		Machine.HandOnInterval = 1;
		return Machine;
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
	// index, a chest with two stacks, a pipe that holds up to five of anything, which is more than a stack does, and a mill that takes two ore and a plate and
	// makes two plates and an ore in three ticks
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
		const int32 DrillRecipe = Content.AddRecipe(SourceRecipe(OreItem, 2));
		const int32 CrushRecipe = Content.AddRecipe(ConvertRecipe(PlateItem, OreItem, 3));
		const int32 MillRow = Content.AddRecipe(MillRecipe(3));
		const int32 Drill = Content.AddMachine(WorkerOf(DrillRecipe, 0, 1, 0, 1));
		const int32 Crush = Content.AddMachine(WorkerOf(CrushRecipe, 1, 1, 2, 1));
		const int32 Big = Content.AddMachine(StoreMachine(4));
		const int32 Slow = Content.AddMachine(RelayMachine(4, 1));
		const int32 Pair = Content.AddMachine(StoreMachine(2));
		const int32 Wide = Content.AddMachine(RelayMachine(1, 5));
		const int32 Grinder = Content.AddMachine(WorkerOf(MillRow, 2, 2, 0, 0));

		(void)Content.AddKind(KindOf(1, Fast));
		(void)Content.AddKind(KindOf(2, Small));
		(void)Content.AddKind(KindOf(3, Drill, true));
		(void)Content.AddKind(KindOf(4, Crush));
		(void)Content.AddKind(KindOf(5, Big));
		(void)Content.AddKind(KindOf(SlowBeltId, Slow));
		(void)Content.AddKind(KindOf(PairChestId, Pair));
		(void)Content.AddKind(KindOf(9, Wide));
		(void)Content.AddKind(KindOf(MillId, Grinder));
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

	// The same with the recipe given as row 0, which the machine works if it names it
	FContent WithRecipe(const FRecipe& Recipe, const FMachineParams& Machine)
	{
		FContent Content;
		AddBaseItems(Content);
		(void)Content.AddRecipe(Recipe);
		(void)Content.AddMachine(Machine);
		(void)Content.AddKind(KindOf(1, 0));
		return Content;
	}

	// A machine that works: takes ore and makes plates in two ticks, as a furnace does (with the recipe of ConvertRecipe, for the items of the base content)
	FMachineParams FineWorker()
	{
		return WorkerOf(0, 1, 1, 0, 0);
	}

	FRecipe FineRecipe()
	{
		return ConvertRecipe(static_cast<uint32>(EItem::Ore), static_cast<uint32>(EItem::Plate), 2);
	}

	// A machine that makes ore out of nothing, as a miner does
	FMachineParams FineSource()
	{
		return WorkerOf(0, 0, 1, 0, 0);
	}

	FRecipe SourceOreRecipe()
	{
		return SourceRecipe(static_cast<uint32>(EItem::Ore), 2);
	}

	// Where the first slot of a save starts, and where the id of its kind and of its first stack are. Each id has a byte before it, the position of its pack among
	// the packs of the content.
	constexpr int32 FirstSlotAt = 4 + 8 + 8 + 24 + 8 + 4 + 4 + FFactorySimulation::TileCount + 8;
	constexpr int32 KindOffset = 13;
	constexpr int32 FirstStackOffset = 21;
} // namespace DFSim::Tests::ContentTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentTest, "DFSim.Factory.Content", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	// The base content is valid, and its kinds are those the enum names, at the indices the enum gives
	const FContent Base = FContent::MakeBase();
	TestEqual(TEXT("The base content is valid"), Base.Validate(), EContentError::None);
	TestEqual(TEXT("Five kinds"), Base.Num(), static_cast<int32>(EBuilding::Count) - 1);
	TestEqual(TEXT("Three items"), Base.NumItems(), static_cast<int32>(EItem::Count) - 1);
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
	TestEqual(TEXT("A miner and a furnace work the two recipes"), Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Furnace))).Recipe, 1);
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
		const FRecipe* Smelt = Base.GetRecipe(Furnace);
		const FRecipe* Mine = Base.GetRecipe(Miner);
		TestTrue(TEXT("A miner and a furnace have a recipe, a belt and a chest none"), Smelt != nullptr && Mine != nullptr && Base.GetRecipe(Belt) == nullptr && Base.GetRecipe(Chest) == nullptr);
		if (Smelt != nullptr && Mine != nullptr)
		{
			TestEqual(TEXT("A furnace takes an ore"), static_cast<uint32>(Smelt->Inputs[0].Item), static_cast<uint32>(EItem::Ore));
			TestEqual(TEXT("And only one"), static_cast<int32>(Smelt->NumInputs), 1);
			TestEqual(TEXT("Of amount one"), static_cast<int32>(Smelt->Inputs[0].Amount), 1);
			TestEqual(TEXT("And makes a plate"), static_cast<uint32>(Smelt->Outputs[0].Item), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("A miner takes nothing"), static_cast<int32>(Mine->NumInputs), 0);
			TestEqual(TEXT("And makes one kind of item"), static_cast<int32>(Mine->NumOutputs), 1);
			TestEqual(TEXT("In sixteen ticks"), static_cast<int32>(Mine->Ticks), 16);
			TestEqual(TEXT("The furnace's stacks are the lines"), static_cast<uint32>(Base.BoundItem(Furnace, 1)), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("A chest's take any item"), static_cast<uint32>(Base.BoundItem(Chest, 3)), 0u);
		}
		// An assembler takes two items into a stack each, in the order of the lines of its recipe, and makes a gear
		const FMachineParams& Assembler = Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Assembler)));
		const FRecipe* Gear = Base.GetRecipe(Assembler);
		TestTrue(TEXT("An assembler is neither a relay nor a store"), !Assembler.IsRelay() && !Assembler.IsStore());
		TestTrue(TEXT("And needs no ore under it"), !Base.GetDef(static_cast<uint32>(EBuilding::Assembler)).bRequiresOre);
		TestEqual(TEXT("Two input stacks"), static_cast<int32>(Assembler.InputSlots), 2);
		TestEqual(TEXT("And one output"), static_cast<int32>(Assembler.OutputSlots), 1);
		TestTrue(TEXT("It works a recipe"), Gear != nullptr);
		if (Gear != nullptr)
		{
			TestEqual(TEXT("Two inputs"), static_cast<int32>(Gear->NumInputs), 2);
			TestEqual(TEXT("An ore"), static_cast<uint32>(Gear->Inputs[0].Item), static_cast<uint32>(EItem::Ore));
			TestEqual(TEXT("Of amount one"), static_cast<int32>(Gear->Inputs[0].Amount), 1);
			TestEqual(TEXT("And plates"), static_cast<uint32>(Gear->Inputs[1].Item), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("Of amount two"), static_cast<int32>(Gear->Inputs[1].Amount), 2);
			TestEqual(TEXT("One output"), static_cast<int32>(Gear->NumOutputs), 1);
			TestEqual(TEXT("A gear"), static_cast<uint32>(Gear->Outputs[0].Item), static_cast<uint32>(EItem::Gear));
			TestEqual(TEXT("The second stack is the plates'"), static_cast<uint32>(Base.BoundItem(Assembler, 1)), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("The third is the gears'"), static_cast<uint32>(Base.BoundItem(Assembler, 2)), static_cast<uint32>(EItem::Gear));
		}
		TestEqual(TEXT("A belt's one stack holds one"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), Belt.InputLimit)), 1);
		TestEqual(TEXT("A chest's holds the stack size"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), Chest.InputLimit)), 100);
		TestEqual(TEXT("No limit goes past the stack size"), static_cast<int32>(Base.StackLimit(static_cast<ItemIndex>(EItem::Ore), 250)), 100);
	}

	// The hash is the same for the same table and changes with any parameter
	TestEqual(TEXT("Same table, same hash"), Base.Hash(), FContent::MakeBase().Hash());
	TestTrue(TEXT("Another interval, another hash"), WithMachine(RelayMachine(4, 1)).Hash() != WithMachine(RelayMachine(5, 1)).Hash());
	TestTrue(TEXT("Another number of stacks, another hash"), WithMachine(StoreMachine(10)).Hash() != WithMachine(StoreMachine(11)).Hash());
	{
		FRecipe Other = FineRecipe();
		Other.Ticks = 3;
		TestTrue(TEXT("Another batch time, another hash"), WithRecipe(FineRecipe(), FineWorker()).Hash() != WithRecipe(Other, FineWorker()).Hash());
		Other = FineRecipe();
		Other.Inputs[0].Amount = 2;
		TestTrue(TEXT("Another amount, another hash"), WithRecipe(FineRecipe(), FineWorker()).Hash() != WithRecipe(Other, FineWorker()).Hash());
	}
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
	TestEqual(TEXT("A worker"), WithRecipe(FineRecipe(), FineWorker()).Validate(), EContentError::None);
	TestEqual(TEXT("A source"), WithRecipe(SourceOreRecipe(), FineSource()).Validate(), EContentError::None);
	TestEqual(TEXT("A machine that holds nothing"), WithMachine(FMachineParams()).Validate(), EContentError::BadParameter);
	{
		FMachineParams Machine = StoreMachine(1);
		Machine.InputSlots = 0;
		Machine.InputLimit = 3; // a limit and no stacks
		Machine.OutputSlots = 1;
		TestEqual(TEXT("An input limit with no input stacks"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = StoreMachine(1);
		Machine.OutputLimit = 3; // a limit and no stacks
		TestEqual(TEXT("An output limit with no output stacks"), WithMachine(Machine).Validate(), EContentError::BadParameter);
		Machine = StoreMachine(1);
		Machine.OutputSlots = 1; // output stacks, but no recipe to put anything in them
		TestEqual(TEXT("Output stacks of a machine that works no recipe"), WithMachine(Machine).Validate(), EContentError::BadParameter);
	}

	// What a recipe must be to be accepted, and what a machine that works one
	{
		FMachineParams Machine = FineWorker();
		Machine.HandOnInterval = 0;
		TestEqual(TEXT("A worker that never hands on is fine, it just fills up"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::None);
		Machine = FineWorker();
		Machine.Recipe = 1; // there is one recipe, row 0
		TestEqual(TEXT("A recipe row that is not there"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine.Recipe = -2;
		TestEqual(TEXT("A negative row that is not the none"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine = FineWorker();
		Machine.Recipe = -1; // the stacks are there, and no recipe to give them lines
		TestEqual(TEXT("Output stacks and no recipe"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadParameter);

		FRecipe Recipe = FineRecipe();
		Recipe.Ticks = 1;
		TestEqual(TEXT("A batch of one tick, which progress cannot count"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.NumOutputs = 0;
		TestEqual(TEXT("A recipe that makes nothing"), WithRecipe(Recipe, WorkerOf(0, 1, 0, 0, 0)).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.Outputs[0].Item = 0;
		TestEqual(TEXT("A recipe that makes no item in particular"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.Inputs[0].Item = 0;
		TestEqual(TEXT("A recipe that takes no item in particular"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.Outputs[0].Item = 3;
		TestEqual(TEXT("A recipe that makes an item that does not exist"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.Inputs[0].Item = 3;
		TestEqual(TEXT("A recipe that takes an item that does not exist"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.Outputs[0].Amount = 0;
		TestEqual(TEXT("A line of none"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.NumInputs = MaxRecipeItems + 1;
		TestEqual(TEXT("More lines than there is room for"), WithRecipe(Recipe, WorkerOf(0, MaxRecipeItems + 1, 1, 0, 0)).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.NumInputs = 2;
		Recipe.Inputs[1] = Recipe.Inputs[0];
		TestEqual(TEXT("The same item twice among the inputs"), WithRecipe(Recipe, WorkerOf(0, 2, 1, 0, 0)).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
		Recipe.NumOutputs = 2;
		Recipe.Outputs[1] = Recipe.Outputs[0];
		TestEqual(TEXT("The same item twice among the outputs"), WithRecipe(Recipe, WorkerOf(0, 1, 2, 0, 0)).Validate(), EContentError::BadRecipe);

		TestEqual(TEXT("A recipe of several lines"), WithRecipe(MillRecipe(3), WorkerOf(0, 2, 2, 0, 0)).Validate(), EContentError::None);
		TestEqual(TEXT("With one stack too few for the inputs"), WithRecipe(MillRecipe(3), WorkerOf(0, 1, 2, 0, 0)).Validate(), EContentError::BadParameter);
		TestEqual(TEXT("Or too many"), WithRecipe(MillRecipe(3), WorkerOf(0, 3, 2, 0, 0)).Validate(), EContentError::BadParameter);
		TestEqual(TEXT("Or for the outputs"), WithRecipe(MillRecipe(3), WorkerOf(0, 2, 1, 0, 0)).Validate(), EContentError::BadParameter);
		TestEqual(TEXT("A machine with no stacks for a recipe that takes"), WithRecipe(FineRecipe(), WorkerOf(0, 0, 1, 0, 0)).Validate(), EContentError::BadParameter);
		TestEqual(TEXT("An input limit under the amount, so that the batch could never start"), WithRecipe(MillRecipe(3), WorkerOf(0, 2, 2, 1, 0)).Validate(), EContentError::BadParameter);
		TestEqual(TEXT("An output limit under the amount, so that it could never finish"), WithRecipe(MillRecipe(3), WorkerOf(0, 2, 2, 0, 1)).Validate(), EContentError::BadParameter);
		Recipe = FineRecipe();
		Recipe.Inputs[0].Amount = 101; // more than a stack of the base items holds
		TestEqual(TEXT("An amount more than a stack of the item holds"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadParameter);
	}

	// The runtime index is the position, and the id is what the table says
	const FContent Custom = MakeCustom();
	TestEqual(TEXT("Nine kinds"), Custom.Num(), Mill);
	TestEqual(TEXT("Two items, with ids that are not their indices"), Custom.NumItems(), 2);
	TestEqual(TEXT("Ore has the index 1"), Custom.FindItemById(OreId), OreItem);
	TestEqual(TEXT("Plates the index 2"), Custom.FindItemById(PlateId), PlateItem);
	TestEqual(TEXT("Id 1 is no item"), Custom.FindItemById(1), 0u);
	TestEqual(TEXT("Ore stacks to two"), static_cast<int32>(Custom.GetItem(OreItem).StackSize), 2);
	TestEqual(TEXT("Plates to three"), static_cast<int32>(Custom.GetItem(PlateItem).StackSize), 3);
	TestEqual(TEXT("The most stacks is four, the big chest's and the mill's"), Custom.MaxStacks(), 4);
	TestEqual(TEXT("The slow belt has the index 6"), Custom.FindById(SlowBeltId), static_cast<uint32>(SlowBelt));
	TestEqual(TEXT("And the id 7"), static_cast<int32>(Custom.GetDef(SlowBelt).Id), SlowBeltId);
	TestEqual(TEXT("Id 6 is nothing"), Custom.FindById(6), 0u);
	TestEqual(TEXT("A limit beyond the stack size is the stack size"), static_cast<int32>(Custom.StackLimit(static_cast<ItemIndex>(OreItem), 5)), 2);
	TestEqual(TEXT("Under it, the limit"), static_cast<int32>(Custom.StackLimit(static_cast<ItemIndex>(PlateItem), 2)), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentRunTest, "DFSim.Factory.ContentRun", DFSIM_CONTENT_TEST_FLAGS)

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
		TestEqual(TEXT("One batch made"), Sim.GetProduced(), 1u);
		TestEqual(TEXT("It came out as ore"), Sim.GetStored(X + 2, Y, OreItem), 1u);
		TestEqual(TEXT("And not as plates"), Sim.GetStored(X + 2, Y, PlateItem), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		TestTrue(TEXT("Ore on the belt"), Sim.Inject(X, Y, OreItem));
		StepTicks(Sim, 6);
		TestEqual(TEXT("Not taken by the crusher"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(OreItem));
		TestEqual(TEXT("Which holds nothing"), Sim.GetTile(X + 1, Y).Input, 0u);
	}

	// A machine with a recipe of several lines takes each item into the stack of its line, waits for all of them, and makes all its outputs at once
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 3, X, Y));
		TestEqual(TEXT("A mill"), Sim.Apply(PlaceKind(X + 1, Y, Mill)), EFactoryResult::Done);
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 2, Y, BigChest)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 2; ++Round)
		{
			TestTrue(TEXT("An ore on the belt"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("The two ore are in the mill"), Sim.GetTile(X + 1, Y).Input, 2u);
		TestEqual(TEXT("But it waits for the plate"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 0);
		TestTrue(TEXT("A plate on the belt"), Sim.Inject(X, Y, PlateItem));
		StepTicks(Sim, 1);
		TestEqual(TEXT("A batch has started and taken its inputs"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 1);
		TestEqual(TEXT("Nothing left of them"), Sim.GetTile(X + 1, Y).Input, 0u);
		StepTicks(Sim, 1);
		TestEqual(TEXT("Nothing made yet"), Sim.GetTile(X + 1, Y).Output, 0u);
		StepTicks(Sim, 1);
		TestEqual(TEXT("Three items made in all, two plates and an ore"), Sim.GetTile(X + 1, Y).Output, 3u);
		TestEqual(TEXT("Counted as three"), Sim.GetProduced(), 3u);
		TestEqual(TEXT("Two plates"), Sim.GetStored(X + 1, Y, PlateItem), 2u);
		TestEqual(TEXT("And an ore"), Sim.GetStored(X + 1, Y, OreItem), 1u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
		StepTicks(Sim, 3);
		TestEqual(TEXT("The chest has them one by one: plates"), Sim.GetStored(X + 2, Y, PlateItem), 2u);
		TestEqual(TEXT("And the ore"), Sim.GetStored(X + 2, Y, OreItem), 1u);
		TestEqual(TEXT("Nothing left in the mill"), Sim.GetTile(X + 1, Y).Stored, 0u);
		TestEqual(TEXT("Incremental hash after handing on"), Sim.Hash(), Sim.HashFromScratch());
	}

	// With no room for all its outputs a machine does not start a batch, and keeps what it was given
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A mill"), Sim.Apply(PlaceKind(X + 1, Y, Mill)), EFactoryResult::Done);
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		for (int32 Batch = 0; Batch < 2; ++Batch)
		{
			TestTrue(TEXT("An ore"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
			TestTrue(TEXT("Another"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
			TestTrue(TEXT("A plate"), Sim.Inject(X, Y, PlateItem));
			StepTicks(Sim, 6);
		}
		TestEqual(TEXT("Only the first was made: its plates fill the stack"), Sim.GetProduced(), 3u);
		TestEqual(TEXT("The second batch's inputs wait"), Sim.GetTile(X + 1, Y).Input, 3u);
		TestEqual(TEXT("Idle"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 0);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	// Each stack of a recipe's line holds that line's item only, in a save too
	{
		FFactorySimulation Sim(5, MakeCustom());
		TestEqual(TEXT("A mill"), Sim.Apply(PlaceKind(0, 0, Mill)), EFactoryResult::Done);
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);
		const int32 Stack0 = FirstSlotAt + FirstStackOffset;

		TArray<uint8> Fine = Snapshot.State;
		Fine[Stack0] = static_cast<uint8>(OreId); // the first input stack is the ore's
		Fine[Stack0 + 2] = 1;
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Fine);
			TestTrue(TEXT("An ore in the ore's stack"), Victim.Load(Reader));
		}
		TArray<uint8> Wrong = Snapshot.State;
		Wrong[Stack0] = static_cast<uint8>(PlateId);
		Wrong[Stack0 + 2] = 1;
		{
			FFactorySimulation Victim(77, MakeCustom());
			const uint64 Before = Victim.Hash();
			FByteReader Reader(Wrong);
			TestFalse(TEXT("A plate in the ore's stack is refused"), Victim.Load(Reader));
			TestEqual(TEXT("And leaves the simulation as it was"), Victim.Hash(), Before);
		}
		TArray<uint8> Over = Fine;
		Over[Stack0 + 2] = 3; // an ore stacks to two
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Over);
			TestFalse(TEXT("More than the stack size is refused"), Victim.Load(Reader));
		}
	}

	// A placement of a kind the content does not have is refused
	{
		FFactorySimulation Sim(1, MakeCustom());
		TestEqual(TEXT("Not index 0"), Sim.Apply(PlaceKind(0, 0, 0)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not one past the end"), Sim.Apply(PlaceKind(0, 0, Mill + 1)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not the id of the last"), Sim.Apply(PlaceKind(0, 0, MillId)), EFactoryResult::BadBuilding);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentPacksTest, "DFSim.Factory.ContentPacks", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentPacksTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	constexpr PackId Mod = 0x1234567890abcdefull;
	constexpr PackId Other = 0x1234567890abcdf0ull;

	// The base game's ids and a mod's, with the same numbers in both: one item and one kind each
	const auto Make = [](PackId ModPack, bool bModFirst) {
		FContent Content;
		FItemDef BaseOre;
		BaseOre.Id = 1;
		BaseOre.StackSize = 5;
		FItemDef ModOre = BaseOre;
		ModOre.Pack = ModPack;
		ModOre.StackSize = 7;
		const int32 Machine = Content.AddMachine(RelayMachine(1, 1));
		FStructureDef BaseBelt = KindOf(1, Machine);
		FStructureDef ModBelt = KindOf(1, Machine);
		ModBelt.Pack = ModPack;
		if (bModFirst)
		{
			(void)Content.AddItem(ModOre);
			(void)Content.AddItem(BaseOre);
			(void)Content.AddKind(ModBelt);
			(void)Content.AddKind(BaseBelt);
		}
		else
		{
			(void)Content.AddItem(BaseOre);
			(void)Content.AddItem(ModOre);
			(void)Content.AddKind(BaseBelt);
			(void)Content.AddKind(ModBelt);
		}
		return Content;
	};

	const FContent Both = Make(Mod, false);
	TestEqual(TEXT("Two packs with the same numbers are a valid table"), Both.Validate(), EContentError::None);
	TestEqual(TEXT("The base game's belt is the first kind"), Both.FindById(0, 1), 1u);
	TestEqual(TEXT("The mod's is the second"), Both.FindById(Mod, 1), 2u);
	TestEqual(TEXT("Without a pack it is the base game's"), Both.FindById(1), 1u);
	TestEqual(TEXT("Nothing of another pack"), Both.FindById(Other, 1), 0u);
	TestEqual(TEXT("A number the mod does not have"), Both.FindById(Mod, 2), 0u);
	TestEqual(TEXT("Items too"), Both.FindItemById(Mod, 1), 2u);
	TestEqual(TEXT("And the base game's"), Both.FindItemById(1), 1u);
	TestEqual(TEXT("Two packs"), Both.Packs().Num(), 2);
	TestEqual(TEXT("The base game first"), Both.Packs()[0], static_cast<PackId>(0));
	TestEqual(TEXT("Then the mod"), Both.Packs()[1], Mod);

	TestEqual(TEXT("Rows in the wrong order of packs are refused"), Make(Mod, true).Validate(), EContentError::BadItem);
	{
		FContent Twice = Make(Mod, false);
		FItemDef Again;
		Again.Pack = Mod;
		Again.Id = 1;
		(void)Twice.AddItem(Again);
		TestEqual(TEXT("The same id twice in a pack is refused"), Twice.Validate(), EContentError::BadItem);
	}
	TestTrue(TEXT("Another pack id, another hash"), Both.Hash() != Make(Other, false).Hash());
	TestTrue(TEXT("The pack is in the hash, and not only the number"), Both.Hash() != FContent::MakeBase().Hash());

	// A save names a pack by its position, and loads into the same content only
	{
		FFactorySimulation Sim(5, Make(Mod, false));
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("The base game's belt"), Sim.Apply(PlaceKind(X, Y, 1)), EFactoryResult::Done);
		TestEqual(TEXT("The mod's belt"), Sim.Apply(PlaceKind(X + 1, Y, 2)), EFactoryResult::Done);
		StepTicks(Sim, 5);
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);

		FFactorySimulation Same(77, Make(Mod, false));
		TestTrue(TEXT("Loads into the same content"), Snapshot.Restore(Same, FFactorySimulation::Version));
		TestEqual(TEXT("The same state"), Same.Hash(), Sim.Hash());
		TestEqual(TEXT("The base game's belt is still it"), static_cast<int32>(Same.GetTile(X, Y).Building), 1);
		TestEqual(TEXT("And the mod's"), static_cast<int32>(Same.GetTile(X + 1, Y).Building), 2);

		FFactorySimulation Changed(77, Make(Other, false));
		TestTrue(TEXT("Refused by the same numbers under another pack id"), !Snapshot.Restore(Changed, FFactorySimulation::Version));

		// A pack position the content does not have is refused
		TArray<uint8> Bad = Snapshot.State;
		const int32 PackByte = FirstSlotAt + KindOffset - 1;
		Bad[PackByte] = 9;
		FByteReader Reader(Bad);
		FFactorySimulation Victim(77, Make(Mod, false));
		TestFalse(TEXT("Position 9 is no pack"), Victim.Load(Reader));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
