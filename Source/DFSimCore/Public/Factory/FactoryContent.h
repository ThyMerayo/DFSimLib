// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryTypes.h"
#include "Hash/StateHasher.h"

namespace DFSim
{
	// The runtime kinds of the base content (FContent::MakeBase): the position of each row in its table, counting from 1, since 0 is the kind of a slot that holds
	// nothing. The names exist for the view, the bot and the tests; the simulation never refers to them, it goes through the table.
	enum class EBuilding : uint8
	{
		None = 0,
		Belt,
		Miner,
		Furnace,
		Chest,
		Count
	};

	// The runtime items of the base content (FContent::MakeBase): the position of each row of its table of items, counting from 1, since 0 is no item. Like
	// EBuilding, the names exist for the view, the bot and the tests; the simulation goes through the table.
	enum class EItem : uint8
	{
		None = 0,
		Ore,
		Plate,
		Count
	};

	// The runtime recipes of the base content (FContent::MakeBase): the position of each row of its table of recipes, counting from 1, since 0 is no recipe. Like
	// EBuilding, the names exist for the view, the bot and the tests; the simulation goes through the table.
	enum class ERecipe : uint8
	{
		None = 0,
		MineOre,
		SmeltPlate,
		Count
	};

	// One kind of item: a row of the table of items. The id is permanent, never reused and never renumbered, and is what saves refer to; the runtime index (the
	// position in the table, counting from 1) is what the state and the parameters hold. The size of a stack is the most of this item one stack of a machine holds.
	struct FItemDef
	{
		ItemId Id = 0;
		ItemCount StackSize = 100;
	};

	// The most kinds of item a recipe takes, and the most it makes
	constexpr int32 MaxRecipeItems = 4;

	// An amount of one item, a line of a recipe
	struct FRecipeItem
	{
		ItemIndex Item = 0;
		uint8 Amount = 0;
	};

	// What a machine turns into what: a batch takes the Inputs out of the machine and, Ticks ticks later, puts the Outputs into it. A recipe with no inputs makes
	// its outputs out of nothing, as a miner does. The items of a list are all different, and every amount is at least 1. The id is permanent: never reused and
	// never renumbered, it is what saves refer to, while the runtime index (the position in the table, counting from 1) is what the state and the commands hold.
	struct FRecipe
	{
		RecipeId Id = 0;

		// Ticks a batch takes; at least 2, since progress counts from 1 and a batch of one tick has no tick in between
		uint8 Ticks = 0;
		uint8 NumInputs = 0;
		uint8 NumOutputs = 0;
		FRecipeItem Inputs[MaxRecipeItems];
		FRecipeItem Outputs[MaxRecipeItems];
	};

	// What a structure does, all of it in one description: it takes items in, may work on them, and hands items on to the structure it faces. A belt, a miner, a
	// furnace and a chest are all this, with different numbers; the simulation never asks which it is.
	//
	// A machine has stacks, the input ones first and then the output ones. Each stack holds one kind of item at a time, up to a limit that is the same for
	// every stack of its side (InputLimit, OutputLimit; 0 means the stack size of the item, and any limit is also capped by it).
	//  - A machine with no Recipe (-1) has input stacks only, which take items in from the structures that hand on to this one, any item into any stack: a
	//    belt and a chest.
	//  - A machine with recipes (NumRecipes not 0) works one of them: the rows FirstRecipe to FirstRecipe + NumRecipes - 1 of the table of recipes, the one it
	//    works at a time being part of its state, which a command changes. The recipe's stacks are its own: input stack i holds only the i-th input of the
	//    recipe and output stack j only its j-th output, so a machine has as many of each as the recipe with the most lines has (InputSlots and OutputSlots say
	//    so, and Validate checks it), and a recipe with fewer lines leaves the last ones empty and unused. A batch starts when every input stack holds its
	//    amount and every output stack has room for its amount; it takes the inputs at once and Ticks ticks later puts the outputs in.
	// When HandOnInterval is not 0, every that many ticks it hands one item to the structure it faces, if that takes it: from the first output stack that has
	// one, or, for a machine with no output stacks (a belt), from the first input stack that has one.
	struct FMachineParams
	{
		uint8 InputSlots = 0;
		uint8 InputLimit = 0;

