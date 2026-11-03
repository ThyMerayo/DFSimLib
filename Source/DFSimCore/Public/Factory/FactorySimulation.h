// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryContent.h"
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
		Remove = 2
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
		UnknownCommand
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

		// On a belt: the runtime index of the item it carries, 0 if none (one at a time)
		ItemIndex Item = 0;

		// In a chest: how many items it holds in all (GetStored says how many of one item)
		uint32 Stored = 0;

		// In a furnace: the ore waiting, how far along the batch being smelted is (zero: none) and the plates waiting
		// to go out
		uint8 Input = 0;
		uint8 Progress = 0;
		uint8 Output = 0;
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

	// One stack of a storage: the runtime index of the item (0 when the stack is empty) and how many there are, up to the stack size of the item
	struct FStack
	{
		ItemIndex Item = 0;
		ItemCount Count = 0;
	};

	// The state of a furnace: the ore waiting, how far along the batch being smelted is (zero: none) and the plates waiting to go out
	struct FFurnaceState
	{
		uint8 Input = 0;
		uint8 Progress = 0;
		uint8 Output = 0;
	};

	// The factory on a tile grid, made of entities. Everything is integers: structures are addressed by column and row when a player acts on them, never by
	// position, so there is nothing to round. This holds the world, the rules of building and how items move; what the machines make out of them comes on top.
	//
	// The terrain (the ore) is one value per cell and never changes. Every structure is an entity: a slot in dense arrays, with a header (kind, facing, owner
	// and cell) and, in arrays of their own indexed by the same slot, the state of the components a kind has (the item on a belt, the stock of a chest, the
	// batch of a furnace). A slot is found again by its slot and generation (FEntityId); a slot freed by taking a structure down goes on a list of free
	// slots, the next building to be placed takes the slot most recently freed, and the list is part of the saved state, so every peer gives the same slot
	// to the same building. Three things are derived and neither saved nor hashed: the grid that says which slot stands on each cell, and for each structure
	// the slot it faces (its link), both worked out when a structure is placed or taken down, so a tick follows links and looks nothing up on the grid.
	//
	// Items are rows of the table of items of the content, and the state holds their runtime index (0: no item); saves name them by their permanent id.
	//
	// What a kind of structure is and does comes from the content (FContent): a table of kinds, each made of components with their parameters. The simulation
	// never asks which kind a structure is, only which components its row has, and goes through its systems in a fixed order, each through the slots in order:
	//  - Every Interval ticks (of its conduit) a conduit, such as a belt, hands its item to the structure it faces: a conduit that holds nothing, a storage
	//    with room or a producer that takes the item. Whether a conduit is free is judged on how they stood when the move began, so a full line does not shift
	//    as one: only the item at its head leaves and the gap travels back. When several conduits face the same free one the one with the lowest slot wins
	//    and the others wait. A producer hands its outputs on in the same moves, every OutputInterval ticks.
	//  - Every Interval ticks (of its miner) a miner puts one item on the structure it faces, if that takes it as above; otherwise it skips that turn.
	//  - A producer, such as a furnace, takes its input item only, up to InputMax. It starts a batch when it has one and room for the output (up to OutputMax),
	//    and turns it into one output item Ticks ticks later.
	// A storage, such as a chest, has a number of stacks, each of one kind of item and holding at most the stack size of that item. It takes any item that fits
	// in the first stack of its kind with room, or else the first empty stack; nothing leaves it yet.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same. Change the content and its hash changes, so a save made with other
	// content is refused.
	class FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 7;
		static constexpr int32 Width = 32;
		static constexpr int32 Height = 32;
		static constexpr int32 TileCount = Width * Height;

		// Ore comes in deposits of a diamond of this radius around a few random tiles
		static constexpr int32 DepositCount = 8;
		static constexpr int32 DepositRadius = 2;

		// The content must be valid (FContent::Validate): the simulation relies on it and does not check it again
		explicit FFactorySimulation(uint64 Seed, const FContent& InContent = FContent::MakeBase()) : Content(InContent), ContentHash(InContent.Hash()), Stride(InContent.MaxStorageSlots())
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

		[[nodiscard]] static int32 IndexOf(int32 X, int32 Y) { return Y * Width + X; }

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
				Tile.Building = Header.Kind;
				Tile.Direction = Header.Direction;
				Tile.Owner = Header.Owner;
				Tile.Item = Entities.BeltItems[Slot];
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					Tile.Stored += Entities.Stacks[Slot * Stride + Index].Count;
				}
				Tile.Input = Entities.Furnaces[Slot].Input;
				Tile.Progress = Entities.Furnaces[Slot].Progress;
				Tile.Output = Entities.Furnaces[Slot].Output;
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

		// How many items the miners have put out and how many the chests have taken in so far
		[[nodiscard]] uint32 GetMined() const { return Mined; }
		[[nodiscard]] uint32 GetDelivered() const { return Delivered; }

		// How many plates the furnaces have made so far
		[[nodiscard]] uint32 GetSmelted() const { return Smelted; }

		// How many items are on belts now
		[[nodiscard]] int32 CountItemsOnBelts() const
		{
			int32 Count = 0;
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Count += Entities.BeltItems[Slot] != 0 ? 1 : 0;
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

		// Puts an item (a runtime index) on an empty belt without any rule or command, for tests and tools that need a world in a given
		// state. It is not something a player can do: the game itself never calls it. False when there is no empty belt or no such item.
		[[nodiscard]] bool Inject(int32 X, int32 Y, uint32 Item)
		{
			if (!InBounds(X, Y) || !Content.IsItem(Item))
			{
				return false;
			}
			const EntitySlot Slot = CellEntity[IndexOf(X, Y)];
			if (Slot < 0 || !HasConduit(Slot) || Entities.BeltItems[Slot] != 0)
			{
				return false;
			}
			Entities.BeltItems[Slot] = static_cast<ItemIndex>(Item);
			EntityHash.MarkDirty(Slot);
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
			MoveItems();
			Mine();
			Produce();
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
			Out.WriteU32(Smelted);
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
				Out.WriteU16(IdOfItem(Entities.BeltItems[Slot]));
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
					Out.WriteU16(IdOfItem(Stack.Item));
					Out.WriteU16(Stack.Count);
				}
				Out.WriteU8(Entities.Furnaces[Slot].Input);
				Out.WriteU8(Entities.Furnaces[Slot].Progress);
				Out.WriteU8(Entities.Furnaces[Slot].Output);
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
			const uint32 LoadedSmelted = In.ReadU32();
			const uint64 LoadedContentHash = In.ReadU64();
			const int32 LoadedFreeHead = static_cast<int32>(In.ReadU32());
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
			TArray<int32> LoadedCells;
			LoadedCells.Reserve(TileCount);
			for (GridCell Cell = 0; Cell < TileCount; ++Cell)
			{
				LoadedCells.Add(-1);
			}
			int32 FreeSlots = 0;
			for (EntitySlot Slot = 0; Slot < static_cast<int32>(SlotCount); ++Slot)
			{
				(void)Loaded.AddSlot(Stride);
				FEntityHeader& Header = Loaded.Headers[Slot];
				Header.Generation = In.ReadU32();
				Header.Cell = static_cast<int32>(In.ReadU32());
				Header.NextFree = static_cast<int32>(In.ReadU32());
				// A saved id is mapped to the runtime index of the content it is loaded into, and one that content does not have is refused
				const KindId SavedId = In.ReadU16();
				Header.Kind = static_cast<KindIndex>(Content.FindById(SavedId));
				Header.Direction = In.ReadU8();
				Header.Owner = In.ReadU16();
				// A saved item id is mapped to the runtime index in the same way, and one the content does not have is refused
				const ItemId BeltId = In.ReadU16();
				Loaded.BeltItems[Slot] = static_cast<ItemIndex>(Content.FindItemById(BeltId));
				bool bItemsKnown = BeltId == 0 || Loaded.BeltItems[Slot] != 0;
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					const ItemId StackId = In.ReadU16();
					FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
					Stack.Item = static_cast<ItemIndex>(Content.FindItemById(StackId));
					Stack.Count = In.ReadU16();
					bItemsKnown = bItemsKnown && (StackId == 0 || Stack.Item != 0);
				}
				Loaded.Furnaces[Slot].Input = In.ReadU8();
				Loaded.Furnaces[Slot].Progress = In.ReadU8();
				Loaded.Furnaces[Slot].Output = In.ReadU8();
				if (In.bFailed || !bItemsKnown || (SavedId != 0 && Header.Kind == 0) || !IsConsistent(Loaded, Slot, LoadedOre))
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
				if (Slot < 0 || Slot >= static_cast<int32>(SlotCount) || Loaded.Headers[Slot].Kind != 0 || Seen[Slot] != 0)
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
			Smelted = LoadedSmelted;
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
		// All the slots: the header of each, and for each component the array of what its kind keeps in it, all indexed by slot (a slot whose kind does not
		// have the component keeps it zero), except Stacks, which has Stride entries per slot. Targets is derived: the slot each structure faces, or -1.
		struct FEntities
		{
			TArray<FEntityHeader> Headers;
			TArray<ItemIndex> BeltItems;
			TArray<FStack> Stacks;
			TArray<FFurnaceState> Furnaces;
			TArray<EntitySlot> Targets;

			// The head of the list of free slots, or -1
			int32 FreeHead = -1;

			[[nodiscard]] int32 Num() const { return Headers.Num(); }

			// Appends an empty slot with room for Stride stacks, which is not on the free list, and returns it
			int32 AddSlot(int32 Stride)
			{
				Headers.Add(FEntityHeader());
				BeltItems.Add(0);
				for (int32 Index = 0; Index < Stride; ++Index)
				{
					Stacks.Add(FStack());
				}
				Furnaces.Add(FFurnaceState());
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
			Hasher.AddU32(Smelted);
			Hasher.AddU64(ContentHash);
			Hasher.AddU64(TerrainHash);
			Hasher.AddI32(Entities.FreeHead);
			Hasher.AddU32(static_cast<uint32>(Entities.Num()));
			Hasher.AddU64(SlotSum);
			return Hasher.Finish();
		}

		// The permanent id of an item, 0 for none
		[[nodiscard]] ItemId IdOfItem(ItemIndex Item) const { return Item == 0 ? 0 : Content.GetItem(Item).Id; }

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

		// The hash of one slot and which it is: every field, free slots too (their generation and the free list are state), packed into five words and mixed
		// with four wide multiplies
		[[nodiscard]] uint64 HashSlot(EntitySlot Slot) const
		{
			const FEntityHeader& Header = Entities.Headers[Slot];
			const FFurnaceState& Furnace = Entities.Furnaces[Slot];
			const uint64 Word0 = static_cast<uint64>(static_cast<uint32>(Slot)) | static_cast<uint64>(Header.Kind) << 32 | static_cast<uint64>(Header.Owner) << 48;
			const uint64 Word1 = static_cast<uint64>(Header.Generation) | static_cast<uint64>(static_cast<uint32>(Header.NextFree)) << 32;
			const uint64 Word2 = HashStacks(Slot);
			const uint64 Word3 = static_cast<uint64>(static_cast<uint32>(Header.Cell)) | static_cast<uint64>(Header.Direction) << 32 | static_cast<uint64>(Furnace.Input) << 40
				| static_cast<uint64>(Furnace.Progress) << 48 | static_cast<uint64>(Furnace.Output) << 56;
			const uint64 Word4 = Entities.BeltItems[Slot];
			const uint64 First = FoldedMultiply(Word0 ^ 0xa0761d6478bd642fULL, Word1 ^ 0xe7037ed1a0b428dbULL);
			const uint64 Second = FoldedMultiply(Word2 ^ 0x8ebc6af09c88c6e3ULL, Word3 ^ 0x589965cc75374cc3ULL);
			const uint64 Third = FoldedMultiply(First ^ 0x1d8e4e27c47d124fULL, Second ^ 0xeb44accab455d165ULL);
			return FoldedMultiply(Third ^ 0x2d358dccaa6c78a5ULL, Word4 ^ 0x8bb84b93962eacc9ULL);
		}

		// Starts the read of what HashSlot will read of a slot
		void PrefetchSlot(EntitySlot Slot) const
		{
			Prefetch(&Entities.Headers[Slot]);
			Prefetch(&Entities.BeltItems[Slot]);
			if (Stride > 0)
			{
				Prefetch(&Entities.Stacks[Slot * Stride]);
			}
			Prefetch(&Entities.Furnaces[Slot]);
		}

		// What a saved slot may hold. A free slot holds nothing but its generation and its place on the free list. A taken one is on a cell of the map and not
		// on the free list, and holds known values only: an item only on a conduit, stock only in a storage and within its capacity, a batch only in a producer
		// and within its limits, and a kind that needs ore only on ore, so that one state has exactly one set of bytes.
		[[nodiscard]] bool IsConsistent(const FEntities& Loaded, EntitySlot Slot, const TArray<uint8>& Terrain) const
		{
			const FEntityHeader& Header = Loaded.Headers[Slot];
			const ItemIndex Item = Loaded.BeltItems[Slot];
			const FFurnaceState& Furnace = Loaded.Furnaces[Slot];
			if (Header.Direction >= static_cast<uint8>(EDirection::Count))
			{
				return false;
			}
			// What a storage holds: the stacks it has, each empty or holding some of an item up to the stack size, the empty ones after the others, and no
			// stack beyond its own number. A slot with no storage has all of them empty.
			const FStructureDef* Def = Header.Kind == 0 ? nullptr : &Content.GetDef(Header.Kind);
			const int32 Slots = Def == nullptr || Def->Storage < 0 ? 0 : Content.GetStorage(*Def).Slots;
			bool bEmpty = false;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				const FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
				if (Index >= Slots || Stack.Item == 0)
				{
					if (Stack.Item != 0 || Stack.Count != 0)
					{
						return false;
					}
					bEmpty = true;
				}
				else if (bEmpty || Stack.Count == 0 || Stack.Count > Content.GetItem(Stack.Item).StackSize)
				{
					return false;
				}
			}
			if (Def == nullptr)
			{
				return Header.Direction == 0 && Header.Owner == 0 && Header.Cell == -1 && Item == 0 && Furnace.Input == 0 && Furnace.Progress == 0 && Furnace.Output == 0;
			}
			if (Item != 0 && Def->Conduit < 0)
			{
				return false;
			}
			if (Def->Producer < 0)
			{
				if (Furnace.Input != 0 || Furnace.Progress != 0 || Furnace.Output != 0)
				{
					return false;
				}
			}
			else
			{
				const FProducerParams& Producer = Content.GetProducer(*Def);
				if (Furnace.Input > Producer.InputMax || Furnace.Progress >= Producer.Ticks || Furnace.Output > Producer.OutputMax)
				{
					return false;
				}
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
			Entities.BeltItems[Slot] = 0;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				Entities.Stacks[Slot * Stride + Index] = FStack();
			}
			Entities.Furnaces[Slot] = FFurnaceState();
			Entities.Targets[Slot] = -1;
			CellEntity[Cell] = -1;
			EntityHash.MarkDirty(Slot);
			RelinkAround(Cell);
			++Removed;
			return EFactoryResult::Done;
		}

		// A slot for a new structure: the most recently freed one, or a new one at the end
		int32 Allocate()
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
		[[nodiscard]] static int32 Ahead(int32 Index, uint8 Direction)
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
			const int32 Next = Ahead(Entities.Headers[Slot].Cell, Entities.Headers[Slot].Direction);
			Entities.Targets[Slot] = Next < 0 ? -1 : CellEntity[Next];
		}

		// Works out again what the structures on the four cells around a cell face, after a structure was placed or taken down on it
		void RelinkAround(GridCell Cell)
		{
			for (uint8 Direction = 0; Direction < static_cast<uint8>(EDirection::Count); ++Direction)
			{
				const int32 Near = Ahead(Cell, Direction);
				if (Near >= 0 && CellEntity[Near] >= 0)
				{
					Relink(CellEntity[Near]);
				}
			}
		}

		// The row of a structure's kind: the slot must be taken
		[[nodiscard]] const FStructureDef& DefOf(EntitySlot Slot) const { return Content.GetDef(Entities.Headers[Slot].Kind); }

		[[nodiscard]] bool HasConduit(EntitySlot Slot) const { return Entities.Headers[Slot].Kind != 0 && DefOf(Slot).Conduit >= 0; }

		// The index in Stacks of the stack of a storage that an item would go into: the first of its kind with room, or else the first empty one; -1 when it is
		// full. The empty stacks are all after the others, since nothing leaves a storage.
		[[nodiscard]] int32 StackFor(EntitySlot Slot, ItemIndex Item) const
		{
			const int32 Slots = Content.GetStorage(DefOf(Slot)).Slots;
			const uint32 Size = Content.GetItem(Item).StackSize;
			for (int32 Index = 0; Index < Slots; ++Index)
			{
				const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
				if (Stack.Item == 0 || (Stack.Item == Item && Stack.Count < Size))
				{
					return Slot * Stride + Index;
				}
			}
			return -1;
		}

		// Whether a storage or a producer in Target takes this item now; conduits are judged apart, as the moves are collected
		[[nodiscard]] bool TakesNow(EntitySlot Target, ItemIndex Item) const
		{
			if (Entities.Headers[Target].Kind == 0)
			{
				return false;
			}
			const FStructureDef& Def = DefOf(Target);
			if (Def.Storage >= 0)
			{
				return StackFor(Target, Item) >= 0;
			}
			if (Def.Producer >= 0)
			{
				const FProducerParams& Producer = Content.GetProducer(Def);
				return Item == Producer.Input && Entities.Furnaces[Target].Input < Producer.InputMax;
			}
			return false;
		}

		// Hands the item to the storage or producer in Target, which must take it
		void Give(EntitySlot Target, ItemIndex Item)
		{
			EntityHash.MarkDirty(Target);
			if (DefOf(Target).Producer >= 0)
			{
				++Entities.Furnaces[Target].Input;
				return;
			}
			FStack& Stack = Entities.Stacks[StackFor(Target, Item)];
			Stack.Item = Item;
			++Stack.Count;
			++Delivered;
		}

		void MoveItems()
		{
			// A conduit is free when it holds nothing as the move begins, so the moves onto conduits are collected first and
			// made after, the sources being cleared with them. A storage or producer has no such question and fills at once.
			TArray<int32> Sources;
			TArray<int32> Targets;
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
				const FStructureDef& Def = DefOf(Slot);
				ItemIndex Item = 0;
				if (Def.Conduit >= 0)
				{
					if (Tick % Content.GetConduit(Def).Interval == 0)
					{
						Item = Entities.BeltItems[Slot];
					}
				}
				else if (Def.Producer >= 0)
				{
					const FProducerParams& Producer = Content.GetProducer(Def);
					if (Tick % Producer.OutputInterval == 0 && Entities.Furnaces[Slot].Output > 0)
					{
						Item = Producer.Output;
					}
				}
				if (Item == 0)
				{
					continue;
				}
				const EntitySlot Target = Entities.Targets[Slot];
				if (Target < 0)
				{
					continue;
				}
				if (HasConduit(Target) && Entities.BeltItems[Target] == 0 && Claimed[Target] == 0)
				{
					Claimed[Target] = 1;
					Sources.Add(Slot);
					Targets.Add(Target);
					Items.Add(Item);
				}
				else if (TakesNow(Target, Item))
				{
					Give(Target, Item);
					Sources.Add(Slot);
					Targets.Add(-1);
					Items.Add(Item);
				}
			}
			for (int32 Move = 0; Move < Sources.Num(); ++Move)
			{
				if (Targets[Move] >= 0)
				{
					Entities.BeltItems[Targets[Move]] = Items[Move];
					EntityHash.MarkDirty(Targets[Move]);
				}
				EntityHash.MarkDirty(Sources[Move]);
				if (HasConduit(Sources[Move]))
				{
					Entities.BeltItems[Sources[Move]] = 0;
				}
				else
				{
					--Entities.Furnaces[Sources[Move]].Output;
				}
			}
		}

		void Mine()
		{
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind == 0)
				{
					continue;
				}
				const FStructureDef& Def = DefOf(Slot);
				if (Def.Miner < 0)
				{
					continue;
				}
				const FMinerParams& Miner = Content.GetMiner(Def);
				const EntitySlot Target = Entities.Targets[Slot];
				if (Target < 0 || Tick % Miner.Interval != 0)
				{
					continue;
				}
				const ItemIndex Item = Miner.Item;
				if (HasConduit(Target) && Entities.BeltItems[Target] == 0)
				{
					Entities.BeltItems[Target] = Item;
					EntityHash.MarkDirty(Target);
					++Mined;
				}
				else if (TakesNow(Target, Item))
				{
					Give(Target, Item);
					++Mined;
				}
			}
		}

		void Produce()
		{
			for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind == 0)
				{
					continue;
				}
				const FStructureDef& Def = DefOf(Slot);
				if (Def.Producer < 0)
				{
					continue;
				}
				const FProducerParams& Producer = Content.GetProducer(Def);
				FFurnaceState& Furnace = Entities.Furnaces[Slot];
				if (Furnace.Progress > 0)
				{
					EntityHash.MarkDirty(Slot);
					++Furnace.Progress;
					if (Furnace.Progress >= Producer.Ticks)
					{
						Furnace.Progress = 0;
						++Furnace.Output;
						++Smelted;
					}
				}
				// A batch starts when there is an input and room for its output
				if (Furnace.Progress == 0 && Furnace.Input > 0 && Furnace.Output < Producer.OutputMax)
				{
					EntityHash.MarkDirty(Slot);
					--Furnace.Input;
					Furnace.Progress = 1;
				}
			}
		}

		// What the kinds are and do; immutable, with its hash taken once. Part of the hash and of the saves through that hash.
		FContent Content;
		uint64 ContentHash = 0;
		// How many stacks each slot keeps room for: the most any storage of the content has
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
		uint32 Smelted = 0;
	};
} // namespace DFSim
