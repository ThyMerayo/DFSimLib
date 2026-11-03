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

	// One kind of item: a row of the table of items. The id is permanent, never reused and never renumbered, and is what saves refer to; the runtime index (the
	// position in the table, counting from 1) is what the state and the parameters hold. The size of a stack is the most of this item one stack of a machine holds.
	struct FItemDef
	{
		ItemId Id = 0;
		ItemCount StackSize = 100;
	};

	// What a structure does, all of it in one description: it takes items in, may work on them, and hands items on to the structure it faces. A belt, a miner, a
	// furnace and a chest are all this, with different numbers; the simulation never asks which it is.
	//
	// A machine has stacks, the input ones first and then the output ones. Each stack holds one kind of item at a time, up to a limit:
	//  - InputSlots stacks take items in from the structures that hand on to this one. When InputItem is not 0 they take only that item, otherwise any.
	//  - OutputSlots stacks hold what the machine makes, which is always OutputItem.
	//  - A limit of 0 means the stack size of the item; any limit is also capped by it.
	// When Ticks is not 0 the machine works: it takes one InputItem out of an input stack (nothing, when it has no input stacks), and Ticks ticks later puts one
	// OutputItem into an output stack, starting the next batch only when there is room for it. A machine with no input stacks makes its item out of nothing.
	// When HandOnInterval is not 0, every that many ticks it hands one item to the structure it faces, if that takes it: from the first output stack that has
	// one, or, for a machine with no output stacks (a belt), from the first input stack that has one.
	struct FMachineParams
	{
		ItemIndex InputItem = 0;
		uint8 InputSlots = 0;
		uint8 InputLimit = 0;

		ItemIndex OutputItem = 0;
		uint8 OutputSlots = 0;
		uint8 OutputLimit = 0;

		// Ticks a batch of work takes, or 0 when the machine does no work; at least 2 when it does
		uint8 Ticks = 0;

		// Ticks between two items handed on, or 0 when it hands none on
		uint8 HandOnInterval = 0;

		// A machine with no output stacks that hands on: what it takes in goes on as it is
		[[nodiscard]] bool IsRelay() const { return HandOnInterval != 0 && OutputSlots == 0; }

		// A machine that only keeps what it takes in
		[[nodiscard]] bool IsStore() const { return HandOnInterval == 0 && Ticks == 0; }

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
		BadParameter
	};

	// The content of a game: the table of items, the table of kinds and the table of machines they use. It is immutable once made (nothing writes to it after
	// construction), is handed to the simulation and not kept in a global, so tests can use several, and no pointer into it is ever stored in state. Its hash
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

			// A belt holds one item of any kind and hands it on every 4 ticks
			FMachineParams BeltMachine;
			BeltMachine.InputSlots = 1;
			BeltMachine.InputLimit = 1;
			BeltMachine.HandOnInterval = 4;
			const int32 BeltRow = Content.AddMachine(BeltMachine);

			// A miner makes an ore in 16 ticks out of nothing and hands it on at once when it can
			FMachineParams MinerMachine;
			MinerMachine.OutputItem = static_cast<ItemIndex>(EItem::Ore);
			MinerMachine.OutputSlots = 1;
			MinerMachine.OutputLimit = 1;
			MinerMachine.Ticks = 16;
			MinerMachine.HandOnInterval = 1;
			const int32 MinerRow = Content.AddMachine(MinerMachine);

			// A furnace takes up to 4 ore, makes a plate of one in 32 ticks and holds up to 4 plates, which it hands on every 4 ticks
			FMachineParams FurnaceMachine;
			FurnaceMachine.InputItem = static_cast<ItemIndex>(EItem::Ore);
			FurnaceMachine.InputSlots = 1;
			FurnaceMachine.InputLimit = 4;
			FurnaceMachine.OutputItem = static_cast<ItemIndex>(EItem::Plate);
			FurnaceMachine.OutputSlots = 1;
			FurnaceMachine.OutputLimit = 4;
			FurnaceMachine.Ticks = 32;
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

		// The tables, for building content other than the base: add items and machines first, then the kinds that use them, in ascending order of id. AddItem and
		// AddKind return the runtime index, AddMachine the row.
		int32 AddItem(const FItemDef& Def) { return Items.Add(Def) + 1; }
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

		// Checks everything the simulation relies on: ids of items and kinds are not zero and ascend, stacks hold something, every kind has a machine that
		// exists, and the machines are what the simulation can run: they hold something, items they name exist, one that works makes something, takes the item
		// it consumes by name and takes at least two ticks, and counters of a byte are not zero where that would stall. A table that passes cannot make the
		// simulation read outside an array or loop.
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
			for (int32 Index = 0; Index < Machines.Num(); ++Index)
			{
				const FMachineParams& Machine = Machines[Index];
				const bool bInput = Machine.InputSlots > 0;
				const bool bOutput = Machine.OutputSlots > 0;
				if (Machine.Stacks() == 0 || (!bInput && (Machine.InputItem != 0 || Machine.InputLimit != 0)) || (!bOutput && (Machine.OutputItem != 0 || Machine.OutputLimit != 0)))
				{
					return EContentError::BadParameter;
				}
				if ((Machine.InputItem != 0 && !IsItem(Machine.InputItem)) || (Machine.OutputItem != 0 && !IsItem(Machine.OutputItem)))
				{
					return EContentError::BadParameter;
				}
				if (Machine.Ticks == 0)
				{
					// Nothing is made, so there is no output to hold
					if (bOutput)
					{
						return EContentError::BadParameter;
					}
				}
				else if (Machine.Ticks < 2 || !bOutput || Machine.OutputItem == 0 || (bInput && Machine.InputItem == 0))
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
			Hasher.AddU32(static_cast<uint32>(Machines.Num()));
			for (int32 Index = 0; Index < Machines.Num(); ++Index)
			{
				const FMachineParams& Machine = Machines[Index];
				Hasher.AddU16(Machine.InputItem);
				Hasher.AddU8(Machine.InputSlots);
				Hasher.AddU8(Machine.InputLimit);
				Hasher.AddU16(Machine.OutputItem);
				Hasher.AddU8(Machine.OutputSlots);
				Hasher.AddU8(Machine.OutputLimit);
				Hasher.AddU8(Machine.Ticks);
				Hasher.AddU8(Machine.HandOnInterval);
			}
			return Hasher.Finish();
		}

	private:
		TArray<FItemDef> Items;
		TArray<FStructureDef> Defs;
		TArray<FMachineParams> Machines;
	};
} // namespace DFSim