		uint8 OutputSlots = 0;
		uint8 OutputLimit = 0;

		// The recipes it can work: the NumRecipes rows of the table of recipes from FirstRecipe on, the first of which is the one a new structure works. None:
		// FirstRecipe is -1 and NumRecipes 0
		ParamRow FirstRecipe = -1;
		uint8 NumRecipes = 0;

		// Ticks between two items handed on, or 0 when it hands none on
		uint8 HandOnInterval = 0;

		// A machine with no output stacks that hands on: what it takes in goes on as it is
		[[nodiscard]] bool IsRelay() const { return HandOnInterval != 0 && OutputSlots == 0; }

		// A machine that only keeps what it takes in
		[[nodiscard]] bool IsStore() const { return HandOnInterval == 0 && NumRecipes == 0; }

		[[nodiscard]] int32 Stacks() const { return static_cast<int32>(InputSlots) + static_cast<int32>(OutputSlots); }
	};

	// One kind of structure: a row of the table. The id is permanent: never reused and never renumbered, it is what saves refer to, while the runtime index (the
	// position in the table, counting from 1) is what the state and the commands hold. What the row has is the machine it is, and a placement rule.
	struct FStructureDef
	{
		KindId Id = 0;

		// Whether it can only be placed where there is ore
		bool bRequiresOre = false;

		// The index into the table of machines
		ParamRow Machine = -1;
	};

	// The reasons a table of content is refused
	enum class EContentError : uint8
	{
		None,
		NoKinds,
		BadId,
		IdsNotAscending,
		BadItem,
		BadReference,
		NoMachine,
		BadParameter,
		BadRecipe
	};

	// The content of a game: the table of items, the table of kinds, the table of machines they use and the table of recipes the machines work. It is immutable
	// once made (nothing writes to it after construction), is handed to the simulation and not kept in a global, so tests can use several, and no pointer into it is ever stored in state. Its hash
	// goes into the hash of the simulation and into its saves, which refuse to load into different content.
	//
	// The rows are sorted by id, and the runtime index of a kind is its position, so every peer with the same content has the same indices. Validate is what the
	// loader of a table runs on it, whatever made it.
	class FContent
	{
	public:
		// The items and kinds of the factory: ore and plates, and a belt, a miner (on ore only), a furnace that turns ore into plates and a chest, with the ids
		// and indices of EItem and EBuilding
		[[nodiscard]] static FContent MakeBase()
		{
			FContent Content;
			FItemDef Ore;
			Ore.Id = static_cast<ItemId>(EItem::Ore);
			Ore.StackSize = 100;
			(void)Content.AddItem(Ore);
			FItemDef Plate;
			Plate.Id = static_cast<ItemId>(EItem::Plate);
			Plate.StackSize = 100;
			(void)Content.AddItem(Plate);

			// A miner makes an ore in 16 ticks out of nothing; a furnace makes a plate out of an ore in 32
			FRecipe MineOre;
			MineOre.Id = static_cast<RecipeId>(ERecipe::MineOre);
			MineOre.Ticks = 16;
			MineOre.NumOutputs = 1;
			MineOre.Outputs[0].Item = static_cast<ItemIndex>(EItem::Ore);
			MineOre.Outputs[0].Amount = 1;
			const int32 MineOreRow = Content.AddRecipe(MineOre);
			FRecipe SmeltPlate;
			SmeltPlate.Id = static_cast<RecipeId>(ERecipe::SmeltPlate);
			SmeltPlate.Ticks = 32;
			SmeltPlate.NumInputs = 1;
			SmeltPlate.Inputs[0].Item = static_cast<ItemIndex>(EItem::Ore);
			SmeltPlate.Inputs[0].Amount = 1;
			SmeltPlate.NumOutputs = 1;
			SmeltPlate.Outputs[0].Item = static_cast<ItemIndex>(EItem::Plate);
			SmeltPlate.Outputs[0].Amount = 1;
			const int32 SmeltPlateRow = Content.AddRecipe(SmeltPlate);

			// A belt holds one item of any kind and hands it on every 4 ticks
			FMachineParams BeltMachine;
			BeltMachine.InputSlots = 1;
			BeltMachine.InputLimit = 1;
			BeltMachine.HandOnInterval = 4;
			const int32 BeltRow = Content.AddMachine(BeltMachine);

			// A miner works the first recipe, holds one ore and hands it on at once when it can
			FMachineParams MinerMachine;
			MinerMachine.OutputSlots = 1;
			MinerMachine.OutputLimit = 1;
			MinerMachine.FirstRecipe = static_cast<ParamRow>(MineOreRow);
			MinerMachine.NumRecipes = 1;
			MinerMachine.HandOnInterval = 1;
			const int32 MinerRow = Content.AddMachine(MinerMachine);

			// A furnace works the second recipe, takes up to 4 ore and holds up to 4 plates, which it hands on every 4 ticks
			FMachineParams FurnaceMachine;
			FurnaceMachine.InputSlots = 1;
			FurnaceMachine.InputLimit = 4;
			FurnaceMachine.OutputSlots = 1;
			FurnaceMachine.OutputLimit = 4;
			FurnaceMachine.FirstRecipe = static_cast<ParamRow>(SmeltPlateRow);
			FurnaceMachine.NumRecipes = 1;
			FurnaceMachine.HandOnInterval = 4;
			const int32 FurnaceRow = Content.AddMachine(FurnaceMachine);

			// A chest takes any item into 8 stacks and keeps it
			FMachineParams ChestMachine;
			ChestMachine.InputSlots = 8;
			const int32 ChestRow = Content.AddMachine(ChestMachine);

			FStructureDef Belt;
			Belt.Id = static_cast<KindId>(EBuilding::Belt);
			Belt.Machine = static_cast<ParamRow>(BeltRow);
			(void)Content.AddKind(Belt);
			FStructureDef Miner;
			Miner.Id = static_cast<KindId>(EBuilding::Miner);
			Miner.bRequiresOre = true;
			Miner.Machine = static_cast<ParamRow>(MinerRow);
			(void)Content.AddKind(Miner);
			FStructureDef Furnace;
			Furnace.Id = static_cast<KindId>(EBuilding::Furnace);
			Furnace.Machine = static_cast<ParamRow>(FurnaceRow);
			(void)Content.AddKind(Furnace);
			FStructureDef Chest;
			Chest.Id = static_cast<KindId>(EBuilding::Chest);
			Chest.Machine = static_cast<ParamRow>(ChestRow);
			(void)Content.AddKind(Chest);
			return Content;
		}

