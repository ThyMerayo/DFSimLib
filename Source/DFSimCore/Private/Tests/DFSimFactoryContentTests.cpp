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
	constexpr int32 Foundry = 10;
	constexpr int32 FoundryId = 13;

	// The runtime indices and the ids of the recipes of MakeCustom, in the order they are added: the drill's, the crusher's, the mill's, and the two the
	// foundry chooses between, one with a line on each side and one with two
	constexpr RecipeIndex DrillWork = 1;
	constexpr RecipeIndex CrushWork = 2;
	constexpr RecipeIndex MillWork = 3;
	constexpr RecipeIndex SmeltChoice = 4;
	constexpr RecipeIndex MillChoice = 5;
	constexpr RecipeId SmeltChoiceId = 10;
	constexpr RecipeId MillChoiceId = 11;

	// A kind of structure that is the machine in a row of the table
	FStructureDef KindOf(uint16 Id, int32 Row, bool bRequiresOre = false)
	{
		FStructureDef Def;
		Def.Id = Id;
		Def.Machine = static_cast<ParamRow>(Row);
		Def.bRequiresOre = bRequiresOre;
		return Def;
	}

	// A recipe that makes one item out of nothing; the recipes made here have the id 1, which is all a table of one recipe needs
	FRecipe SourceRecipe(uint32 Out, uint8 Ticks)
	{
		FRecipe Recipe;
		Recipe.Id = 1;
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
		Recipe.Id = 1;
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

	// A recipe with another id
	FRecipe WithId(FRecipe Recipe, RecipeId Id)
	{
		Recipe.Id = Id;
		return Recipe;
	}

	// A machine that works the recipes from a row on, one by default, with as many stacks as the one with the most lines needs, and hands on every tick
	FMachineParams WorkerOf(int32 Row, uint8 Inputs, uint8 Outputs, uint8 InputLimit, uint8 OutputLimit, uint8 NumRecipes = 1)
	{
		FMachineParams Machine;
		Machine.InputSlots = Inputs;
		Machine.InputLimit = InputLimit;
		Machine.OutputSlots = Outputs;
		Machine.OutputLimit = OutputLimit;
		Machine.FirstRecipe = static_cast<ParamRow>(Row);
		Machine.NumRecipes = NumRecipes;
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
	// index, a chest with two stacks, a pipe that holds up to five of anything, which is more than a stack does, a mill that takes two ore and a plate and
	// makes two plates and an ore in three ticks, and a foundry that works one of two recipes: an ore into a plate in two ticks, or what the mill does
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
		const int32 DrillRecipe = Content.AddRecipe(WithId(SourceRecipe(OreItem, 2), 4));
		const int32 CrushRecipe = Content.AddRecipe(WithId(ConvertRecipe(PlateItem, OreItem, 3), 6));
		const int32 MillRow = Content.AddRecipe(WithId(MillRecipe(3), 9));
		const int32 FoundryRow = Content.AddRecipe(WithId(ConvertRecipe(OreItem, PlateItem, 2), SmeltChoiceId));
		(void)Content.AddRecipe(WithId(MillRecipe(3), MillChoiceId));
		const int32 Drill = Content.AddMachine(WorkerOf(DrillRecipe, 0, 1, 0, 1));
		const int32 Crush = Content.AddMachine(WorkerOf(CrushRecipe, 1, 1, 2, 1));
		const int32 Big = Content.AddMachine(StoreMachine(4));
		const int32 Slow = Content.AddMachine(RelayMachine(4, 1));
		const int32 Pair = Content.AddMachine(StoreMachine(2));
		const int32 Wide = Content.AddMachine(RelayMachine(1, 5));
		const int32 Grinder = Content.AddMachine(WorkerOf(MillRow, 2, 2, 0, 0));
		const int32 Caster = Content.AddMachine(WorkerOf(FoundryRow, 2, 2, 0, 0, 2));

		(void)Content.AddKind(KindOf(1, Fast));
		(void)Content.AddKind(KindOf(2, Small));
		(void)Content.AddKind(KindOf(3, Drill, true));
		(void)Content.AddKind(KindOf(4, Crush));
		(void)Content.AddKind(KindOf(5, Big));
		(void)Content.AddKind(KindOf(SlowBeltId, Slow));
		(void)Content.AddKind(KindOf(PairChestId, Pair));
		(void)Content.AddKind(KindOf(9, Wide));
		(void)Content.AddKind(KindOf(MillId, Grinder));
		(void)Content.AddKind(KindOf(FoundryId, Caster));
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

	FCommand SetRecipeOf(int32 X, int32 Y, int32 Recipe)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::SetRecipe);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Recipe;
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

	// Where the first slot of a save starts, and where its kind and its first stack are
	constexpr int32 FirstSlotAt = 4 + 8 + 8 + 24 + 8 + 4 + 4 + FFactorySimulation::TileCount;
	constexpr int32 KindOffset = 12;
	constexpr int32 FirstStackOffset = 17;

	// In a save made with the content of MakeCustom, which has room for four stacks of four bytes in a slot: where the recipe of a slot is, after them and the
	// batch
	constexpr int32 RecipeOffset = FirstStackOffset + 4 * 4 + 1;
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
	TestEqual(TEXT("Two recipes"), Base.NumRecipes(), static_cast<int32>(ERecipe::Count) - 1);
	for (uint32 Recipe = 1; Recipe < static_cast<uint32>(ERecipe::Count); ++Recipe)
	{
		TestTrue(TEXT("Is a recipe"), Base.IsRecipe(Recipe));
		TestEqual(TEXT("Its id is its index"), static_cast<uint32>(Base.GetRecipe(static_cast<RecipeIndex>(Recipe)).Id), Recipe);
		TestEqual(TEXT("Found by id"), Base.FindRecipeById(Recipe), Recipe);
	}
	TestTrue(TEXT("0 is not a recipe"), !Base.IsRecipe(0) && Base.FindRecipe(0) == nullptr);
	TestTrue(TEXT("Nor one past the end"), !Base.IsRecipe(static_cast<uint32>(ERecipe::Count)));
	TestEqual(TEXT("No recipe has id 0"), Base.FindRecipeById(0), 0u);
	TestEqual(TEXT("A miner works the first recipe"), static_cast<uint32>(FContent::FirstRecipeOf(Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Miner))))), static_cast<uint32>(ERecipe::MineOre));
	TestEqual(TEXT("A furnace the second"), static_cast<uint32>(FContent::FirstRecipeOf(Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Furnace))))), static_cast<uint32>(ERecipe::SmeltPlate));
	TestEqual(TEXT("A belt none"), static_cast<uint32>(FContent::FirstRecipeOf(Base.GetMachine(Base.GetDef(static_cast<uint32>(EBuilding::Belt))))), 0u);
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
		const RecipeIndex Smelting = FContent::FirstRecipeOf(Furnace);
		const FRecipe* Smelt = Base.FindRecipe(Smelting);
		const FRecipe* Mine = Base.FindRecipe(FContent::FirstRecipeOf(Miner));
		TestTrue(TEXT("A miner and a furnace have a recipe, a belt and a chest none"), Smelt != nullptr && Mine != nullptr && Belt.NumRecipes == 0 && Chest.NumRecipes == 0);
		TestTrue(TEXT("Each can work its own and no other"), FContent::CanWork(Furnace, Smelting) && !FContent::CanWork(Furnace, static_cast<uint32>(ERecipe::MineOre)) && !FContent::CanWork(Furnace, 0) && !FContent::CanWork(Chest, Smelting));
		if (Smelt != nullptr && Mine != nullptr)
		{
			TestEqual(TEXT("A furnace takes an ore"), static_cast<uint32>(Smelt->Inputs[0].Item), static_cast<uint32>(EItem::Ore));
			TestEqual(TEXT("And only one"), static_cast<int32>(Smelt->NumInputs), 1);
			TestEqual(TEXT("Of amount one"), static_cast<int32>(Smelt->Inputs[0].Amount), 1);
			TestEqual(TEXT("And makes a plate"), static_cast<uint32>(Smelt->Outputs[0].Item), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("A miner takes nothing"), static_cast<int32>(Mine->NumInputs), 0);
			TestEqual(TEXT("And makes one kind of item"), static_cast<int32>(Mine->NumOutputs), 1);
			TestEqual(TEXT("In sixteen ticks"), static_cast<int32>(Mine->Ticks), 16);
			TestEqual(TEXT("The furnace's stacks are the lines"), static_cast<uint32>(Base.BoundItem(Furnace, Smelting, 1)), static_cast<uint32>(EItem::Plate));
			TestEqual(TEXT("A chest's take any item"), static_cast<uint32>(Base.BoundItem(Chest, 0, 3)), 0u);
			TestTrue(TEXT("Every stack of the furnace is in use"), Base.IsStackUsed(Furnace, Smelting, 0) && Base.IsStackUsed(Furnace, Smelting, 1));
			TestTrue(TEXT("A chest's eight are, and no more"), Base.IsStackUsed(Chest, 0, 7) && !Base.IsStackUsed(Chest, 0, 8));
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
		Other = FineRecipe();
		Other.Id = 2;
		TestTrue(TEXT("Another recipe id, another hash"), WithRecipe(FineRecipe(), FineWorker()).Hash() != WithRecipe(Other, FineWorker()).Hash());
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
		Machine.FirstRecipe = 1; // there is one recipe, row 0
		TestEqual(TEXT("A recipe row that is not there"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine.FirstRecipe = -2;
		TestEqual(TEXT("A negative row that is not the none"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine = FineWorker();
		Machine.FirstRecipe = -1; // recipes to work and no row to start at
		TestEqual(TEXT("Recipes and no first row"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine = FineWorker();
		Machine.NumRecipes = 2; // there is one recipe
		TestEqual(TEXT("A set that goes past the table"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine = FineWorker();
		Machine.FirstRecipe = 0;
		Machine.NumRecipes = 0; // a first row, and no recipes to work
		TestEqual(TEXT("A first row and no recipes"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadReference);
		Machine = FineWorker();
		Machine.FirstRecipe = -1;
		Machine.NumRecipes = 0; // the stacks are there, and no recipe to give them lines
		TestEqual(TEXT("Output stacks and no recipe"), WithRecipe(FineRecipe(), Machine).Validate(), EContentError::BadParameter);

		FRecipe Recipe = FineRecipe();
		Recipe.Id = 0;
		TestEqual(TEXT("A recipe with id 0"), WithRecipe(Recipe, FineWorker()).Validate(), EContentError::BadRecipe);
		Recipe = FineRecipe();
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

	// Ids of recipes are not zero and ascend, as those of items do
	{
		FContent Content = WithRecipe(FineRecipe(), FineWorker());
		(void)Content.AddRecipe(WithId(FineRecipe(), 1));
		TestEqual(TEXT("The same recipe id twice"), Content.Validate(), EContentError::BadRecipe);
		FContent Down = WithRecipe(WithId(FineRecipe(), 5), FineWorker());
		(void)Down.AddRecipe(WithId(FineRecipe(), 4));
		TestEqual(TEXT("Recipe ids that go down"), Down.Validate(), EContentError::BadRecipe);
		FContent Up = WithRecipe(WithId(FineRecipe(), 4), FineWorker());
		(void)Up.AddRecipe(WithId(FineRecipe(), 5));
		TestEqual(TEXT("Recipe ids that go up"), Up.Validate(), EContentError::None);
	}

	// A machine that works one of several recipes has as many stacks as the one with the most lines, and each holds the amount of its line in all of them
	{
		FContent Set = WithRecipe(WithId(FineRecipe(), 1), WorkerOf(0, 2, 2, 0, 0, 2));
		(void)Set.AddRecipe(WithId(MillRecipe(3), 2));
		TestEqual(TEXT("A set of a recipe with a line on each side and one with two"), Set.Validate(), EContentError::None);
		FContent Few = WithRecipe(WithId(FineRecipe(), 1), WorkerOf(0, 1, 2, 0, 0, 2));
		(void)Few.AddRecipe(WithId(MillRecipe(3), 2));
		TestEqual(TEXT("The machine of the set with an input stack too few"), Few.Validate(), EContentError::BadParameter);
		FContent Many = WithRecipe(WithId(FineRecipe(), 1), WorkerOf(0, 2, 3, 0, 0, 2));
		(void)Many.AddRecipe(WithId(MillRecipe(3), 2));
		TestEqual(TEXT("Or an output stack too many, which no recipe could use"), Many.Validate(), EContentError::BadParameter);
		FContent Tight = WithRecipe(WithId(FineRecipe(), 1), WorkerOf(0, 2, 2, 1, 0, 2));
		(void)Tight.AddRecipe(WithId(MillRecipe(3), 2));
		TestEqual(TEXT("A limit under the amount of a line of the second recipe"), Tight.Validate(), EContentError::BadParameter);
	}

	// The runtime index is the position, and the id is what the table says
	const FContent Custom = MakeCustom();
	TestEqual(TEXT("Ten kinds"), Custom.Num(), Foundry);
	TestEqual(TEXT("Five recipes, with ids that are not their indices"), Custom.NumRecipes(), 5);
	TestEqual(TEXT("The foundry's first has the index 4"), Custom.FindRecipeById(SmeltChoiceId), static_cast<uint32>(SmeltChoice));
	TestEqual(TEXT("The second the index 5"), Custom.FindRecipeById(MillChoiceId), static_cast<uint32>(MillChoice));
	TestEqual(TEXT("Id 5 is nothing"), Custom.FindRecipeById(5), 0u);
	TestEqual(TEXT("A foundry starts with its first"), static_cast<uint32>(FContent::FirstRecipeOf(Custom.GetMachine(Custom.GetDef(Foundry)))), static_cast<uint32>(SmeltChoice));
	{
		const FMachineParams& Caster = Custom.GetMachine(Custom.GetDef(Foundry));
		TestTrue(TEXT("It can work both and no other"), FContent::CanWork(Caster, SmeltChoice) && FContent::CanWork(Caster, MillChoice) && !FContent::CanWork(Caster, MillWork) && !FContent::CanWork(Caster, 6));
		TestTrue(TEXT("With the first only its first stacks are in use"), Custom.IsStackUsed(Caster, SmeltChoice, 0) && !Custom.IsStackUsed(Caster, SmeltChoice, 1) && Custom.IsStackUsed(Caster, SmeltChoice, 2) && !Custom.IsStackUsed(Caster, SmeltChoice, 3));
		TestTrue(TEXT("With the second all four"), Custom.IsStackUsed(Caster, MillChoice, 1) && Custom.IsStackUsed(Caster, MillChoice, 3));
		TestEqual(TEXT("The first's output stack is the plate's"), static_cast<uint32>(Custom.BoundItem(Caster, SmeltChoice, 2)), PlateItem);
		TestEqual(TEXT("The second's last output stack is the ore's"), static_cast<uint32>(Custom.BoundItem(Caster, MillChoice, 3)), OreItem);
	}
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

	// A machine with recipes to choose from starts with its first, takes what that recipe takes only, and works another when told to
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 3, X, Y));
		TestEqual(TEXT("A foundry"), Sim.Apply(PlaceKind(X + 1, Y, Foundry)), EFactoryResult::Done);
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 2, Y, BigChest)), EFactoryResult::Done);
		TestEqual(TEXT("It works its first recipe"), static_cast<uint32>(Sim.GetTile(X + 1, Y).Recipe), static_cast<uint32>(SmeltChoice));
		TestEqual(TEXT("A belt and a chest work none"), static_cast<uint32>(Sim.GetTile(X, Y).Recipe) + static_cast<uint32>(Sim.GetTile(X + 2, Y).Recipe), 0u);

		// The first recipe takes an ore and makes a plate in two ticks, and the second stack of inputs is not its own: a plate on the belt stays there
		TestTrue(TEXT("A plate on the belt"), Sim.Inject(X, Y, PlateItem));
		StepTicks(Sim, 4);
		TestEqual(TEXT("Not taken, for no recipe line is for it"), Sim.GetTile(X + 1, Y).Input, 0u);
		TestEqual(TEXT("It is still on the belt"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(PlateItem));
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		// Its recipe changes: the plate is taken now, as the second recipe takes one
		TestEqual(TEXT("Told to work the second"), Sim.Apply(SetRecipeOf(X + 1, Y, MillChoice)), EFactoryResult::Done);
		TestEqual(TEXT("It does"), static_cast<uint32>(Sim.GetTile(X + 1, Y).Recipe), static_cast<uint32>(MillChoice));
		TestEqual(TEXT("Incremental hash after the change"), Sim.Hash(), Sim.HashFromScratch());
		StepTicks(Sim, 1);
		TestEqual(TEXT("The plate is taken into the second stack"), Sim.GetTile(X + 1, Y).Input, 1u);
		TestEqual(TEXT("And no batch starts without the ore"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 0);
		for (int32 Round = 0; Round < 2; ++Round)
		{
			TestTrue(TEXT("An ore"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		StepTicks(Sim, 3);
		TestEqual(TEXT("The second recipe made its three items"), Sim.GetProduced(), 3u);
		TestEqual(TEXT("Counted as it counts them"), Sim.GetTile(X + 1, Y).Output + Sim.GetStored(X + 2, Y, PlateItem) + Sim.GetStored(X + 2, Y, OreItem), 3u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	// Changing the recipe drops what the machine held and the batch it was on; telling it the recipe it works does nothing
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A foundry"), Sim.Apply(PlaceKind(X + 1, Y, Foundry)), EFactoryResult::Done);
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 2; ++Round)
		{
			TestTrue(TEXT("An ore"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("A batch under way"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 1);
		TestEqual(TEXT("After one that made a plate, which stays: nothing takes it"), Sim.GetTile(X + 1, Y).Output, 1u);
		const uint64 Before = Sim.Hash();

		TestEqual(TEXT("Told to work what it works"), Sim.Apply(SetRecipeOf(X + 1, Y, SmeltChoice)), EFactoryResult::Done);
		TestEqual(TEXT("Changes nothing"), Sim.Hash(), Before);
		TestEqual(TEXT("The batch goes on"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 1);

		TestEqual(TEXT("Told to work the other"), Sim.Apply(SetRecipeOf(X + 1, Y, MillChoice)), EFactoryResult::Done);
		TestEqual(TEXT("The batch is gone"), static_cast<int32>(Sim.GetTile(X + 1, Y).Progress), 0);
		TestEqual(TEXT("And what it held"), Sim.GetTile(X + 1, Y).Stored, 0u);
		TestEqual(TEXT("What was made before stays counted"), Sim.GetProduced(), 1u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
		TestEqual(TEXT("Told to go back"), Sim.Apply(SetRecipeOf(X + 1, Y, SmeltChoice)), EFactoryResult::Done);
		TestEqual(TEXT("Back on the first"), static_cast<uint32>(Sim.GetTile(X + 1, Y).Recipe), static_cast<uint32>(SmeltChoice));
		TestEqual(TEXT("Told to work the second again"), Sim.Apply(SetRecipeOf(X + 1, Y, MillChoice)), EFactoryResult::Done);
		FCommand Remove;
		Remove.Type = static_cast<uint16>(EFactoryCommand::Remove);
		Remove.Args[0] = X + 1;
		Remove.Args[1] = Y;
		TestEqual(TEXT("Taken down"), Sim.Apply(Remove), EFactoryResult::Done);
		TestEqual(TEXT("A foundry in its slot"), Sim.Apply(PlaceKind(X + 1, Y, Foundry)), EFactoryResult::Done);
		TestEqual(TEXT("Taking one down and building another gives the first recipe again"), static_cast<uint32>(Sim.GetTile(X + 1, Y).Recipe), static_cast<uint32>(SmeltChoice));
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	// A recipe a machine cannot work, or no machine to work it, is refused and changes nothing
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 4, X, Y));
		TestEqual(TEXT("A foundry"), Sim.Apply(PlaceKind(X, Y, Foundry)), EFactoryResult::Done);
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X + 1, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 2, Y, BigChest)), EFactoryResult::Done);
		TestEqual(TEXT("A mill"), Sim.Apply(PlaceKind(X + 3, Y, Mill)), EFactoryResult::Done);
		const uint64 Before = Sim.Hash();
		const uint32 RefusedBefore = Sim.GetRefused();
		TestEqual(TEXT("Not none"), Sim.Apply(SetRecipeOf(X, Y, 0)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Not another machine's"), Sim.Apply(SetRecipeOf(X, Y, MillWork)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Not one past the end"), Sim.Apply(SetRecipeOf(X, Y, 6)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Not a negative"), Sim.Apply(SetRecipeOf(X, Y, -1)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Not an id that is not its index"), Sim.Apply(SetRecipeOf(X, Y, MillChoiceId)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("A belt works none"), Sim.Apply(SetRecipeOf(X + 1, Y, SmeltChoice)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Nor does a chest"), Sim.Apply(SetRecipeOf(X + 2, Y, SmeltChoice)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("A mill works its one only"), Sim.Apply(SetRecipeOf(X + 3, Y, SmeltChoice)), EFactoryResult::BadRecipe);
		TestEqual(TEXT("Which it can be told"), Sim.Apply(SetRecipeOf(X + 3, Y, MillWork)), EFactoryResult::Done);
		TestEqual(TEXT("Nothing on a cell with nothing"), Sim.Apply(SetRecipeOf(X, Y + 1, SmeltChoice)), EFactoryResult::Empty);
		TestEqual(TEXT("Nor off the map"), Sim.Apply(SetRecipeOf(-1, 0, SmeltChoice)), EFactoryResult::OutOfBounds);
		TestEqual(TEXT("Nor past it"), Sim.Apply(SetRecipeOf(0, FFactorySimulation::Height, SmeltChoice)), EFactoryResult::OutOfBounds);
		TestEqual(TEXT("Nothing changed"), Sim.Hash(), Before);

		// Step counts the refusals
		const FCommand Bad = SetRecipeOf(X, Y, 0);
		Sim.Step(&Bad, 1);
		TestEqual(TEXT("A refused command is counted"), Sim.GetRefused(), RefusedBefore + 1);
	}

	// A save names the recipe by its id, and refuses one its machine cannot work, an unknown one, and a state that does not fit the recipe
	{
		FFactorySimulation Sim(5, MakeCustom());
		TestEqual(TEXT("A foundry"), Sim.Apply(PlaceKind(0, 0, Foundry)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(1, 0, BigChest)), EFactoryResult::Done);
		TestEqual(TEXT("Told to work the second"), Sim.Apply(SetRecipeOf(0, 0, MillChoice)), EFactoryResult::Done);
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);
		TestEqual(TEXT("The recipe is saved as its id, not its index"), static_cast<int32>(Snapshot.State[FirstSlotAt + RecipeOffset]), static_cast<int32>(MillChoiceId));
		TestEqual(TEXT("In two bytes"), static_cast<int32>(Snapshot.State[FirstSlotAt + RecipeOffset + 1]), 0);

		FFactorySimulation Same(77, MakeCustom());
		TestTrue(TEXT("Loads into the same content"), Snapshot.Restore(Same, FFactorySimulation::Version));
		TestEqual(TEXT("The same state"), Same.Hash(), Sim.Hash());
		TestEqual(TEXT("Working the same recipe"), static_cast<uint32>(Same.GetTile(0, 0).Recipe), static_cast<uint32>(MillChoice));
		TestEqual(TEXT("And the same hash by the long way"), Same.Hash(), Same.HashFromScratch());

		const int32 Recipe0 = FirstSlotAt + RecipeOffset;
		const int32 SlotSize = RecipeOffset + 2;
		TArray<uint8> Foreign = Snapshot.State;
		Foreign[Recipe0] = static_cast<uint8>(4); // the drill's recipe, which the foundry cannot work
		{
			FFactorySimulation Victim(77, MakeCustom());
			const uint64 Before = Victim.Hash();
			FByteReader Reader(Foreign);
			TestFalse(TEXT("A recipe its machine cannot work is refused"), Victim.Load(Reader));
			TestEqual(TEXT("And leaves the simulation as it was"), Victim.Hash(), Before);
		}
		TArray<uint8> Unknown = Snapshot.State;
		Unknown[Recipe0] = static_cast<uint8>(99);
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Unknown);
			TestFalse(TEXT("A recipe the content has not is refused"), Victim.Load(Reader));
		}
		TArray<uint8> OnChest = Snapshot.State;
		OnChest[Recipe0 + SlotSize] = static_cast<uint8>(SmeltChoiceId); // slot 1 is the chest
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(OnChest);
			TestFalse(TEXT("A recipe on a machine that has none is refused"), Victim.Load(Reader));
		}
		TArray<uint8> NoRecipe = Snapshot.State;
		NoRecipe[Recipe0] = 0;
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(NoRecipe);
			TestFalse(TEXT("No recipe on a machine that works one is refused"), Victim.Load(Reader));
		}

		// With the first recipe only the first stack of each side is used: an item in the second input stack is not a state the simulation can reach
		FFactorySimulation First(5, MakeCustom());
		TestEqual(TEXT("A foundry"), First.Apply(PlaceKind(0, 0, Foundry)), EFactoryResult::Done);
		const FSnapshot FirstSnapshot = FSnapshot::Capture(First, FFactorySimulation::Version);
		const int32 Stack1 = FirstSlotAt + FirstStackOffset + 4;
		TArray<uint8> Unused = FirstSnapshot.State;
		Unused[Stack1] = static_cast<uint8>(OreId);
		Unused[Stack1 + 2] = 1;
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Unused);
			TestFalse(TEXT("An item in a stack the recipe has no line for is refused"), Victim.Load(Reader));
		}
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(FirstSnapshot.State);
			TestTrue(TEXT("The same state without it loads"), Victim.Load(Reader));
		}
		// The same item is fine in the second recipe, whose second input line is the plate's: an ore is not
		TArray<uint8> Second = FirstSnapshot.State;
		Second[Recipe0] = static_cast<uint8>(MillChoiceId);
		Second[Stack1] = static_cast<uint8>(PlateId);
		Second[Stack1 + 2] = 1;
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Second);
			TestTrue(TEXT("A plate in the second recipe's second stack"), Victim.Load(Reader));
		}
		Second[Stack1] = static_cast<uint8>(OreId);
		{
			FFactorySimulation Victim(77, MakeCustom());
			FByteReader Reader(Second);
			TestFalse(TEXT("An ore there is not"), Victim.Load(Reader));
		}
	}

	// A placement of a kind the content does not have is refused
	{
		FFactorySimulation Sim(1, MakeCustom());
		TestEqual(TEXT("Not index 0"), Sim.Apply(PlaceKind(0, 0, 0)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not one past the end"), Sim.Apply(PlaceKind(0, 0, Foundry + 1)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not the id of the last"), Sim.Apply(PlaceKind(0, 0, FoundryId)), EFactoryResult::BadBuilding);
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
