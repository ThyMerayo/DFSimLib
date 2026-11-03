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
	// position in the table, counting from 1) is what the state and the parameters hold. The size of a stack is the most of this item one slot of a storage holds.
	struct FItemDef
	{
		ItemId Id = 0;
		ItemCount StackSize = 100;
	};

	// The components a kind is made of. Each has its own table of parameters and its own state in a structure, and a row of the table of kinds refers to the
	// parameters it uses by their index in that component's table, or -1 when the kind does not have the component.
	//
	// The menu is fixed and the systems go through it in this order: conduits and producers hand on what they hold, miners put out, producers work.

	// Carries one item at a time to whatever the structure faces (a belt)
	struct FConduitParams
	{
		// Ticks between two moves of the item
		uint8 Interval = 4;
	};

	// Takes items in and keeps them in Slots stacks, each of one kind of item and up to the stack size of that item (a chest). An item goes into the first stack
	// of its kind with room, or else the first empty stack.
	struct FStorageParams
	{
		uint8 Slots = 8;
	};

	// Turns Input items into Output items, one at a time: starts a batch when it has an input and room for the output, finishes it Ticks ticks later, and hands
	// outputs on to what it faces every OutputInterval ticks (a furnace). Progress counts up to Ticks - 1, so Ticks is at least 2 and at most 255. Input and
	// Output are runtime indices of items.
	struct FProducerParams
	{
		ItemIndex Input = 0;
		ItemIndex Output = 0;
		uint8 Ticks = 2;
		uint8 InputMax = 1;
		uint8 OutputMax = 1;
		uint8 OutputInterval = 4;
	};

	// Puts one item of Item (the runtime index of an item) on whatever the structure faces every Interval ticks (a miner)
	struct FMinerParams
	{
		ItemIndex Item = 0;
		uint8 Interval = 16;
	};

	// One kind of structure: a row of the table. The id is permanent: never reused and never renumbered, it is what saves refer to, while the runtime index (the
	// position in the table, counting from 1) is what the state and the commands hold. What the row has is the components it uses, and a placement rule.
	struct FStructureDef
	{
		KindId Id = 0;

		// Whether it can only be placed where there is ore
		bool bRequiresOre = false;

		// Indices into the tables of component parameters, or -1
		ParamRow Conduit = -1;
		ParamRow Storage = -1;
		ParamRow Producer = -1;
		ParamRow Miner = -1;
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
		NoComponents,
		BadCombination,
		BadParameter
	};

	// The content of a game: the table of items, the table of kinds and the tables of parameters of their components. It is immutable once made (nothing writes to it after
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
			Content.AddItem(Ore);
			FItemDef Plate;
			Plate.Id = static_cast<ItemId>(EItem::Plate);
			Plate.StackSize = 100;
			Content.AddItem(Plate);
			FConduitParams Conduit;
			Conduit.Interval = 4;
			Content.Conduits.Add(Conduit);
			FStorageParams Storage;
			Storage.Slots = 8;
			Content.Storages.Add(Storage);
			FProducerParams Producer;
			Producer.Input = static_cast<ItemIndex>(EItem::Ore);
			Producer.Output = static_cast<ItemIndex>(EItem::Plate);
			Producer.Ticks = 32;
			Producer.InputMax = 4;
			Producer.OutputMax = 4;
			Producer.OutputInterval = 4;
			Content.Producers.Add(Producer);
			FMinerParams Miner;
			Miner.Item = static_cast<ItemIndex>(EItem::Ore);
			Miner.Interval = 16;
			Content.Miners.Add(Miner);

			FStructureDef Belt;
			Belt.Id = static_cast<KindId>(EBuilding::Belt);
			Belt.Conduit = 0;
			Content.Defs.Add(Belt);
			FStructureDef MinerDef;
			MinerDef.Id = static_cast<KindId>(EBuilding::Miner);
			MinerDef.bRequiresOre = true;
			MinerDef.Miner = 0;
			Content.Defs.Add(MinerDef);
			FStructureDef Furnace;
			Furnace.Id = static_cast<KindId>(EBuilding::Furnace);
			Furnace.Producer = 0;
			Content.Defs.Add(Furnace);
			FStructureDef Chest;
			Chest.Id = static_cast<KindId>(EBuilding::Chest);
			Chest.Storage = 0;
			Content.Defs.Add(Chest);
			return Content;
		}

		// The tables, for building content other than the base: add items and parameters first, then the rows that use them, in ascending order of id. AddItem and
		// AddKind return the runtime index.
		int32 AddItem(const FItemDef& Def) { return Items.Add(Def) + 1; }
		int32 AddConduit(const FConduitParams& Params) { return Conduits.Add(Params); }
		int32 AddStorage(const FStorageParams& Params) { return Storages.Add(Params); }
		int32 AddProducer(const FProducerParams& Params) { return Producers.Add(Params); }
		int32 AddMiner(const FMinerParams& Params) { return Miners.Add(Params); }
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

		// The most stacks any storage has: how many each slot of the simulation keeps room for
		[[nodiscard]] int32 MaxStorageSlots() const
		{
			int32 Most = 0;
			for (int32 Index = 0; Index < Storages.Num(); ++Index)
			{
				Most = Storages[Index].Slots > Most ? Storages[Index].Slots : Most;
			}
			return Most;
		}

		// How many kinds there are; the runtime indices are 1 to this
		[[nodiscard]] int32 Num() const { return Defs.Num(); }

		// Whether Kind is the runtime index of a row
		[[nodiscard]] bool IsKind(uint32 Kind) const { return Kind >= 1 && Kind <= static_cast<uint32>(Defs.Num()); }

		// The row of a runtime index, which must be one
		[[nodiscard]] const FStructureDef& GetDef(uint32 Kind) const { return Defs[static_cast<int32>(Kind) - 1]; }

		// The parameters of the components of a row, which must have them
		[[nodiscard]] const FConduitParams& GetConduit(const FStructureDef& Def) const { return Conduits[Def.Conduit]; }
		[[nodiscard]] const FStorageParams& GetStorage(const FStructureDef& Def) const { return Storages[Def.Storage]; }
		[[nodiscard]] const FProducerParams& GetProducer(const FStructureDef& Def) const { return Producers[Def.Producer]; }
		[[nodiscard]] const FMinerParams& GetMiner(const FStructureDef& Def) const { return Miners[Def.Miner]; }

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

		// Checks everything the simulation relies on: ids of items and kinds are not zero and ascend, stacks hold something, every index a row holds exists, every kind has a component to do something
		// with and no more than one that holds items, and the parameters fit what they are used in (items exist, counters of a byte are not zero where that would stall or wrap, nothing a miner or
		// producer needs is missing). A table that passes cannot make the simulation read outside an array or loop.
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
				if (!IsIndex(Def.Conduit, Conduits.Num()) || !IsIndex(Def.Storage, Storages.Num()) || !IsIndex(Def.Producer, Producers.Num()) || !IsIndex(Def.Miner, Miners.Num()))
				{
					return EContentError::BadReference;
				}
				if (Def.Conduit < 0 && Def.Storage < 0 && Def.Producer < 0 && Def.Miner < 0)
				{
					return EContentError::NoComponents;
				}
				// What holds items and takes them from what faces it is one of a conduit, a storage or a producer, never two: which one took an item would
				// otherwise be a rule of its own. A miner only puts items out, so it combines with any.
				if ((Def.Conduit >= 0 ? 1 : 0) + (Def.Storage >= 0 ? 1 : 0) + (Def.Producer >= 0 ? 1 : 0) > 1)
				{
					return EContentError::BadCombination;
				}
			}
			for (int32 Index = 0; Index < Conduits.Num(); ++Index)
			{
				if (Conduits[Index].Interval == 0)
				{
					return EContentError::BadParameter;
				}
			}
			for (int32 Index = 0; Index < Storages.Num(); ++Index)
			{
				if (Storages[Index].Slots == 0)
				{
					return EContentError::BadParameter;
				}
			}
			for (int32 Index = 0; Index < Producers.Num(); ++Index)
			{
				const FProducerParams& Producer = Producers[Index];
				if (!IsItem(Producer.Input) || !IsItem(Producer.Output) || Producer.Ticks < 2 || Producer.InputMax == 0 || Producer.OutputMax == 0 || Producer.OutputInterval == 0)
				{
					return EContentError::BadParameter;
				}
			}
			for (int32 Index = 0; Index < Miners.Num(); ++Index)
			{
				if (!IsItem(Miners[Index].Item) || Miners[Index].Interval == 0)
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
				Hasher.AddI32(Def.Conduit);
				Hasher.AddI32(Def.Storage);
				Hasher.AddI32(Def.Producer);
				Hasher.AddI32(Def.Miner);
			}
			Hasher.AddU32(static_cast<uint32>(Conduits.Num()));
			for (int32 Index = 0; Index < Conduits.Num(); ++Index)
			{
				Hasher.AddU8(Conduits[Index].Interval);
			}
			Hasher.AddU32(static_cast<uint32>(Storages.Num()));
			for (int32 Index = 0; Index < Storages.Num(); ++Index)
			{
				Hasher.AddU8(Storages[Index].Slots);
			}
			Hasher.AddU32(static_cast<uint32>(Producers.Num()));
			for (int32 Index = 0; Index < Producers.Num(); ++Index)
			{
				const FProducerParams& Producer = Producers[Index];
				Hasher.AddU16(Producer.Input);
				Hasher.AddU16(Producer.Output);
				Hasher.AddU8(Producer.Ticks);
				Hasher.AddU8(Producer.InputMax);
				Hasher.AddU8(Producer.OutputMax);
				Hasher.AddU8(Producer.OutputInterval);
			}
			Hasher.AddU32(static_cast<uint32>(Miners.Num()));
			for (int32 Index = 0; Index < Miners.Num(); ++Index)
			{
				Hasher.AddU16(Miners[Index].Item);
				Hasher.AddU8(Miners[Index].Interval);
			}
			return Hasher.Finish();
		}

	private:
		[[nodiscard]] static bool IsIndex(int32 Index, int32 Count) { return Index >= -1 && Index < Count; }

		TArray<FItemDef> Items;
		TArray<FStructureDef> Defs;
		TArray<FConduitParams> Conduits;
		TArray<FStorageParams> Storages;
		TArray<FProducerParams> Producers;
		TArray<FMinerParams> Miners;
	};
} // namespace DFSim