		// The tables, for building content other than the base: add items and recipes first, then the machines that work them, then the kinds that use the
		// machines, in ascending order of id. AddItem and AddKind return the runtime index, AddRecipe and AddMachine the row.
		int32 AddItem(const FItemDef& Def) { return Items.Add(Def) + 1; }
		int32 AddRecipe(const FRecipe& Recipe) { return Recipes.Add(Recipe); }
		int32 AddMachine(const FMachineParams& Params) { return Machines.Add(Params); }
		int32 AddKind(const FStructureDef& Def) { return Defs.Add(Def) + 1; }

		// How many items there are; their runtime indices are 1 to this
		[[nodiscard]] int32 NumItems() const { return Items.Num(); }

		// Whether Item is the runtime index of an item
		[[nodiscard]] bool IsItem(uint32 Item) const { return Item >= 1 && Item <= static_cast<uint32>(Items.Num()); }

		// The row of a runtime index of an item, which must be one
		[[nodiscard]] const FItemDef& GetItem(uint32 Item) const { return Items[static_cast<int32>(Item) - 1]; }

		// The runtime index of the item with a permanent id, or 0 when there is none
		[[nodiscard]] uint32 FindItemById(uint32 Id) const
		{
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (Items[Index].Id == Id)
				{
					return static_cast<uint32>(Index) + 1;
				}
			}
			return 0;
		}

		// How many of an item a stack with a limit holds: the limit, or the stack size of the item when the limit is 0, and never more than that stack size. The
		// item must exist.
		[[nodiscard]] ItemCount StackLimit(ItemIndex Item, uint8 Limit) const
		{
			const ItemCount Size = GetItem(Item).StackSize;
			return Limit == 0 || Limit > Size ? Size : static_cast<ItemCount>(Limit);
		}

