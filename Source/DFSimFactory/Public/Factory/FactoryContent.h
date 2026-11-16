// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryTypes.h"
#include "Factory/FactoryUnits.h"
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
		Assembler,
		// A floor: three cells by three and a level tall, whose top is a surface that others are built on
		Floor,
		Count
	};

	// The runtime items of the base content (FContent::MakeBase): the position of each row of its table of items, counting from 1, since 0 is no item. Like
	// EBuilding, the names exist for the view, the bot and the tests; the simulation goes through the table.
	enum class EItem : uint8
	{
		None = 0,
		Ore,
		Plate,
		Gear,
		Count
	};

	// One kind of item: a row of the table of items. The id (the pack and the number in it) is permanent, never reused and never renumbered, and is what saves
	// refer to; the runtime index (the position in the table, counting from 1) is what the state and the parameters hold. The size of a stack is the most of this
	// item one stack of a machine holds.
	struct FItemDef
	{
		PackId Pack = 0;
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
	// its outputs out of nothing, as a miner does. The items of a list are all different, and every amount is at least 1.
	struct FRecipe
	{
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
	//  - A machine with a Recipe works it. The recipe's stacks are its own: input stack i holds only the i-th input of the recipe and output stack j only its
	//    j-th output, so there are exactly as many of each as the recipe has lines (InputSlots and OutputSlots say so, and Validate checks it). A batch starts
	//    when every input stack holds its amount and every output stack has room for its amount; it takes the inputs at once and Ticks ticks later puts the
	//    outputs in.
	// When HandOnInterval is not 0, every that many ticks it hands one item to the structure it faces, if that takes it: from the first output stack that has
	// one, or, for a machine with no output stacks (a belt), from the first input stack that has one.
	struct FMachineParams
	{
		uint8 InputSlots = 0;
		uint8 InputLimit = 0;

		uint8 OutputSlots = 0;
		uint8 OutputLimit = 0;

		// The row of the table of recipes the machine works, or -1 when it works none
		ParamRow Recipe = -1;

		// Ticks between two items handed on, or 0 when it hands none on
		uint8 HandOnInterval = 0;

		// A machine with no output stacks that hands on: what it takes in goes on as it is
		[[nodiscard]] bool IsRelay() const { return HandOnInterval != 0 && OutputSlots == 0; }

		// A machine that only keeps what it takes in
		[[nodiscard]] bool IsStore() const { return HandOnInterval == 0 && Recipe < 0; }

		[[nodiscard]] int32 Stacks() const { return static_cast<int32>(InputSlots) + static_cast<int32>(OutputSlots); }
	};

	// The six directions a port can face: the four horizontal ones (the same numbers as EDirection, for a structure facing east) and up and down
	enum class EPortDirection : uint8
	{
		East = 0,
		North,
		West,
		South,
		Up,
		Down,
		Count
	};

	// What a port carries; a port meets only a port of the same type. Items for now: power, fluids and rail are later types.
	enum class EPortType : uint8
	{
		Item = 0,
		Count
	};

	// The most ports a kind has
	constexpr int32 MaxPorts = 8;

	// A place where a structure hands items on or takes them in, on a face of its box. It is given for a structure facing east, as a cell of the box counted from
	// its lowest column, row and level, and the direction it faces out of the box, so it lies on that face of the box. A quarter turn of the structure turns it.
	struct FPortDef
	{
		uint8 X = 0;
		uint8 Y = 0;
		uint8 Level = 0;
		uint8 Direction = 0;
		uint8 Type = 0;

		// Hands items on (at most one per kind) rather than taking them in
		bool bOutput = false;
	};

	// A port of a structure standing on the map: the cell of the structure that has it, and the direction it faces
	struct FPlacedPort
	{
		FCell Cell;
		uint8 Direction = 0;
	};

	// One kind of structure: a row of the table. The id (the pack and the number in it) is permanent: never reused and never renumbered, it is what saves refer
	// to, while the runtime index (the position in the table, counting from 1) is what the state and the commands hold. What the row has is the machine it is,
	// and a placement rule.
	struct FStructureDef
	{
		PackId Pack = 0;
		KindId Id = 0;

		// Whether it can only be placed where there is ore
		bool bRequiresOre = false;

		// Whether the top of its box is a surface that other structures stand on (a floor): the stand-in for sockets, which will say where and for what. Without
		// it nothing can be built on it.
		bool bSurface = false;

		// Whether it may be held by its connections instead of standing: a conduit (a belt, an incline) that has no ground or surface under it is supported for as
		// long as a chain of links leads from it to a structure that stands (see Requirements, Stacking). One that stands on the ground or a surface is a link in
		// such chains like any other. A kind that hangs has a slope of at most 1 rise to 2 run between its ports (Validate), and is not a surface.
		bool bHanging = false;

		// The index into the table of machines
		ParamRow Machine = -1;

		// The box of whole cells it fills when facing east: how many cells wide (x), deep (y) and tall (levels). A quarter turn swaps width and depth. At most a
		// chunk wide and deep and MaxBoxHeight tall (see FactoryUnits.h), so a box touches at most four chunks.
		uint8 Width = 1;
		uint8 Depth = 1;
		uint8 Height = 1;

		// Its ports, the first NumPorts of the array. A kind with no input port takes items from any side, and one with no output port hands on to the cell past the
		// front edge of its box (what a structure did before ports); each input port limits what takes items in to the cells it is on.
		uint8 NumPorts = 0;
		FPortDef Ports[MaxPorts];

		// The output port, or nullptr when there is none
		[[nodiscard]] const FPortDef* FindOutput() const
		{
			for (int32 Index = 0; Index < NumPorts; ++Index)
			{
				if (Ports[Index].bOutput)
				{
					return &Ports[Index];
				}
			}
			return nullptr;
		}

		// How many input ports it has
		[[nodiscard]] int32 NumInputs() const
		{
			int32 Count = 0;
			for (int32 Index = 0; Index < NumPorts; ++Index)
			{
				Count += Ports[Index].bOutput ? 0 : 1;
			}
			return Count;
		}
	};

	// Where a port is on the map, for a structure of this kind facing Facing (an EDirection) whose box has its lowest column and row at CornerX, CornerY at level 0:
	// the port's cell turned a quarter turn at a time with the box, and its direction turned with it (up and down do not turn)
	[[nodiscard]] DFSIMFACTORY_API FPlacedPort PlacePort(const FStructureDef& Def, const FPortDef& Port, int32 CornerX, int32 CornerY, uint8 Facing);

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
		BadRecipe,
		TooManyPacks,
		BadSize,
		BadPort,
		// A kind that hangs with a slope steeper than 1 rise to 2 run between its input and its output
		BadSlope,
		// A kind that hangs and is a surface too: what stands on a piece that is held by links could not be kept up by them
		BadStacking
	};

	// The content of a game: the table of items, the table of kinds, the table of machines they use and the table of recipes the machines work. It is immutable once made (nothing writes to it after
	// construction), is handed to the simulation and not kept in a global, so tests can use several, and no pointer into it is ever stored in state. Its hash
	// goes into the hash of the simulation and into its saves, which refuse to load into different content.
	//
	// The rows are sorted by id (pack first, then the number in it), and the runtime index of a kind is its position, so every peer with the same content has
	// the same indices. Validate is what the
	// loader of a table runs on it, whatever made it.
	class DFSIMFACTORY_API FContent
	{
	public:
		// The items and kinds of the factory: ore, plates and gears, and a belt (which hangs, see FStructureDef::bHanging), a miner (on ore only), a furnace that
		// turns ore into plates, a chest, an assembler that makes gears out of ore and plates and a floor with a surface, with the ids and indices of EItem and
		// EBuilding
		[[nodiscard]] static FContent MakeBase();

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

		// The runtime index of the item with a permanent id, or 0 when there is none. Without a pack it is the base game's.
		[[nodiscard]] uint32 FindItemById(PackId Pack, uint32 Id) const;
		[[nodiscard]] uint32 FindItemById(uint32 Id) const { return FindItemById(0, Id); }

		// How many of an item a stack with a limit holds: the limit, or the stack size of the item when the limit is 0, and never more than that stack size. The
		// item must exist.
		[[nodiscard]] ItemCount StackLimit(ItemIndex Item, uint8 Limit) const
		{
			const ItemCount Size = GetItem(Item).StackSize;
			return Limit == 0 || Limit > Size ? Size : static_cast<ItemCount>(Limit);
		}

		// The most stacks any machine has: how many each slot of the simulation keeps room for
		[[nodiscard]] int32 MaxStacks() const;

		// How many kinds there are; the runtime indices are 1 to this
		[[nodiscard]] int32 Num() const { return Defs.Num(); }

		// Whether Kind is the runtime index of a row
		[[nodiscard]] bool IsKind(uint32 Kind) const { return Kind >= 1 && Kind <= static_cast<uint32>(Defs.Num()); }

		// The row of a runtime index, which must be one
		[[nodiscard]] const FStructureDef& GetDef(uint32 Kind) const { return Defs[static_cast<int32>(Kind) - 1]; }

		// The machine of a row, which has one in a valid table
		[[nodiscard]] const FMachineParams& GetMachine(const FStructureDef& Def) const { return Machines[Def.Machine]; }

		// The recipe a machine works, or nullptr when it works none
		[[nodiscard]] const FRecipe* GetRecipe(const FMachineParams& Machine) const { return Machine.Recipe < 0 ? nullptr : &Recipes[Machine.Recipe]; }

		// The item that stack Index of a machine (input stacks first) holds only: a line of its recipe, or 0 when it takes any item
		[[nodiscard]] ItemIndex BoundItem(const FMachineParams& Machine, int32 Index) const;

		// The runtime index of the row with a permanent id, or 0 when there is none: how a save is mapped into the content it is loaded into
		[[nodiscard]] uint32 FindById(PackId Pack, uint32 Id) const;
		[[nodiscard]] uint32 FindById(uint32 Id) const { return FindById(0, Id); }

		// The packs the items and kinds come from, each once, in ascending order, so a pack has a position that is the same in every peer with this content.
		// Saves name a pack by it.
		[[nodiscard]] TArray<PackId> Packs() const;

		// Checks everything the simulation relies on: the box of a kind is at least a cell and fits a chunk, its ports are on faces of the box, at most one hands on and none repeats, the numbers of
		// items and kinds are not zero and, pack by pack, ascend, there are at most 255 packs, stacks hold something, every kind has a machine that exists, recipes take at least two ticks, make
		// something and name items that exist once each with an amount, and machines are what the simulation can run: they hold something, the recipe they work exists, their stacks are the recipe's
		// lines and hold at least the amount of each, and a machine with no recipe has no output. A table that passes cannot make the simulation read outside an array or loop, or wait for a batch
		// that can never start.
		[[nodiscard]] EContentError Validate() const;

		// The hash of every table, field by field in a fixed order
		[[nodiscard]] uint64 Hash() const;

	private:
		// Whether a recipe is one the simulation can run, given that every item of the table is valid: it takes two ticks or more, makes something, and each of
		// its lines names an item once and an amount of at least 1
		[[nodiscard]] bool IsRecipeFine(const FRecipe& Recipe) const;

		[[nodiscard]] bool AreLinesFine(const FRecipeItem* Lines, int32 Count) const;

		TArray<FItemDef> Items;
		TArray<FStructureDef> Defs;
		TArray<FRecipe> Recipes;
		TArray<FMachineParams> Machines;
	};
} // namespace DFSim
