// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Hash/IncrementalHash.h"
#include "Hash/StateHasher.h"
#include "Lockstep/Simulation.h"
#include "Random/Pcg32.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	enum class EBuilding : uint8
	{
		None = 0,
		Belt,
		Miner,
		Furnace,
		Chest,
		Count
	};

	// The way a building faces; belts carry items that way
	enum class EDirection : uint8
	{
		East = 0,
		North,
		West,
		South,
		Count
	};

	// What travels on belts and is stored in chests
	enum class EItem : uint8
	{
		None = 0,
		Ore,
		Plate,
		Count
	};

	// The Type of the commands the factory understands. Args are listed per command; anything else is refused.
	enum class EFactoryCommand : uint16
	{
		// X, Y, EBuilding, EDirection: build on an empty tile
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

		// What stands on it; Direction and Owner are zero while there is nothing
		uint8 Building = 0;
		uint8 Direction = 0;

		// The player who built it
		uint16 Owner = 0;

		// On a belt: the item it carries, if any (one at a time)
		uint8 Item = 0;

		// In a chest: how many ore and how many plates it holds
		uint32 Count = 0;
		uint32 Plates = 0;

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
		int32 Index = -1;
		uint32 Generation = 0;

		[[nodiscard]] bool IsValid() const { return Index >= 0; }
	};

	// What every structure has: where it stands, what it is and who built it. A slot that holds nothing has no kind, is on the list of free slots through NextFree
	// and keeps its generation.
	struct FEntityHeader
	{
		uint32 Generation = 0;
		int32 Cell = -1;
		int32 NextFree = -1;
		uint8 Kind = 0;
		uint8 Direction = 0;
		uint16 Owner = 0;
	};

	// The state of the structures that store items: how many ore and how many plates a chest holds
	struct FChestState
	{
		uint32 Count = 0;
		uint32 Plates = 0;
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
	// A tick first carries out the commands, then moves the items, lets the miners produce and the furnaces smelt, each going through the slots in order:
	//  - Every MoveInterval ticks each belt hands its item to the structure it faces: a belt that holds nothing, or a chest
	//    with room. Whether a belt is free is judged on how the belts stood when the move began, so a full line does
	//    not shift as one: only the item at its head leaves and the gap travels back along the belt. When several belts
	//    face the same free belt the one with the lowest slot wins and the others wait.
	//  - Every MineInterval ticks each miner puts one ore on the structure it faces, if that is a belt that holds nothing, a
	//    chest with room or a furnace that is not full; otherwise it skips that turn.
	//  - A furnace takes ore only. It starts a batch when it has ore and room for the plate, turns one ore into one
	//    plate in SmeltTicks ticks and, with the belts' moves, passes plates on to the structure it faces like a belt does.
	// A chest takes any item and counts each kind; nothing leaves it yet.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same.
	class FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 5;
		static constexpr int32 Width = 32;
		static constexpr int32 Height = 32;
		static constexpr int32 TileCount = Width * Height;

		// Ore comes in deposits of a diamond of this radius around a few random tiles
		static constexpr int32 DepositCount = 8;
		static constexpr int32 DepositRadius = 2;

		// Ticks between two moves of the items on belts, and between two outputs of a miner
		static constexpr uint32 MoveInterval = 4;
		static constexpr uint32 MineInterval = 16;

		// A chest holds this many items and then takes no more
		static constexpr uint32 MaxStored = 1000000;

		// The furnace: ticks to smelt one ore, and how much ore and how many plates it holds
		static constexpr uint8 SmeltTicks = 32;
		static constexpr uint8 FurnaceInputMax = 4;
		static constexpr uint8 FurnaceOutputMax = 4;

		explicit FFactorySimulation(uint64 Seed)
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

		// What is on a cell: the terrain and the structure that stands there, if any
		[[nodiscard]] FTile GetTile(int32 X, int32 Y) const
		{
			const int32 Cell = IndexOf(X, Y);
			FTile Tile;
			Tile.Ore = Ore[Cell];
			const int32 Slot = CellEntity[Cell];
			if (Slot >= 0)
			{
				const FEntityHeader& Header = Entities.Headers[Slot];
				Tile.Building = Header.Kind;
				Tile.Direction = Header.Direction;
				Tile.Owner = Header.Owner;
				Tile.Item = Entities.BeltItems[Slot];
				Tile.Count = Entities.Chests[Slot].Count;
				Tile.Plates = Entities.Chests[Slot].Plates;
				Tile.Input = Entities.Furnaces[Slot].Input;
				Tile.Progress = Entities.Furnaces[Slot].Progress;
				Tile.Output = Entities.Furnaces[Slot].Output;
			}
			return Tile;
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
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Count += Entities.BeltItems[Slot] != 0 ? 1 : 0;
			}
			return Count;
		}

		[[nodiscard]] int32 CountBuildings() const
		{
			int32 Count = 0;
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Count += Entities.Headers[Slot].Kind != static_cast<uint8>(EBuilding::None) ? 1 : 0;
			}
			return Count;
		}

		// Puts an item on an empty belt without any rule or command, for tests and tools that need a world in a given
		// state. It is not something a player can do: the game itself never calls it. False when there is no empty belt.
		[[nodiscard]] bool Inject(int32 X, int32 Y, EItem Item)
		{
			if (!InBounds(X, Y) || Item == EItem::None || Item >= EItem::Count)
			{
				return false;
			}
			const int32 Slot = CellEntity[IndexOf(X, Y)];
			if (Slot < 0 || Entities.Headers[Slot].Kind != static_cast<uint8>(EBuilding::Belt) || Entities.BeltItems[Slot] != 0)
			{
				return false;
			}
			Entities.BeltItems[Slot] = static_cast<uint8>(Item);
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
			if (Tick % MoveInterval == 0)
			{
				MoveItems();
			}
			if (Tick % MineInterval == 0)
			{
				Mine();
			}
			Smelt();
			++Tick;
		}

		// The hash of the state: the counters, the terrain, the head of the free list and the sum of a hash of each slot. The slots that changed since the last
		// call are marked as they change, and only those are hashed (see FIncrementalHash), so the cost follows what happened and not the size of the world. The
		// cache lives in a mutable member: the result is the same as HashFromScratch, but two calls must not overlap on different threads.
		[[nodiscard]] uint64 Hash() const override
		{
			const uint64 SlotSum = EntityHash.Refresh([this](int32 Slot) { return HashSlot(Slot); }, [this](int32 Slot) { PrefetchSlot(Slot); });
			return Combine(SlotSum);
		}

		// The same hash computed over every slot, ignoring and leaving alone the marks: for tests and tools that check the incremental one
		[[nodiscard]] uint64 HashFromScratch() const
		{
			uint64 SlotSum = 0;
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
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
			Out.WriteU32(static_cast<uint32>(Entities.FreeHead));
			Out.WriteU32(static_cast<uint32>(Entities.Num()));
			for (int32 Cell = 0; Cell < TileCount; ++Cell)
			{
				Out.WriteU8(Ore[Cell]);
			}
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				const FEntityHeader& Header = Entities.Headers[Slot];
				Out.WriteU32(Header.Generation);
				Out.WriteU32(static_cast<uint32>(Header.Cell));
				Out.WriteU32(static_cast<uint32>(Header.NextFree));
				Out.WriteU8(Header.Kind);
				Out.WriteU8(Header.Direction);
				Out.WriteU16(Header.Owner);
				Out.WriteU8(Entities.BeltItems[Slot]);
				Out.WriteU32(Entities.Chests[Slot].Count);
				Out.WriteU32(Entities.Chests[Slot].Plates);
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
			const int32 LoadedFreeHead = static_cast<int32>(In.ReadU32());
			const uint32 SlotCount = In.ReadU32();
			// The increment of a generator is always odd, and there is at most one structure to a cell, so never more slots than cells
			if (In.bFailed || (LoadedInc & 1) == 0 || SlotCount > static_cast<uint32>(TileCount))
			{
				return false;
			}
			TArray<uint8> LoadedOre;
			LoadedOre.Reserve(TileCount);
			for (int32 Cell = 0; Cell < TileCount; ++Cell)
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
			for (int32 Cell = 0; Cell < TileCount; ++Cell)
			{
				LoadedCells.Add(-1);
			}
			int32 FreeSlots = 0;
			for (int32 Slot = 0; Slot < static_cast<int32>(SlotCount); ++Slot)
			{
				(void)Loaded.AddSlot();
				FEntityHeader& Header = Loaded.Headers[Slot];
				Header.Generation = In.ReadU32();
				Header.Cell = static_cast<int32>(In.ReadU32());
				Header.NextFree = static_cast<int32>(In.ReadU32());
				Header.Kind = In.ReadU8();
				Header.Direction = In.ReadU8();
				Header.Owner = In.ReadU16();
				Loaded.BeltItems[Slot] = In.ReadU8();
				Loaded.Chests[Slot].Count = In.ReadU32();
				Loaded.Chests[Slot].Plates = In.ReadU32();
				Loaded.Furnaces[Slot].Input = In.ReadU8();
				Loaded.Furnaces[Slot].Progress = In.ReadU8();
				Loaded.Furnaces[Slot].Output = In.ReadU8();
				if (In.bFailed || !IsConsistent(Loaded, Slot, LoadedOre))
				{
					return false;
				}
				if (Header.Kind == static_cast<uint8>(EBuilding::None))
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
			for (int32 Slot = LoadedFreeHead; Slot != -1; Slot = Loaded.Headers[Slot].NextFree)
			{
				if (Slot < 0 || Slot >= static_cast<int32>(SlotCount) || Loaded.Headers[Slot].Kind != static_cast<uint8>(EBuilding::None) || Seen[Slot] != 0)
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
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind != static_cast<uint8>(EBuilding::None))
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
		// have the component keeps it zero). Targets is derived: the slot each structure faces, or -1.
		struct FEntities
		{
			TArray<FEntityHeader> Headers;
			TArray<uint8> BeltItems;
			TArray<FChestState> Chests;
			TArray<FFurnaceState> Furnaces;
			TArray<int32> Targets;

			// The head of the list of free slots, or -1
			int32 FreeHead = -1;

			[[nodiscard]] int32 Num() const { return Headers.Num(); }

			// Appends an empty slot, which is not on the free list, and returns it
			int32 AddSlot()
			{
				Headers.Add(FEntityHeader());
				BeltItems.Add(0);
				Chests.Add(FChestState());
				Furnaces.Add(FFurnaceState());
				Targets.Add(-1);
				return Headers.Num() - 1;
			}
		};

		// The hash of the counters together with the terrain, the free list and the sum of the slots' hashes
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
			Hasher.AddU64(TerrainHash);
			Hasher.AddI32(Entities.FreeHead);
			Hasher.AddU32(static_cast<uint32>(Entities.Num()));
			Hasher.AddU64(SlotSum);
			return Hasher.Finish();
		}

		// The terrain never changes after the world is made or loaded, so it is hashed then and not at every call
		[[nodiscard]] static uint64 HashTerrain(const TArray<uint8>& Terrain)
		{
			FStateHasher Hasher;
			for (int32 Cell = 0; Cell < Terrain.Num(); ++Cell)
			{
				Hasher.AddU8(Terrain[Cell]);
			}
			return Hasher.Finish();
		}

		// The hash of one slot and which it is: every field, free slots too (their generation and the free list are state), packed into four words and mixed
		// with three wide multiplies
		[[nodiscard]] uint64 HashSlot(int32 Slot) const
		{
			const FEntityHeader& Header = Entities.Headers[Slot];
			const uint64 Word0 = static_cast<uint64>(static_cast<uint32>(Slot)) | static_cast<uint64>(Header.Kind) << 32 | static_cast<uint64>(Header.Direction) << 40
				| static_cast<uint64>(Entities.BeltItems[Slot]) << 48 | static_cast<uint64>(Entities.Furnaces[Slot].Input) << 56;
			const uint64 Word1 = static_cast<uint64>(Header.Owner) | static_cast<uint64>(Entities.Furnaces[Slot].Progress) << 16 | static_cast<uint64>(Entities.Furnaces[Slot].Output) << 24
				| static_cast<uint64>(static_cast<uint32>(Header.NextFree)) << 32;
			const uint64 Word2 = static_cast<uint64>(Entities.Chests[Slot].Count) | static_cast<uint64>(Entities.Chests[Slot].Plates) << 32;
			const uint64 Word3 = static_cast<uint64>(Header.Generation) | static_cast<uint64>(static_cast<uint32>(Header.Cell)) << 32;
			const uint64 First = FoldedMultiply(Word0 ^ 0xa0761d6478bd642fULL, Word1 ^ 0xe7037ed1a0b428dbULL);
			const uint64 Second = FoldedMultiply(Word2 ^ 0x8ebc6af09c88c6e3ULL, Word3 ^ 0x589965cc75374cc3ULL);
			return FoldedMultiply(First ^ 0x1d8e4e27c47d124fULL, Second ^ 0xeb44accab455d165ULL);
		}

		// Starts the read of what HashSlot will read of a slot
		void PrefetchSlot(int32 Slot) const
		{
			Prefetch(&Entities.Headers[Slot]);
			Prefetch(&Entities.BeltItems[Slot]);
			Prefetch(&Entities.Chests[Slot]);
			Prefetch(&Entities.Furnaces[Slot]);
		}

		// What a saved slot may hold. A free slot holds nothing but its generation and its place on the free list. A taken one is on a cell of the map and not
		// on the free list, and holds known values only: a miner only on ore, an item only on a belt, stock only in a chest, ore, progress and plates only in
		// a furnace and no more than it can hold, so that one state has exactly one set of bytes.
		[[nodiscard]] static bool IsConsistent(const FEntities& Loaded, int32 Slot, const TArray<uint8>& Terrain)
		{
			const FEntityHeader& Header = Loaded.Headers[Slot];
			const uint8 Item = Loaded.BeltItems[Slot];
			const FChestState& Chest = Loaded.Chests[Slot];
			const FFurnaceState& Furnace = Loaded.Furnaces[Slot];
			if (Header.Kind >= static_cast<uint8>(EBuilding::Count) || Header.Direction >= static_cast<uint8>(EDirection::Count) || Item >= static_cast<uint8>(EItem::Count))
			{
				return false;
			}
			if (Item != 0 && Header.Kind != static_cast<uint8>(EBuilding::Belt))
			{
				return false;
			}
			if ((Chest.Count != 0 || Chest.Plates != 0) && Header.Kind != static_cast<uint8>(EBuilding::Chest))
			{
				return false;
			}
			if (Chest.Count > MaxStored || Chest.Plates > MaxStored)
			{
				return false;
			}
			if ((Furnace.Input != 0 || Furnace.Progress != 0 || Furnace.Output != 0) && Header.Kind != static_cast<uint8>(EBuilding::Furnace))
			{
				return false;
			}
			if (Furnace.Input > FurnaceInputMax || Furnace.Progress >= SmeltTicks || Furnace.Output > FurnaceOutputMax)
			{
				return false;
			}
			if (Header.Kind == static_cast<uint8>(EBuilding::None))
			{
				return Header.Direction == 0 && Header.Owner == 0 && Header.Cell == -1;
			}
			if (Header.NextFree != -1 || Header.Cell < 0 || Header.Cell >= TileCount)
			{
				return false;
			}
			return Header.Kind != static_cast<uint8>(EBuilding::Miner) || Terrain[Header.Cell] == 1;
		}

		EFactoryResult Place(const FCommand& Command)
		{
			if (!InBounds(Command.Args[0], Command.Args[1]))
			{
				return EFactoryResult::OutOfBounds;
			}
			// Compared as unsigned so a negative value cannot slip under the upper bound
			if (static_cast<uint32>(Command.Args[2]) == 0 || static_cast<uint32>(Command.Args[2]) >= static_cast<uint32>(EBuilding::Count))
			{
				return EFactoryResult::BadBuilding;
			}
			if (static_cast<uint32>(Command.Args[3]) >= static_cast<uint32>(EDirection::Count))
			{
				return EFactoryResult::BadDirection;
			}
			const int32 Cell = IndexOf(Command.Args[0], Command.Args[1]);
			if (CellEntity[Cell] >= 0)
			{
				return EFactoryResult::Occupied;
			}
			if (Command.Args[2] == static_cast<int32>(EBuilding::Miner) && Ore[Cell] == 0)
			{
				return EFactoryResult::NeedsOre;
			}
			const int32 Slot = Allocate();
			FEntityHeader& Header = Entities.Headers[Slot];
			Header.Cell = Cell;
			Header.Kind = static_cast<uint8>(Command.Args[2]);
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
			const int32 Cell = IndexOf(Command.Args[0], Command.Args[1]);
			const int32 Slot = CellEntity[Cell];
			if (Slot < 0)
			{
				return EFactoryResult::Empty;
			}
			// The slot goes to the head of the free list, with a new generation so that no old id reaches it
			FEntityHeader& Header = Entities.Headers[Slot];
			Header.Kind = static_cast<uint8>(EBuilding::None);
			Header.Direction = 0;
			Header.Owner = 0;
			Header.Cell = -1;
			++Header.Generation;
			Header.NextFree = Entities.FreeHead;
			Entities.FreeHead = Slot;
			Entities.BeltItems[Slot] = 0;
			Entities.Chests[Slot] = FChestState();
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
				const int32 Slot = Entities.FreeHead;
				Entities.FreeHead = Entities.Headers[Slot].NextFree;
				Entities.Headers[Slot].NextFree = -1;
				return Slot;
			}
			const int32 Slot = Entities.AddSlot();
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
		void Relink(int32 Slot)
		{
			const int32 Next = Ahead(Entities.Headers[Slot].Cell, Entities.Headers[Slot].Direction);
			Entities.Targets[Slot] = Next < 0 ? -1 : CellEntity[Next];
		}

		// Works out again what the structures on the four cells around a cell face, after a structure was placed or taken down on it
		void RelinkAround(int32 Cell)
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

		[[nodiscard]] bool IsBelt(int32 Slot) const { return Entities.Headers[Slot].Kind == static_cast<uint8>(EBuilding::Belt); }

		// Whether a chest or a furnace in Target takes this item now; belts are judged apart, as the moves are collected
		[[nodiscard]] bool TakesNow(int32 Target, uint8 Item) const
		{
			const uint8 Kind = Entities.Headers[Target].Kind;
			if (Kind == static_cast<uint8>(EBuilding::Chest))
			{
				return (Item == static_cast<uint8>(EItem::Ore) ? Entities.Chests[Target].Count : Entities.Chests[Target].Plates) < MaxStored;
			}
			return Kind == static_cast<uint8>(EBuilding::Furnace) && Item == static_cast<uint8>(EItem::Ore) && Entities.Furnaces[Target].Input < FurnaceInputMax;
		}

		// Hands the item to the chest or furnace in Target, which must take it
		void Give(int32 Target, uint8 Item)
		{
			EntityHash.MarkDirty(Target);
			if (Entities.Headers[Target].Kind == static_cast<uint8>(EBuilding::Furnace))
			{
				++Entities.Furnaces[Target].Input;
				return;
			}
			if (Item == static_cast<uint8>(EItem::Ore))
			{
				++Entities.Chests[Target].Count;
			}
			else
			{
				++Entities.Chests[Target].Plates;
			}
			++Delivered;
		}

		void MoveItems()
		{
			// A belt is free when it holds nothing as the move begins, so the moves onto belts are collected first and
			// made after, the sources being cleared with them. A chest or furnace has no such question and fills at once.
			TArray<int32> Sources;
			TArray<int32> Targets;
			TArray<uint8> Items;
			TArray<uint8> Claimed;
			Claimed.Reserve(Entities.Num());
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				Claimed.Add(0);
			}
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				const uint8 Kind = Entities.Headers[Slot].Kind;
				uint8 Item = 0;
				if (Kind == static_cast<uint8>(EBuilding::Belt))
				{
					Item = Entities.BeltItems[Slot];
				}
				else if (Kind == static_cast<uint8>(EBuilding::Furnace) && Entities.Furnaces[Slot].Output > 0)
				{
					Item = static_cast<uint8>(EItem::Plate);
				}
				if (Item == 0)
				{
					continue;
				}
				const int32 Target = Entities.Targets[Slot];
				if (Target < 0)
				{
					continue;
				}
				if (IsBelt(Target) && Entities.BeltItems[Target] == 0 && Claimed[Target] == 0)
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
				if (IsBelt(Sources[Move]))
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
			const uint8 OreItem = static_cast<uint8>(EItem::Ore);
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind != static_cast<uint8>(EBuilding::Miner))
				{
					continue;
				}
				const int32 Target = Entities.Targets[Slot];
				if (Target < 0)
				{
					continue;
				}
				if (IsBelt(Target) && Entities.BeltItems[Target] == 0)
				{
					Entities.BeltItems[Target] = OreItem;
					EntityHash.MarkDirty(Target);
					++Mined;
				}
				else if (TakesNow(Target, OreItem))
				{
					Give(Target, OreItem);
					++Mined;
				}
			}
		}

		void Smelt()
		{
			for (int32 Slot = 0; Slot < Entities.Num(); ++Slot)
			{
				if (Entities.Headers[Slot].Kind != static_cast<uint8>(EBuilding::Furnace))
				{
					continue;
				}
				FFurnaceState& Furnace = Entities.Furnaces[Slot];
				if (Furnace.Progress > 0)
				{
					EntityHash.MarkDirty(Slot);
					++Furnace.Progress;
					if (Furnace.Progress >= SmeltTicks)
					{
						Furnace.Progress = 0;
						++Furnace.Output;
						++Smelted;
					}
				}
				// A batch starts when there is ore and room for its plate
				if (Furnace.Progress == 0 && Furnace.Input > 0 && Furnace.Output < FurnaceOutputMax)
				{
					EntityHash.MarkDirty(Slot);
					--Furnace.Input;
					Furnace.Progress = 1;
				}
			}
		}

		// The terrain: one value per cell, 1 where there is ore
		TArray<uint8> Ore;
		// Which slot stands on each cell, or -1: derived from the headers, so neither saved nor hashed
		TArray<int32> CellEntity;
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