		// The most stacks any machine has: how many each slot of the simulation keeps room for
		[[nodiscard]] int32 MaxStacks() const
		{
			int32 Most = 0;
			for (int32 Index = 0; Index < Machines.Num(); ++Index)
			{
				Most = Machines[Index].Stacks() > Most ? Machines[Index].Stacks() : Most;
			}
			return Most;
		}

		// How many kinds there are; the runtime indices are 1 to this
		[[nodiscard]] int32 Num() const { return Defs.Num(); }

		// Whether Kind is the runtime index of a row
		[[nodiscard]] bool IsKind(uint32 Kind) const { return Kind >= 1 && Kind <= static_cast<uint32>(Defs.Num()); }

		// The row of a runtime index, which must be one
		[[nodiscard]] const FStructureDef& GetDef(uint32 Kind) const { return Defs[static_cast<int32>(Kind) - 1]; }

		// The machine of a row, which has one in a valid table
		[[nodiscard]] const FMachineParams& GetMachine(const FStructureDef& Def) const { return Machines[Def.Machine]; }

		// How many recipes there are; their runtime indices are 1 to this
		[[nodiscard]] int32 NumRecipes() const { return Recipes.Num(); }

		// Whether Recipe is the runtime index of a recipe
		[[nodiscard]] bool IsRecipe(uint32 Recipe) const { return Recipe >= 1 && Recipe <= static_cast<uint32>(Recipes.Num()); }

		// The row of a runtime index of a recipe, which must be one
		[[nodiscard]] const FRecipe& GetRecipe(RecipeIndex Recipe) const { return Recipes[static_cast<int32>(Recipe) - 1]; }

		// The recipe with that runtime index, or nullptr for 0, which is the index of none: what a machine that works nothing holds
		[[nodiscard]] const FRecipe* FindRecipe(RecipeIndex Recipe) const { return Recipe == 0 ? nullptr : &GetRecipe(Recipe); }

		// The runtime index of the recipe with a permanent id, or 0 when there is none
		[[nodiscard]] uint32 FindRecipeById(uint32 Id) const
		{
			for (int32 Index = 0; Index < Recipes.Num(); ++Index)
			{
				if (Recipes[Index].Id == Id)
				{
					return static_cast<uint32>(Index) + 1;
				}
			}
			return 0;
		}

		// The runtime index of the recipe a new structure of a machine works, which is its first, or 0 when it has none
		[[nodiscard]] static RecipeIndex FirstRecipeOf(const FMachineParams& Machine) { return Machine.NumRecipes == 0 ? 0 : static_cast<RecipeIndex>(Machine.FirstRecipe + 1); }

		// Whether a machine can work the recipe with that runtime index
		[[nodiscard]] static bool CanWork(const FMachineParams& Machine, uint32 Recipe)
		{
			return Machine.NumRecipes != 0 && Recipe >= static_cast<uint32>(Machine.FirstRecipe) + 1 && Recipe <= static_cast<uint32>(Machine.FirstRecipe) + Machine.NumRecipes;
		}

		// Whether stack Index of a machine (input stacks first) is in use while it works a recipe (0 for none): with none every input stack is, and with one
		// the stacks of its lines are, and the rest of the machine's are not
		[[nodiscard]] bool IsStackUsed(const FMachineParams& Machine, RecipeIndex Recipe, int32 Index) const
		{
			const FRecipe* Working = FindRecipe(Recipe);
			if (Working == nullptr)
			{
				return Index < Machine.InputSlots;
			}
			return Index < Machine.InputSlots ? Index < Working->NumInputs : Index - Machine.InputSlots < Working->NumOutputs;
		}

		// The item that stack Index of a machine (input stacks first) holds only while it works a recipe (0 for none): a line of the recipe, or 0 when it takes any
		// item. The stack must be in use.
		[[nodiscard]] ItemIndex BoundItem(const FMachineParams& Machine, RecipeIndex Recipe, int32 Index) const
		{
			const FRecipe* Working = FindRecipe(Recipe);
			if (Working == nullptr)
			{
				return 0;
			}
			return Index < Machine.InputSlots ? Working->Inputs[Index].Item : Working->Outputs[Index - Machine.InputSlots].Item;
		}

