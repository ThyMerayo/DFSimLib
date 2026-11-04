// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryContent.h"
#include "Factory/FactoryTypes.h"
#include "Hash/IncrementalHash.h"
#include "Hash/StateHasher.h"
#include "Lockstep/Simulation.h"
#include "Random/Pcg32.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// The way a building faces; belts carry items that way
	enum class EDirection : uint8
	{
		East = 0,
		North,
		West,
		South,
		Count
	};

	// The Type of the commands the factory understands. Args are listed per command; anything else is refused.
	enum class EFactoryCommand : uint16
	{
		// X, Y, kind (the runtime index of a row of the content, see EBuilding for the base content), EDirection: build on an empty tile
		Place = 1,

		// X, Y: take down whatever stands on the tile
		Remove = 2,

		// X, Y, recipe (the runtime index of a row of the content, see ERecipe for the base content): make the structure on the tile work that recipe, which
		// must be one its machine can work. What it held and the batch it was on are lost; the recipe it works already is left as it is.
		SetRecipe = 3
	};

	// What became of a command. Everything but Done leaves the world as it was, the same on every peer.
	enum class EFactoryResult : uint8
	{
		Done,
		OutOfBounds,
		BadBuilding,
		BadDirection,
		Occupied,
		NeedsOre,
		Empty,
		UnknownCommand,
		BadRecipe
	};

	// What is on one square of the world, put together from the terrain and the structure standing there; a copy, for looking at the world. The simulation does
	// not keep tiles: it keeps entities, and the terrain apart.
	struct FTile
	{
		// Terrain: whether there is ore under the tile, which a miner needs
		uint8 Ore = 0;

		// What stands on it, as the runtime index of its kind (0: nothing); Direction and Owner are zero while there is nothing
		KindIndex Building = 0;
		uint8 Direction = 0;

		// The player who built it
		PlayerIndex Owner = 0;

		// On a belt (a machine that hands on what it takes in): the runtime index of the item it holds first, 0 if none
		ItemIndex Item = 0;

		// How many items it holds in all, and how many of those are in its input stacks and in its output stacks (GetStored says how many of one item)
		uint32 Stored = 0;
		uint32 Input = 0;
		uint32 Output = 0;

		// How far along the batch it is working on is (zero: none)
		uint8 Progress = 0;

		// The runtime index of the recipe it works (0: it works none, or nothing stands there)
		RecipeIndex Recipe = 0;
	};

	// A reference to a placed structure: its slot, and the generation the slot had when the structure was placed. Taking the structure down moves the generation
	// of the slot on, so a reference kept past that is refused (see IsAlive) and cannot reach whatever is built in the slot next.
	struct FEntityId
	{
		EntitySlot Index = -1;
		uint32 Generation = 0;

		[[nodiscard]] bool IsValid() const { return Index >= 0; }
	};

	// What every structure has: where it stands, what it is and who built it. A slot that holds nothing has no kind, is on the list of free slots through NextFree
	// and keeps its generation.
	struct FEntityHeader
	{
		uint32 Generation = 0;
		GridCell Cell = -1;
		EntitySlot NextFree = -1;
		// The runtime index of the kind, 0 for a free slot
		KindIndex Kind = 0;
		PlayerIndex Owner = 0;
		uint8 Direction = 0;
	};

	// One stack of a machine: the runtime index of the item (0 when the stack is empty) and how many there are, up to the limit of the stack. An empty stack has
	// no item.
	struct FStack
	{
		ItemIndex Item = 0;
		ItemCount Count = 0;
	};

	// The factory on a tile grid, made of entities. Everything is integers: structures are addressed by column and row when a player acts on them, never by
	// position, so there is nothing to round. This holds the world, the rules of building and how items move; what the machines make out of them comes on top.
	//
	// The terrain (the ore) is one value per cell and never changes. Every structure is an entity: a slot in dense arrays, with a header (kind, facing, owner
	// and cell) and, in arrays of their own indexed by the same slot, its state: the stacks of items it holds and how far along its batch is. A slot is found
	// again by its slot and generation (FEntityId); a slot freed by taking a structure down goes on a list of free
	// slots, the next building to be placed takes the slot most recently freed, and the list is part of the saved state, so every peer gives the same slot
	// to the same building. Three things are derived and neither saved nor hashed: the grid that says which slot stands on each cell, and for each structure
	// the slot it faces (its link), both worked out when a structure is placed or taken down, so a tick follows links and looks nothing up on the grid.
	//
	// Items are rows of the table of items of the content, and the state holds their runtime index (0: no item); saves name them by their permanent id.
	//
	// What a kind of structure is and does comes from the content (FContent): a table of kinds, each of which is a machine (see FMachineParams): stacks that take
	// items in, recipes it can work, and items handed on. A belt, a miner, a furnace and a chest are all machines with different numbers, and the simulation
	// never asks which kind a structure is. Which of its recipes a structure works is part of its state, and is made to change by a command. A tick goes
	// through two systems, each through the slots in order:
	//  - Every HandOnInterval ticks a machine hands one item to the structure it faces, if that takes it. A machine that hands on what it takes in (a relay, such
	//    as a belt) is judged on how it stood when the move began, so a full line does not shift as one: only the item at its head leaves and the gap travels back,
	//    and when several machines face the same free relay the one with the lowest slot wins and the others wait. Any other machine takes at once.
	//  - A machine with a recipe starts a batch when every input stack holds its amount and every output stack has room for its amount, takes the inputs, and
	//    Ticks ticks later puts the outputs in.
	// A machine with a recipe takes an item into the stack that is for it, if it has room. Any other takes it into the first of its input stacks that holds that
	// item and has room, or else the first empty one.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same. Change the content and its hash changes, so a save made with other
	// content is refused.
	class FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 10;
		static constexpr int32 Width = 32;
		static constexpr int32 Height = 32;
		static constexpr int32 TileCount = Width * Height;

		// Ore comes in deposits of a diamond of this radius around a few random tiles
		static constexpr int32 DepositCount = 8;
		static constexpr int32 DepositRadius = 2;

		// The content must be valid (FContent::Validate): the simulation relies on it and does not check it again
		explicit FFactorySimulation(uint64 Seed, const FContent& InContent = FContent::MakeBase()) : Content(InContent), ContentHash(InContent.Hash()), Stride(InContent.MaxStacks())
		{
			Rng.Seed(Seed, 77);
			Ore.Reserve(TileCount);
			CellEntity.Reserve(TileCount);
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				Ore.Add(0);
				CellEntity.Add(-1);
			}
			for (int32 Deposit = 0; Deposit < DepositCount; ++Deposit)
			{
				const int32 CenterX = static_cast<int32>(Rng.NextBounded(Width));
				const int32 CenterY = static_cast<int32>(Rng.NextBounded(Height));
				for (int32 OffsetY = -DepositRadius; OffsetY <= DepositRadius; ++OffsetY)
				{
					for (int32 OffsetX = -DepositRadius; OffsetX <= DepositRadius; ++OffsetX)
					{
						const int32 Distance = (OffsetX < 0 ? -OffsetX : OffsetX) + (OffsetY < 0 ? -OffsetY : OffsetY);
						if (Distance <= DepositRadius && InBounds(CenterX + OffsetX, CenterY + OffsetY))
						{
							Ore[IndexOf(CenterX + OffsetX, CenterY + OffsetY)] = 1;
						}
					}
				}
			}
			TerrainHash = HashTerrain(Ore);
			EntityHash.Reset(0);
		}

		[[nodiscard]] static bool InBounds(int32 X, int32 Y) { return X >= 0 && X < Width && Y >= 0 && Y < Height; }

		[[nodiscard]] static GridCell IndexOf(int32 X, int32 Y) { return Y * Width + X; }

		[[nodiscard]] const FContent& GetContent() const { return Content; }

		// What is on a cell: the terrain and the structure that stands there, if any
		[[nodiscard]] FTile GetTile(int32 X, int32 Y) const
		{
			const GridCell Cell = IndexOf(X, Y);
			FTile Tile;
			Tile.Ore = Ore[Cell];
			const EntitySlot Slot = CellEntity[Cell];
			if (Slot >= 0)
			{
				const FEntityHeader& Header = Entities.Headers[Slot];
				const FMachineParams& Machine = MachineOf(Slot);
				Tile.Building = Header.Kind;
				Tile.Direction = Header.Direction;
				Tile.Owner = Header.Owner;
				for (int32 Index = 0; Index < Machine.Stacks(); ++Index)
				{
					const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
					Tile.Stored += Stack.Count;
					(Index < Machine.InputSlots ? Tile.Input : Tile.Output) += Stack.Count;
					if (Tile.Item == 0 && Machine.IsRelay())
					{
						Tile.Item = Stack.Item;
					}
				}
				Tile.Progress = Entities.Progress[Slot];
				Tile.Recipe = Entities.Recipes[Slot];
			}
			return Tile;
		}

		// How many of an item (a runtime index) the stacks of the structure on a cell hold: zero off the map and where nothing stands
		[[nodiscard]] uint32 GetStored(int32 X, int32 Y, uint32 Item) const
		{
			if (!InBounds(X, Y) || CellEntity[IndexOf(X, Y)] < 0)
			{
				return 0;
			}
			const EntitySlot Slot = CellEntity[IndexOf(X, Y)];
			uint32 Total = 0;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
				Total += Stack.Item == Item ? Stack.Count : 0;
			}
			return Total;
		}

		// The structure standing on a cell: an invalid id off the map and where nothing stands
		[[nodiscard]] FEntityId FindAt(int32 X, int32 Y) const
		{
			if (!InBounds(X, Y) || CellEntity[IndexOf(X, Y)] < 0)
			{
				return FEntityId();
			}
			FEntityId Id;
			Id.Index = CellEntity[IndexOf(X, Y)];
			Id.Generation = Entities.Headers[Id.Index].Generation;
			return Id;
		}

		// Whether the structure the id was made for still stands: not taken down since, and its slot not given to another
		[[nodiscard]] bool IsAlive(FEntityId Id) const
		{
			return Id.Index >= 0 && Id.Index < Entities.Num() && Entities.Headers[Id.Index].Kind != 0 && Entities.Headers[Id.Index].Generation == Id.Generation;
		}

		// How many slots there are, free or taken: slots are never given back, only reused
		[[nodiscard]] int32 GetSlotCount() const { return Entities.Num(); }

		// How many commands were carried out and how many refused so far
		[[nodiscard]] uint32 GetPlaced() const { return Placed; }
		[[nodiscard]] uint32 GetRemoved() const { return Removed; }
		[[nodiscard]] uint32 GetRefused() const { return Refused; }

		// How many items the machines with no input (the miners) have made and how many the machines that only keep what they take (the chests) have taken in
		// so far
		[[nodiscard]] uint32 GetMined() const { return Mined; }
		[[nodiscard]] uint32 GetDelivered() const { return Delivered; }

		// How many items the machines that work on an input (the furnaces) have made so far, all the kinds of output of a batch counted
		[[nodiscard]] uint32 GetProduced() const { return Produced; }

		// How many items are in machines that hand on what they take in (the belts) now
		[[nodiscard]] int32 CountItemsOnBelts() const
		{
			int32 Count = 0;
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind != 0 && MachineOf(Slot).IsRelay())
				{
					for (int32 Index = 0; Index < MachineOf(Slot).InputSlots; ++Index)
					{
						Count += Entities.Stacks[Slot * Stride + Index].Count;
					}
				}
			}
			return Count;
		}

		[[nodiscard]] int32 CountBuildings() const
		{
			int32 Count = 0;
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Count += Entities.Headers[Slot].Kind != 0 ? 1 : 0;
			}
			return Count;
		}

		// Puts an item (a runtime index) on a belt, a machine that hands on what it takes in, without any rule or command, for tests and tools that need a world
		// in a given state. It is not something a player can do: the game itself never calls it. False when there is no such machine, it has no room for the
		// item, or there is no such item.
		[[nodiscard]] bool Inject(int32 X, int32 Y, uint32 Item)
		{
			if (!InBounds(X, Y) || !Content.IsItem(Item))
			{
				return false;
			}
			const EntitySlot Slot = CellEntity[IndexOf(X, Y)];
			if (Slot < 0 || !MachineOf(Slot).IsRelay())
			{
				return false;
			}
			const int32 Stack = InputStackFor(Slot, static_cast<ItemIndex>(Item));
			if (Stack < 0)
			{
				return false;
			}
			Put(Slot, Stack, static_cast<ItemIndex>(Item));
			return true;
		}

		// Carries out one command. The result is what Step counts; it is public so that a front end can ask first.
		EFactoryResult Apply(const FCommand& Command)
		{
			switch (static_cast<EFactoryCommand>(Command.Type))
			{
				case EFactoryCommand::Place:
					return Place(Command);
				case EFactoryCommand::Remove:
					return Remove(Command);
				case EFactoryCommand::SetRecipe:
					return SetRecipe(Command);
				default:
					return EFactoryResult::UnknownCommand;
			}
		}

		void Step(const FCommand* Commands, int32 Count) override
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const EFactoryResult Result = Apply(Commands[Index]);
				if (Result != EFactoryResult::Done)
				{
					++Refused;
				}
			}
			HandOn();
			Work();
			++Tick;
		}

		// The hash of the state: the counters, the terrain, the head of the free list and the sum of a hash of each slot. The slots that changed since the last
		// call are marked as they change, and only those are hashed (see FIncrementalHash), so the cost follows what happened and not the size of the world. The
		// cache lives in a mutable member: the result is the same as HashFromScratch, but two calls must not overlap on different threads.
		[[nodiscard]] uint64 Hash() const override
		{
			const uint64 SlotSum = EntityHash.Refresh([this](EntitySlot Slot) { return HashSlot(Slot); }, [this](EntitySlot Slot) { PrefetchSlot(Slot); });
			return Combine(SlotSum);
		}

		// The same hash computed over every slot, ignoring and leaving alone the marks: for tests and tools that check the incremental one
		[[nodiscard]] uint64 HashFromScratch() const
		{
			uint64 SlotSum = 0;
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				SlotSum += HashSlot(Slot);
			}
			return Combine(SlotSum);
		}

		[[nodiscard]] uint32 GetTick() const override { return Tick; }

		void Save(FByteWriter& Out) const override
		{
			Out.WriteU32(Tick);
			Out.WriteU64(Rng.State);
			Out.WriteU64(Rng.Inc);
			Out.WriteU32(Placed);
			Out.WriteU32(Removed);
			Out.WriteU32(Refused);
			Out.WriteU32(Mined);
			Out.WriteU32(Delivered);
			Out.WriteU32(Produced);
			Out.WriteU64(ContentHash);
			Out.WriteU32(static_cast<uint32>(Entities.FreeHead));
			Out.WriteU32(static_cast<uint32>(Entities.Num()));
			for (GridCell Cell = 0; Cell < TileCount; ++Cell)
			{
				Out.WriteU8(Ore[Cell]);
			}
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				const FEntityHeader& Header = Entities.Headers[Slot];
				Out.WriteU32(Header.Generation);
				Out.WriteU32(static_cast<uint32>(Header.Cell));
				Out.WriteU32(static_cast<uint32>(Header.NextFree));
				// The permanent id of the kind, not its runtime index, and 0 for a free slot
				Out.WriteU16(Header.Kind == 0 ? 0 : Content.GetDef(Header.Kind).Id);
				Out.WriteU8(Header.Direction);
				Out.WriteU16(Header.Owner);
				// Items by their permanent id, and 0 for none
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
					Out.WriteU16(IdOfItem(Stack.Item));
					Out.WriteU16(Stack.Count);
				}
				Out.WriteU8(Entities.Progress[Slot]);
				// The recipe by its permanent id, and 0 for none
				Out.WriteU16(IdOfRecipe(Entities.Recipes[Slot]));
			}
		}

		[[nodiscard]] bool Load(FByteReader& In) override
		{
			const uint32 LoadedTick = In.ReadU32();
			const uint64 LoadedState = In.ReadU64();
			const uint64 LoadedInc = In.ReadU64();
			const uint32 LoadedPlaced = In.ReadU32();
			const uint32 LoadedRemoved = In.ReadU32();
			const uint32 LoadedRefused = In.ReadU32();
			const uint32 LoadedMined = In.ReadU32();
			const uint32 LoadedDelivered = In.ReadU32();
			const uint32 LoadedProduced = In.ReadU32();
			const uint64 LoadedContentHash = In.ReadU64();
			const EntitySlot LoadedFreeHead = static_cast<EntitySlot>(In.ReadU32());
			const uint32 SlotCount = In.ReadU32();
			// The increment of a generator is always odd, and there is at most one structure to a cell, so never more slots than cells
			if (In.bFailed || (LoadedInc & 1) == 0 || LoadedContentHash != ContentHash || SlotCount > static_cast<uint32>(TileCount))
			{
				return false;
			}
			TArray<uint8> LoadedOre;
			LoadedOre.Reserve(TileCount);
			for (GridCell Cell = 0; Cell < TileCount; ++Cell)
			{
				LoadedOre.Add(In.ReadU8());
				if (In.bFailed || LoadedOre[Cell] > 1)
				{
					return false;
				}
			}
			FEntities Loaded;
			TArray<EntitySlot> LoadedCells;
			LoadedCells.Reserve(TileCount);
			for (GridCell Cell = 0; Cell < TileCount; ++Cell)
			{
				LoadedCells.Add(-1);
			}
			int32 FreeSlots = 0;
			for (EntitySlot Slot = 0; Slot < static_cast<EntitySlot>(SlotCount); ++Slot)
			{
				(void)Loaded.AddSlot(Stride);
				FEntityHeader& Header = Loaded.Headers[Slot];
				Header.Generation = In.ReadU32();
				Header.Cell = static_cast<GridCell>(In.ReadU32());
				Header.NextFree = static_cast<EntitySlot>(In.ReadU32());
				// A saved id is mapped to the runtime index of the content it is loaded into, and one that content does not have is refused
				const KindId SavedId = In.ReadU16();
				Header.Kind = static_cast<KindIndex>(Content.FindById(SavedId));
				Header.Direction = In.ReadU8();
				Header.Owner = In.ReadU16();
				// Items are mapped in the same way
				bool bItemsKnown = true;
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					const ItemId StackId = In.ReadU16();
					FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
					Stack.Item = static_cast<ItemIndex>(Content.FindItemById(StackId));
					Stack.Count = In.ReadU16();
					bItemsKnown = bItemsKnown && (StackId == 0 || Stack.Item != 0);
				}
				Loaded.Progress[Slot] = In.ReadU8();
				const RecipeId SavedRecipe = In.ReadU16();
				Loaded.Recipes[Slot] = static_cast<RecipeIndex>(Content.FindRecipeById(SavedRecipe));
				if (In.bFailed || !bItemsKnown || (SavedId != 0 && Header.Kind == 0) || (SavedRecipe != 0 && Loaded.Recipes[Slot] == 0) || !IsConsistent(Loaded, Slot, LoadedOre))
				{
					return false;
				}
				if (Header.Kind == 0)
				{
					++FreeSlots;
				}
				else if (LoadedCells[Header.Cell] >= 0)
				{
					return false;
				}
				else
				{
					LoadedCells[Header.Cell] = Slot;
				}
			}
			// The free list holds every free slot once and nothing else, and ends
			Loaded.FreeHead = LoadedFreeHead;
			TArray<uint8> Seen;
			Seen.Reserve(static_cast<int32>(SlotCount));
			for (uint32 Slot = 0; Slot < SlotCount; ++Slot)
			{
				Seen.Add(0);
			}
			int32 Listed = 0;
			for (EntitySlot Slot = LoadedFreeHead; Slot != -1; Slot = Loaded.Headers[Slot].NextFree)
			{
				if (Slot < 0 || Slot >= static_cast<EntitySlot>(SlotCount) || Loaded.Headers[Slot].Kind != 0 || Seen[Slot] != 0)
				{
					return false;
				}
				Seen[Slot] = 1;
				++Listed;
			}
			if (Listed != FreeSlots)
			{
				return false;
			}
			Tick = LoadedTick;
			Rng.State = LoadedState;
			Rng.Inc = LoadedInc;
			Placed = LoadedPlaced;
			Removed = LoadedRemoved;
			Refused = LoadedRefused;
			Mined = LoadedMined;
			Delivered = LoadedDelivered;
			Produced = LoadedProduced;
			Ore = LoadedOre;
			Entities = Loaded;
			CellEntity = LoadedCells;
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind != 0)
				{
					Relink(Slot);
				}
			}
			TerrainHash = HashTerrain(Ore);
			EntityHash.Reset(Entities.Num());
			return true;
		}

	private:
		// All the slots: the header of each, and for each part of the state the array of what a machine keeps in it, all indexed by slot (a slot with no machine
		// keeps it zero), except Stacks, which has Stride entries per slot: the input stacks of a machine and then its output stacks. Recipes holds the runtime
		// index of the recipe each works, 0 for none. Targets is derived: the slot each structure faces, or -1.
		struct FEntities
		{
			TArray<FEntityHeader> Headers;
			TArray<FStack> Stacks;
			TArray<uint8> Progress;
			TArray<RecipeIndex> Recipes;
			TArray<EntitySlot> Targets;

			// The head of the list of free slots, or -1
			EntitySlot FreeHead = -1;

			[[nodiscard]] int32 Num() const { return Headers.Num(); }

			// Appends an empty slot with room for Stride stacks, which is not on the free list, and returns it
			EntitySlot AddSlot(int32 Stride)
			{
				Headers.Add(FEntityHeader());
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					Stacks.Add(FStack());
				}
				Progress.Add(0);
				Recipes.Add(0);
				Targets.Add(-1);
				return Headers.Num() - 1;
			}
		};

		// The hash of the counters together with the content, the terrain, the free list and the sum of the slots' hashes
		[[nodiscard]] uint64 Combine(uint64 SlotSum) const
		{
			FStateHasher Hasher;
			Hasher.AddU32(Tick);
			Hasher.AddU64(Rng.State);
			Hasher.AddU64(Rng.Inc);
			Hasher.AddU32(Placed);
			Hasher.AddU32(Removed);
			Hasher.AddU32(Refused);
			Hasher.AddU32(Mined);
			Hasher.AddU32(Delivered);
			Hasher.AddU32(Produced);
			Hasher.AddU64(ContentHash);
			Hasher.AddU64(TerrainHash);
			Hasher.AddI32(Entities.FreeHead);
			Hasher.AddU32(static_cast<uint32>(Entities.Num()));
			Hasher.AddU64(SlotSum);
			return Hasher.Finish();
		}

		// The permanent id of an item, 0 for none
		[[nodiscard]] ItemId IdOfItem(ItemIndex Item) const { return Item == 0 ? 0 : Content.GetItem(Item).Id; }

		// The permanent id of a recipe, 0 for none
		[[nodiscard]] RecipeId IdOfRecipe(RecipeIndex Recipe) const { return Recipe == 0 ? 0 : Content.GetRecipe(Recipe).Id; }

		// The hash of the stacks of a slot, two to a word
		[[nodiscard]] uint64 HashStacks(EntitySlot Slot) const
		{
			uint64 Hash = 0x9e3779b97f4a7c15ULL;
			for (int32 Index = 0; Index < Stride; Index += 2)
			{
				const FStack& First = Entities.Stacks[Slot * Stride + Index];
				uint64 Word = static_cast<uint64>(First.Item) | static_cast<uint64>(First.Count) << 16;
				if (Index + 1 < Stride)
				{
					const FStack& Second = Entities.Stacks[Slot * Stride + Index + 1];
					Word |= static_cast<uint64>(Second.Item) << 32 | static_cast<uint64>(Second.Count) << 48;
				}
				Hash = FoldedMultiply(Hash ^ Word, 0xa0761d6478bd642fULL);
			}
			return Hash;
		}

		// The terrain never changes after the world is made or loaded, so it is hashed then and not at every call
		[[nodiscard]] static uint64 HashTerrain(const TArray<uint8>& Terrain)
		{
			FStateHasher Hasher;
			for (GridCell Cell = 0; Cell < Terrain.Num(); ++Cell)
			{
				Hasher.AddU8(Terrain[Cell]);
			}
			return Hasher.Finish();
		}

		// The hash of one slot and which it is: every field, free slots too (their generation and the free list are state), packed into four words and mixed
		// with three wide multiplies
		[[nodiscard]] uint64 HashSlot(EntitySlot Slot) const
		{
			const FEntityHeader& Header = Entities.Headers[Slot];
			const uint64 Word0 = static_cast<uint64>(static_cast<uint32>(Slot)) | static_cast<uint64>(Header.Kind) << 32 | static_cast<uint64>(Header.Owner) << 48;
			const uint64 Word1 = static_cast<uint64>(Header.Generation) | static_cast<uint64>(static_cast<uint32>(Header.NextFree)) << 32;
			const uint64 Word2 = HashStacks(Slot);
			const uint64 Word3 = static_cast<uint64>(static_cast<uint32>(Header.Cell)) | static_cast<uint64>(Header.Direction) << 32 | static_cast<uint64>(Entities.Progress[Slot]) << 40 | static_cast<uint64>(Entities.Recipes[Slot]) << 48;
			const uint64 First = FoldedMultiply(Word0 ^ 0xa0761d6478bd642fULL, Word1 ^ 0xe7037ed1a0b428dbULL);
			const uint64 Second = FoldedMultiply(Word2 ^ 0x8ebc6af09c88c6e3ULL, Word3 ^ 0x589965cc75374cc3ULL);
			return FoldedMultiply(First ^ 0x1d8e4e27c47d124fULL, Second ^ 0xeb44accab455d165ULL);
		}

		// Starts the read of what HashSlot will read of a slot
		void PrefetchSlot(EntitySlot Slot) const
		{
			Prefetch(&Entities.Headers[Slot]);
			Prefetch(&Entities.Stacks[Slot * Stride]);
			Prefetch(&Entities.Progress[Slot]);
			Prefetch(&Entities.Recipes[Slot]);
		}

		// What a saved slot may hold. A free slot holds nothing but its generation and its place on the free list. A taken one is on a cell of the map and not on
		// the free list, and holds known values only: a recipe its machine can work (none when it has none), stacks that are empty or hold an item up to their
		// limit, the stacks of a recipe's lines only of the item of their line, none beyond those of the recipe, a batch only in a machine that works and within
		// its length, and a kind that needs ore only on ore, so that one state has exactly one set of bytes.
		[[nodiscard]] bool IsConsistent(const FEntities& Loaded, EntitySlot Slot, const TArray<uint8>& Terrain) const
		{
			const FEntityHeader& Header = Loaded.Headers[Slot];
			if (Header.Direction >= static_cast<uint8>(EDirection::Count))
			{
				return false;
			}
			const FStructureDef* Def = Header.Kind == 0 ? nullptr : &Content.GetDef(Header.Kind);
			const FMachineParams* Machine = Def == nullptr ? nullptr : &Content.GetMachine(*Def);
			const int32 Held = Machine == nullptr ? 0 : Machine->Stacks();
			const RecipeIndex Chosen = Loaded.Recipes[Slot];
			if ((Machine == nullptr || Machine->NumRecipes == 0) ? Chosen != 0 : !FContent::CanWork(*Machine, Chosen))
			{
				return false;
			}
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				const FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
				if (Index >= Held || !Content.IsStackUsed(*Machine, Chosen, Index) || Stack.Item == 0)
				{
					if (Stack.Item != 0 || Stack.Count != 0)
					{
						return false;
					}
					continue;
				}
				const bool bInput = Index < Machine->InputSlots;
				const ItemIndex Only = Content.BoundItem(*Machine, Chosen, Index);
				const uint8 Limit = bInput ? Machine->InputLimit : Machine->OutputLimit;
				if (Stack.Count == 0 || Stack.Count > Content.StackLimit(Stack.Item, Limit) || (Only != 0 && Stack.Item != Only))
				{
					return false;
				}
			}
			if (Def == nullptr)
			{
				return Header.Direction == 0 && Header.Owner == 0 && Header.Cell == -1 && Loaded.Progress[Slot] == 0;
			}
			const FRecipe* Recipe = Content.FindRecipe(Chosen);
			if (Loaded.Progress[Slot] >= (Recipe == nullptr ? 1 : Recipe->Ticks))
			{
				return false;
			}
			if (Header.NextFree != -1 || Header.Cell < 0 || Header.Cell >= TileCount)
			{
				return false;
			}
			return !Def->bRequiresOre || Terrain[Header.Cell] == 1;
		}

		EFactoryResult Place(const FCommand& Command)
		{
			if (!InBounds(Command.Args[0], Command.Args[1]))
			{
				return EFactoryResult::OutOfBounds;
			}
			// Compared as unsigned so a negative value cannot slip under the upper bound
			if (!Content.IsKind(static_cast<uint32>(Command.Args[2])))
			{
				return EFactoryResult::BadBuilding;
			}
			if (static_cast<uint32>(Command.Args[3]) >= static_cast<uint32>(EDirection::Count))
			{
				return EFactoryResult::BadDirection;
			}
			const GridCell Cell = IndexOf(Command.Args[0], Command.Args[1]);
			if (CellEntity[Cell] >= 0)
			{
				return EFactoryResult::Occupied;
			}
			if (Content.GetDef(static_cast<uint32>(Command.Args[2])).bRequiresOre && Ore[Cell] == 0)
			{
				return EFactoryResult::NeedsOre;
			}
			const EntitySlot Slot = Allocate();
			FEntityHeader& Header = Entities.Headers[Slot];
			Header.Cell = Cell;
			Header.Kind = static_cast<KindIndex>(Command.Args[2]);
			Header.Direction = static_cast<uint8>(Command.Args[3]);
			Header.Owner = Command.Player;
			Entities.Recipes[Slot] = FContent::FirstRecipeOf(MachineOf(Slot));
			CellEntity[Cell] = Slot;
			EntityHash.MarkDirty(Slot);
			// The new structure faces what is there, and what faces its cell now faces it
			Relink(Slot);
			RelinkAround(Cell);
			++Placed;
			return EFactoryResult::Done;
		}

		EFactoryResult Remove(const FCommand& Command)
		{
			if (!InBounds(Command.Args[0], Command.Args[1]))
			{
				return EFactoryResult::OutOfBounds;
			}
			const GridCell Cell = IndexOf(Command.Args[0], Command.Args[1]);
			const EntitySlot Slot = CellEntity[Cell];
			if (Slot < 0)
			{
				return EFactoryResult::Empty;
			}
			// The slot goes to the head of the free list, with a new generation so that no old id reaches it
			FEntityHeader& Header = Entities.Headers[Slot];
			Header.Kind = 0;
			Header.Direction = 0;
			Header.Owner = 0;
			Header.Cell = -1;
			++Header.Generation;
			Header.NextFree = Entities.FreeHead;
			Entities.FreeHead = Slot;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				Entities.Stacks[Slot * Stride + Index] = FStack();
			}
			Entities.Progress[Slot] = 0;
			Entities.Recipes[Slot] = 0;
			Entities.Targets[Slot] = -1;
			CellEntity[Cell] = -1;
			EntityHash.MarkDirty(Slot);
			RelinkAround(Cell);
			++Removed;
			return EFactoryResult::Done;
		}

		EFactoryResult SetRecipe(const FCommand& Command)
		{
			if (!InBounds(Command.Args[0], Command.Args[1]))
			{
				return EFactoryResult::OutOfBounds;
			}
			const EntitySlot Slot = CellEntity[IndexOf(Command.Args[0], Command.Args[1])];
			if (Slot < 0)
			{
				return EFactoryResult::Empty;
			}
			// Compared as unsigned inside, so a negative value cannot slip under the upper bound
			if (!FContent::CanWork(MachineOf(Slot), static_cast<uint32>(Command.Args[2])))
			{
				return EFactoryResult::BadRecipe;
			}
			const RecipeIndex Chosen = static_cast<RecipeIndex>(Command.Args[2]);
			if (Entities.Recipes[Slot] == Chosen)
			{
				return EFactoryResult::Done;
			}
			// What it held was made for the other recipe: the stacks are the lines of this one, so they start empty
			Entities.Recipes[Slot] = Chosen;
			Entities.Progress[Slot] = 0;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				Entities.Stacks[Slot * Stride + Index] = FStack();
			}
			EntityHash.MarkDirty(Slot);
			return EFactoryResult::Done;
		}

		// A slot for a new structure: the most recently freed one, or a new one at the end
		EntitySlot Allocate()
		{
			if (Entities.FreeHead >= 0)
			{
				const EntitySlot Slot = Entities.FreeHead;
				Entities.FreeHead = Entities.Headers[Slot].NextFree;
				Entities.Headers[Slot].NextFree = -1;
				return Slot;
			}
			const EntitySlot Slot = Entities.AddSlot(Stride);
			EntityHash.Grow(Entities.Num());
			return Slot;
		}

		// The cell a building faces, or -1 off the map
		[[nodiscard]] static GridCell Ahead(GridCell Index, uint8 Direction)
		{
			const int32 X = Index % Width;
			const int32 Y = Index / Width;
			switch (static_cast<EDirection>(Direction))
			{
				case EDirection::East:
					return InBounds(X + 1, Y) ? IndexOf(X + 1, Y) : -1;
				case EDirection::North:
					return InBounds(X, Y - 1) ? IndexOf(X, Y - 1) : -1;
				case EDirection::West:
					return InBounds(X - 1, Y) ? IndexOf(X - 1, Y) : -1;
				default:
					return InBounds(X, Y + 1) ? IndexOf(X, Y + 1) : -1;
			}
		}

		// Works out which slot a structure faces: the one on the cell ahead of it, if any
		void Relink(EntitySlot Slot)
		{
			const GridCell Next = Ahead(Entities.Headers[Slot].Cell, Entities.Headers[Slot].Direction);
			Entities.Targets[Slot] = Next < 0 ? -1 : CellEntity[Next];
		}

		// Works out again what the structures on the four cells around a cell face, after a structure was placed or taken down on it
		void RelinkAround(GridCell Cell)
		{
			for (uint8 Direction = 0; Direction < static_cast<uint8>(EDirection::Count); ++Direction)
			{
				const GridCell Near = Ahead(Cell, Direction);
				if (Near >= 0 && CellEntity[Near] >= 0)
				{
					Relink(CellEntity[Near]);
				}
			}
		}

		// The row of a structure's kind and its machine: the slot must be taken
		[[nodiscard]] const FStructureDef& DefOf(EntitySlot Slot) const { return Content.GetDef(Entities.Headers[Slot].Kind); }

		[[nodiscard]] const FMachineParams& MachineOf(EntitySlot Slot) const { return Content.GetMachine(DefOf(Slot)); }

		// The index in Stacks of the stack among Count stacks from First of a slot that an item would go into: the first of its kind with room under Limit, or else
		// the first empty one; -1 when there is none
		[[nodiscard]] int32 FindStack(EntitySlot Slot, int32 First, int32 Count, ItemIndex Item, uint8 Limit) const
		{
			const ItemCount Room = Content.StackLimit(Item, Limit);
			int32 Empty = -1;
			for (int32 Index = First; Index < First + Count; ++Index)
			{
				const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
				if (Stack.Item == Item && Stack.Count < Room)
				{
					return Slot * Stride + Index;
				}
				if (Stack.Item == 0 && Empty < 0)
				{
					Empty = Slot * Stride + Index;
				}
			}
			return Empty;
		}

		// The stack of a taken slot that an item taken in from outside would go into, or -1: none when the machine does not take that item or it has no room
		[[nodiscard]] int32 InputStackFor(EntitySlot Slot, ItemIndex Item) const
		{
			const FMachineParams& Machine = MachineOf(Slot);
			if (Machine.InputSlots == 0)
			{
				return -1;
			}
			if (Machine.NumRecipes == 0)
			{
				return FindStack(Slot, 0, Machine.InputSlots, Item, Machine.InputLimit);
			}
			// The stack of a recipe's line is for its item alone, and the stacks beyond its lines are not used
			const RecipeIndex Chosen = Entities.Recipes[Slot];
			const FRecipe& Recipe = Content.GetRecipe(Chosen);
			for (int32 Index = 0; Index < Recipe.NumInputs; ++Index)
			{
				if (Content.BoundItem(Machine, Chosen, Index) == Item)
				{
					return Entities.Stacks[Slot * Stride + Index].Count < Content.StackLimit(Item, Machine.InputLimit) ? Slot * Stride + Index : -1;
				}
			}
			return -1;
		}

		// Whether every output stack of a machine that works has room for the amount its recipe makes
		[[nodiscard]] bool HasRoomForOutputs(EntitySlot Slot, const FMachineParams& Machine, const FRecipe& Recipe) const
		{
			for (int32 Line = 0; Line < Recipe.NumOutputs; ++Line)
			{
				const FStack& Stack = Entities.Stacks[Slot * Stride + Machine.InputSlots + Line];
				if (Stack.Count + Recipe.Outputs[Line].Amount > Content.StackLimit(Recipe.Outputs[Line].Item, Machine.OutputLimit))
				{
					return false;
				}
			}
			return true;
		}

		// Whether every input stack of a machine that works holds the amount its recipe takes
		[[nodiscard]] bool HasInputs(EntitySlot Slot, const FRecipe& Recipe) const
		{
			for (int32 Line = 0; Line < Recipe.NumInputs; ++Line)
			{
				if (Entities.Stacks[Slot * Stride + Line].Count < Recipe.Inputs[Line].Amount)
				{
					return false;
				}
			}
			return true;
		}

		// Puts one item on a stack found by one of the above, which is of that item or empty
		void Put(EntitySlot Slot, int32 Stack, ItemIndex Item)
		{
			Entities.Stacks[Stack].Item = Item;
			++Entities.Stacks[Stack].Count;
			EntityHash.MarkDirty(Slot);
		}

		// The first stack of a machine that holds something it would hand on: the output stacks, or the input stacks when it has no output ones. -1 when empty.
		[[nodiscard]] int32 HandOnStack(EntitySlot Slot) const
		{
			const FMachineParams& Machine = MachineOf(Slot);
			const int32 First = Machine.OutputSlots == 0 ? 0 : Machine.InputSlots;
			const int32 Last = Machine.OutputSlots == 0 ? Machine.InputSlots : Machine.Stacks();
			for (int32 Index = First; Index < Last; ++Index)
			{
				if (Entities.Stacks[Slot * Stride + Index].Count > 0)
				{
					return Slot * Stride + Index;
				}
			}
			return -1;
		}

		// Whether the machine in Target takes this item now. A relay is judged apart from this, as the moves are collected.
		[[nodiscard]] bool TakesNow(EntitySlot Target, ItemIndex Item) const { return InputStackFor(Target, Item) >= 0; }

		// Hands the item to the machine in Target, which must take it
		void Give(EntitySlot Target, ItemIndex Item)
		{
			Put(Target, InputStackFor(Target, Item), Item);
			if (MachineOf(Target).IsStore())
			{
				++Delivered;
			}
		}

		void HandOn()
		{
			// A relay is free when it has room as the move begins, so the moves onto relays are collected first and made after, the sources being emptied with
			// them. Any other machine has no such question and fills at once.
			TArray<EntitySlot> Sources;
			TArray<int32> SourceStacks;
			TArray<EntitySlot> Targets;
			TArray<ItemIndex> Items;
			TArray<uint8> Claimed;
			Claimed.Reserve(Entities.Num());
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Claimed.Add(0);
			}
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind == 0)
				{
					continue;
				}
				const FMachineParams& Machine = MachineOf(Slot);
				if (Machine.HandOnInterval == 0 || Tick % Machine.HandOnInterval != 0)
				{
					continue;
				}
				const EntitySlot Target = Entities.Targets[Slot];
				const int32 From = HandOnStack(Slot);
				if (Target < 0 || From < 0)
				{
					continue;
				}
				const ItemIndex Item = Entities.Stacks[From].Item;
				if (MachineOf(Target).IsRelay())
				{
					if (Claimed[Target] == 0 && InputStackFor(Target, Item) >= 0)
					{
						Claimed[Target] = 1;
						Sources.Add(Slot);
						SourceStacks.Add(From);
						Targets.Add(Target);
						Items.Add(Item);
					}
				}
				else if (TakesNow(Target, Item))
				{
					Give(Target, Item);
					Sources.Add(Slot);
					SourceStacks.Add(From);
					Targets.Add(-1);
					Items.Add(Item);
				}
			}
			for (int32 Move = 0; Move < Sources.Num(); ++Move)
			{
				if (Targets[Move] >= 0)
				{
					Put(Targets[Move], InputStackFor(Targets[Move], Items[Move]), Items[Move]);
				}
				FStack& Stack = Entities.Stacks[SourceStacks[Move]];
				--Stack.Count;
				Stack.Item = Stack.Count == 0 ? 0 : Stack.Item;
				EntityHash.MarkDirty(Sources[Move]);
			}
		}

		void Work()
		{
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind == 0)
				{
					continue;
				}
				const FMachineParams& Machine = MachineOf(Slot);
				const FRecipe* Recipe = Content.FindRecipe(Entities.Recipes[Slot]);
				if (Recipe == nullptr)
				{
					continue;
				}
				uint8& Progress = Entities.Progress[Slot];
				if (Progress > 0)
				{
					EntityHash.MarkDirty(Slot);
					++Progress;
					if (Progress >= Recipe->Ticks)
					{
						// A batch only starts with room for its outputs, which nothing else fills, but a loaded state need not have been made that way: it waits
						if (!HasRoomForOutputs(Slot, Machine, *Recipe))
						{
							--Progress;
						}
						else
						{
							Progress = 0;
							uint32 Made = 0;
							for (int32 Line = 0; Line < Recipe->NumOutputs; ++Line)
							{
								FStack& Stack = Entities.Stacks[Slot * Stride + Machine.InputSlots + Line];
								Stack.Item = Recipe->Outputs[Line].Item;
								Stack.Count = static_cast<ItemCount>(Stack.Count + Recipe->Outputs[Line].Amount);
								Made += Recipe->Outputs[Line].Amount;
							}
							if (Machine.InputSlots == 0)
							{
								Mined += Made;
							}
							else
							{
								Produced += Made;
							}
						}
					}
				}
				// A batch starts when there are the inputs to take and room for the outputs
				if (Progress == 0 && HasInputs(Slot, *Recipe) && HasRoomForOutputs(Slot, Machine, *Recipe))
				{
					EntityHash.MarkDirty(Slot);
					for (int32 Line = 0; Line < Recipe->NumInputs; ++Line)
					{
						FStack& Stack = Entities.Stacks[Slot * Stride + Line];
						Stack.Count = static_cast<ItemCount>(Stack.Count - Recipe->Inputs[Line].Amount);
						Stack.Item = Stack.Count == 0 ? 0 : Stack.Item;
					}
					Progress = 1;
				}
			}
		}

		// What the kinds are and do; immutable, with its hash taken once. Part of the hash and of the saves through that hash.
		FContent Content;
		uint64 ContentHash = 0;
		// How many stacks each slot keeps room for: the most any machine of the content has
		int32 Stride = 0;
		// The terrain: one value per cell, 1 where there is ore
		TArray<uint8> Ore;
		// Which slot stands on each cell, or -1: derived from the headers, so neither saved nor hashed
		TArray<EntitySlot> CellEntity;
		FEntities Entities;
		uint64 TerrainHash = 0;
		// The sum of the slots' hashes with its cache and marks; mutable because Hash() is const and only refreshes a cache. Every write to a slot marks it.
		mutable FIncrementalHash EntityHash;
		FPcg32 Rng;
		uint32 Tick = 0;
		uint32 Placed = 0;
		uint32 Removed = 0;
		uint32 Refused = 0;
		uint32 Mined = 0;
		uint32 Delivered = 0;
		uint32 Produced = 0;
	};
} // namespace DFSim