		// The runtime index of the row with a permanent id, or 0 when there is none: how a save is mapped into the content it is loaded into
		[[nodiscard]] uint32 FindById(uint32 Id) const
		{
			for (int32 Index = 0; Index < Defs.Num(); ++Index)
			{
				if (Defs[Index].Id == Id)
				{
					return static_cast<uint32>(Index) + 1;
				}
			}
			return 0;
		}

		// Checks everything the simulation relies on: ids of items, kinds and recipes are not zero and ascend, stacks hold something, every kind has a machine
		// that exists, recipes take at least two ticks, make something and name items that exist once each with an amount, and machines are what the simulation
		// can run: they hold something, the recipes they work exist, their stacks are as many as the lines of the recipe with the most and hold at least the
		// amount of each line of each recipe, and a machine with no recipe has no output. A table that passes cannot make the simulation read outside an array
		// or loop, or wait for a batch that can never start.
		[[nodiscard]] EContentError Validate() const
		{
			if (Defs.Num() == 0 || Defs.Num() > 255)
			{
				return EContentError::NoKinds;
			}
			// Items are held in 16 bits, and a stack of none could never hold the item it was made for
			if (Items.Num() > 65535)
			{
				return EContentError::BadItem;
			}
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (Items[Index].Id == 0 || Items[Index].StackSize == 0)
				{
					return EContentError::BadItem;
				}
				if (Index > 0 && Items[Index].Id <= Items[Index - 1].Id)
				{
					return EContentError::BadItem;
				}
			}
			for (int32 Index = 0; Index < Defs.Num(); ++Index)
			{
				const FStructureDef& Def = Defs[Index];
				if (Def.Id == 0)
				{
					return EContentError::BadId;
				}
				if (Index > 0 && Def.Id <= Defs[Index - 1].Id)
				{
					return EContentError::IdsNotAscending;
				}
				if (Def.Machine < -1 || Def.Machine >= Machines.Num())
				{
					return EContentError::BadReference;
				}
				if (Def.Machine < 0)
				{
					return EContentError::NoMachine;
				}
			}
			// Recipes are named by a row of 15 bits and an id of 16
			if (Recipes.Num() > 32767)
			{
				return EContentError::BadRecipe;
			}
			for (int32 Index = 0; Index < Recipes.Num(); ++Index)
			{
				if (!IsRecipeFine(Recipes[Index]) || Recipes[Index].Id == 0 || (Index > 0 && Recipes[Index].Id <= Recipes[Index - 1].Id))
				{
					return EContentError::BadRecipe;
				}
			}
			for (int32 Index = 0; Index < Machines.Num(); ++Index)
			{
				const FMachineParams& Machine = Machines[Index];
				if (Machine.Stacks() == 0 || (Machine.InputSlots == 0 && Machine.InputLimit != 0) || (Machine.OutputSlots == 0 && Machine.OutputLimit != 0))
				{
					return EContentError::BadParameter;
				}
				if (Machine.NumRecipes == 0)
				{
					if (Machine.FirstRecipe != -1)
					{
						return EContentError::BadReference;
					}
					// Nothing is made, so there is no output to hold
					if (Machine.OutputSlots != 0)
					{
						return EContentError::BadParameter;
					}
					continue;
				}
				if (Machine.FirstRecipe < 0 || Machine.FirstRecipe > Recipes.Num() - Machine.NumRecipes)
				{
					return EContentError::BadReference;
				}
				// The stacks are as many as the most lines of a recipe on each side, and each holds the amount of its line in every recipe
				int32 MostInputs = 0;
				int32 MostOutputs = 0;
				for (int32 Row = Machine.FirstRecipe; Row < Machine.FirstRecipe + Machine.NumRecipes; ++Row)
				{
					const FRecipe& Recipe = Recipes[Row];
					MostInputs = Recipe.NumInputs > MostInputs ? Recipe.NumInputs : MostInputs;
					MostOutputs = Recipe.NumOutputs > MostOutputs ? Recipe.NumOutputs : MostOutputs;
					// A stack that cannot hold the amount of its line is a batch that can never start, or never finish
					for (int32 Line = 0; Line < Recipe.NumInputs; ++Line)
					{
						if (Recipe.Inputs[Line].Amount > StackLimit(Recipe.Inputs[Line].Item, Machine.InputLimit))
						{
							return EContentError::BadParameter;
						}
					}
					for (int32 Line = 0; Line < Recipe.NumOutputs; ++Line)
					{
						if (Recipe.Outputs[Line].Amount > StackLimit(Recipe.Outputs[Line].Item, Machine.OutputLimit))
						{
							return EContentError::BadParameter;
						}
					}
				}
				if (Machine.InputSlots != MostInputs || Machine.OutputSlots != MostOutputs)
				{
					return EContentError::BadParameter;
				}
			}
			return EContentError::None;
		}

		// The hash of every table, field by field in a fixed order
		[[nodiscard]] uint64 Hash() const
		{
			FStateHasher Hasher;
			Hasher.AddU32(static_cast<uint32>(Items.Num()));
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				Hasher.AddU16(Items[Index].Id);
				Hasher.AddU16(Items[Index].StackSize);
			}
			Hasher.AddU32(static_cast<uint32>(Defs.Num()));
			for (int32 Index = 0; Index < Defs.Num(); ++Index)
			{
				const FStructureDef& Def = Defs[Index];
				Hasher.AddU16(Def.Id);
				Hasher.AddU8(Def.bRequiresOre ? 1 : 0);
				Hasher.AddI32(Def.Machine);
			}
			Hasher.AddU32(static_cast<uint32>(Recipes.Num()));
			for (int32 Index = 0; Index < Recipes.Num(); ++Index)
			{
				const FRecipe& Recipe = Recipes[Index];
				Hasher.AddU16(Recipe.Id);
				Hasher.AddU8(Recipe.Ticks);
				Hasher.AddU8(Recipe.NumInputs);
				Hasher.AddU8(Recipe.NumOutputs);
				for (int32 Line = 0; Line < MaxRecipeItems; ++Line)
				{
					Hasher.AddU16(Recipe.Inputs[Line].Item);
					Hasher.AddU8(Recipe.Inputs[Line].Amount);
				}
				for (int32 Line = 0; Line < MaxRecipeItems; ++Line)
				{
					Hasher.AddU16(Recipe.Outputs[Line].Item);
					Hasher.AddU8(Recipe.Outputs[Line].Amount);
				}
			}
			Hasher.AddU32(static_cast<uint32>(Machines.Num()));
			for (int32 Index = 0; Index < Machines.Num(); ++Index)
			{
				const FMachineParams& Machine = Machines[Index];
				Hasher.AddU8(Machine.InputSlots);
				Hasher.AddU8(Machine.InputLimit);
				Hasher.AddU8(Machine.OutputSlots);
				Hasher.AddU8(Machine.OutputLimit);
				Hasher.AddI32(Machine.FirstRecipe);
				Hasher.AddU8(Machine.NumRecipes);
				Hasher.AddU8(Machine.HandOnInterval);
			}
			return Hasher.Finish();
		}

	private:
		// Whether a recipe is one the simulation can run, given that every item of the table is valid: it takes two ticks or more, makes something, and each of
		// its lines names an item once and an amount of at least 1
		[[nodiscard]] bool IsRecipeFine(const FRecipe& Recipe) const
		{
			if (Recipe.Ticks < 2 || Recipe.NumInputs > MaxRecipeItems || Recipe.NumOutputs == 0 || Recipe.NumOutputs > MaxRecipeItems)
			{
				return false;
			}
			return AreLinesFine(Recipe.Inputs, Recipe.NumInputs) && AreLinesFine(Recipe.Outputs, Recipe.NumOutputs);
		}

		[[nodiscard]] bool AreLinesFine(const FRecipeItem* Lines, int32 Count) const
		{
			for (int32 Line = 0; Line < Count; ++Line)
			{
				if (!IsItem(Lines[Line].Item) || Lines[Line].Amount == 0)
				{
					return false;
				}
				for (int32 Other = 0; Other < Line; ++Other)
				{
					if (Lines[Other].Item == Lines[Line].Item)
					{
						return false;
					}
				}
			}
			return true;
		}

		TArray<FItemDef> Items;
		TArray<FStructureDef> Defs;
		TArray<FRecipe> Recipes;
		TArray<FMachineParams> Machines;
	};
} // namespace DFSim
