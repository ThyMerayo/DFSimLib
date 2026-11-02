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

	// One square of the world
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

	// The factory on a tile grid. Everything is integers: tiles are addressed by column and row, never by position, so
	// there is nothing to round. This holds the world, the rules of building and how items move; what the machines
	// make out of them comes on top.
	//
	// A tick first carries out the commands, then moves the items, lets the miners produce and the furnaces smelt:
	//  - Every MoveInterval ticks each belt hands its item to the tile it faces: a belt that holds nothing, or a chest
	//    with room. Whether a belt is free is judged on how the tiles stood when the move began, so a full line does
	//    not shift as one: only the item at its head leaves and the gap travels back along the belt. When several belts
	//    face the same free belt the one with the lowest index wins and the others wait.
	//  - Every MineInterval ticks each miner puts one ore on the tile it faces, if that is a belt that holds nothing, a
	//    chest with room or a furnace that is not full; otherwise it skips that turn.
	//  - A furnace takes ore only. It starts a batch when it has ore and room for the plate, turns one ore into one
	//    plate in SmeltTicks ticks and, with the belts' moves, passes plates on to the tile it faces like a belt does.
	// A chest takes any item and counts each kind; nothing leaves it yet.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same.
	class FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 4;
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
			Tiles.Reserve(TileCount);
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				Tiles.Add(FTile());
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
							Tiles[IndexOf(CenterX + OffsetX, CenterY + OffsetY)].Ore = 1;
						}
					}
				}
			}
			TileHash.Reset(TileCount);
		}

		[[nodiscard]] static bool InBounds(int32 X, int32 Y) { return X >= 0 && X < Width && Y >= 0 && Y < Height; }

		[[nodiscard]] static int32 IndexOf(int32 X, int32 Y) { return Y * Width + X; }

		[[nodiscard]] const FTile& GetTile(int32 X, int32 Y) const { return Tiles[IndexOf(X, Y)]; }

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
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Count += Tiles[Index].Item != 0 ? 1 : 0;
			}
			return Count;
		}

		[[nodiscard]] int32 CountBuildings() const
		{
			int32 Count = 0;
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Count += Tiles[Index].Building != static_cast<uint8>(EBuilding::None) ? 1 : 0;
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
			FTile& Tile = Tiles[IndexOf(X, Y)];
			if (Tile.Building != static_cast<uint8>(EBuilding::Belt) || Tile.Item != 0)
			{
				return false;
			}
			Tile.Item = static_cast<uint8>(Item);
			TileHash.MarkDirty(IndexOf(X, Y));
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

		// The hash of the state: the counters, and the sum of a hash of each tile. The tiles that changed since the last call are marked as they change, and
		// only those are hashed (see FIncrementalHash), so the cost follows what happened and not the size of the world. The cache lives in a mutable
		// member: the result is the same as HashFromScratch, but two calls must not overlap on different threads.
		[[nodiscard]] uint64 Hash() const override
		{
			const uint64 TileSum = TileHash.Refresh([this](int32 Index) { return HashTile(Index, Tiles[Index]); }, [this](int32 Index) { Prefetch(&Tiles[Index]); });
			return Combine(TileSum);
		}

		// The same hash computed over every tile, ignoring and leaving alone the marks: for tests and tools that check the incremental one
		[[nodiscard]] uint64 HashFromScratch() const
		{
			uint64 TileSum = 0;
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				TileSum += HashTile(Index, Tiles[Index]);
			}
			return Combine(TileSum);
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
			Out.WriteU32(static_cast<uint32>(Tiles.Num()));
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Out.WriteU8(Tiles[Index].Ore);
				Out.WriteU8(Tiles[Index].Building);
				Out.WriteU8(Tiles[Index].Direction);
				Out.WriteU16(Tiles[Index].Owner);
				Out.WriteU8(Tiles[Index].Item);
				Out.WriteU32(Tiles[Index].Count);
				Out.WriteU32(Tiles[Index].Plates);
				Out.WriteU8(Tiles[Index].Input);
				Out.WriteU8(Tiles[Index].Progress);
				Out.WriteU8(Tiles[Index].Output);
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
			const uint32 Count = In.ReadU32();
			// The increment of a generator is always odd, and the world has a fixed size
			if (In.bFailed || (LoadedInc & 1) == 0 || Count != static_cast<uint32>(TileCount))
			{
				return false;
			}
			TArray<FTile> LoadedTiles;
			LoadedTiles.Reserve(TileCount);
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				FTile Tile;
				Tile.Ore = In.ReadU8();
				Tile.Building = In.ReadU8();
				Tile.Direction = In.ReadU8();
				Tile.Owner = In.ReadU16();
				Tile.Item = In.ReadU8();
				Tile.Count = In.ReadU32();
				Tile.Plates = In.ReadU32();
				Tile.Input = In.ReadU8();
				Tile.Progress = In.ReadU8();
				Tile.Output = In.ReadU8();
				if (In.bFailed || !IsConsistent(Tile))
				{
					return false;
				}
				LoadedTiles.Add(Tile);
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
			Tiles = LoadedTiles;
			TileHash.Reset(TileCount);
			return true;
		}

	private:
		// The hash of the counters together with the sum of the tiles' hashes
		[[nodiscard]] uint64 Combine(uint64 TileSum) const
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
			Hasher.AddU64(TileSum);
			return Hasher.Finish();
		}

		// The hash of one tile and where it is: every field, packed into three words and mixed with four wide multiplies
		[[nodiscard]] static uint64 HashTile(int32 Index, const FTile& Tile)
		{
			const uint64 Word0 = static_cast<uint64>(static_cast<uint32>(Index)) | static_cast<uint64>(Tile.Ore) << 32 | static_cast<uint64>(Tile.Building) << 40
				| static_cast<uint64>(Tile.Direction) << 48 | static_cast<uint64>(Tile.Item) << 56;
			const uint64 Word1 = static_cast<uint64>(Tile.Owner) | static_cast<uint64>(Tile.Input) << 16 | static_cast<uint64>(Tile.Progress) << 24 | static_cast<uint64>(Tile.Output) << 32;
			const uint64 Word2 = static_cast<uint64>(Tile.Count) | static_cast<uint64>(Tile.Plates) << 32;
			const uint64 First = FoldedMultiply(Word0 ^ 0xa0761d6478bd642fULL, Word1 ^ 0xe7037ed1a0b428dbULL);
			const uint64 Second = FoldedMultiply(Word2 ^ 0x8ebc6af09c88c6e3ULL, First ^ 0x589965cc75374cc3ULL);
			return FoldedMultiply(Second ^ 0x1d8e4e27c47d124fULL, 0xeb44accab455d165ULL);
		}

		// What a saved tile may hold: known values only, a miner only on ore, an item only on a belt, stock only in a
		// chest, ore, progress and plates only in a furnace and no more than it can hold, and an empty tile with nothing
		// but its terrain, so that one state has exactly one set of bytes
		[[nodiscard]] static bool IsConsistent(const FTile& Tile)
		{
			if (Tile.Ore > 1 || Tile.Building >= static_cast<uint8>(EBuilding::Count) || Tile.Direction >= static_cast<uint8>(EDirection::Count) || Tile.Item >= static_cast<uint8>(EItem::Count))
			{
				return false;
			}
			if (Tile.Item != 0 && Tile.Building != static_cast<uint8>(EBuilding::Belt))
			{
				return false;
			}
			if ((Tile.Count != 0 || Tile.Plates != 0) && Tile.Building != static_cast<uint8>(EBuilding::Chest))
			{
				return false;
			}
			if (Tile.Count > MaxStored || Tile.Plates > MaxStored)
			{
				return false;
			}
			if ((Tile.Input != 0 || Tile.Progress != 0 || Tile.Output != 0) && Tile.Building != static_cast<uint8>(EBuilding::Furnace))
			{
				return false;
			}
			if (Tile.Input > FurnaceInputMax || Tile.Progress >= SmeltTicks || Tile.Output > FurnaceOutputMax)
			{
				return false;
			}
			if (Tile.Building == static_cast<uint8>(EBuilding::None))
			{
				return Tile.Direction == 0 && Tile.Owner == 0;
			}
			return Tile.Building != static_cast<uint8>(EBuilding::Miner) || Tile.Ore == 1;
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
			const int32 Index = IndexOf(Command.Args[0], Command.Args[1]);
			FTile& Tile = Tiles[Index];
			if (Tile.Building != static_cast<uint8>(EBuilding::None))
			{
				return EFactoryResult::Occupied;
			}
			if (Command.Args[2] == static_cast<int32>(EBuilding::Miner) && Tile.Ore == 0)
			{
				return EFactoryResult::NeedsOre;
			}
			TileHash.MarkDirty(Index);
			Tile.Building = static_cast<uint8>(Command.Args[2]);
			Tile.Direction = static_cast<uint8>(Command.Args[3]);
			Tile.Owner = Command.Player;
			++Placed;
			return EFactoryResult::Done;
		}

		EFactoryResult Remove(const FCommand& Command)
		{
			if (!InBounds(Command.Args[0], Command.Args[1]))
			{
				return EFactoryResult::OutOfBounds;
			}
			const int32 Index = IndexOf(Command.Args[0], Command.Args[1]);
			FTile& Tile = Tiles[Index];
			if (Tile.Building == static_cast<uint8>(EBuilding::None))
			{
				return EFactoryResult::Empty;
			}
			TileHash.MarkDirty(Index);
			Tile.Building = static_cast<uint8>(EBuilding::None);
			Tile.Direction = 0;
			Tile.Owner = 0;
			Tile.Item = 0;
			Tile.Count = 0;
			Tile.Plates = 0;
			Tile.Input = 0;
			Tile.Progress = 0;
			Tile.Output = 0;
			++Removed;
			return EFactoryResult::Done;
		}

		// The tile a building faces, or -1 off the map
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

		[[nodiscard]] bool IsBelt(int32 Index) const { return Tiles[Index].Building == static_cast<uint8>(EBuilding::Belt); }

		// Whether a chest or a furnace at Target takes this item now; belts are judged apart, as the moves are collected
		[[nodiscard]] bool TakesNow(int32 Target, uint8 Item) const
		{
			const FTile& Tile = Tiles[Target];
			if (Tile.Building == static_cast<uint8>(EBuilding::Chest))
			{
				return (Item == static_cast<uint8>(EItem::Ore) ? Tile.Count : Tile.Plates) < MaxStored;
			}
			return Tile.Building == static_cast<uint8>(EBuilding::Furnace) && Item == static_cast<uint8>(EItem::Ore) && Tile.Input < FurnaceInputMax;
		}

		// Hands the item to the chest or furnace at Target, which must take it
		void Give(int32 Target, uint8 Item)
		{
			FTile& Tile = Tiles[Target];
			TileHash.MarkDirty(Target);
			if (Tile.Building == static_cast<uint8>(EBuilding::Furnace))
			{
				++Tile.Input;
				return;
			}
			if (Item == static_cast<uint8>(EItem::Ore))
			{
				++Tile.Count;
			}
			else
			{
				++Tile.Plates;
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
			Claimed.Reserve(TileCount);
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				Claimed.Add(0);
			}
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				const FTile& Source = Tiles[Index];
				uint8 Item = 0;
				if (Source.Building == static_cast<uint8>(EBuilding::Belt))
				{
					Item = Source.Item;
				}
				else if (Source.Building == static_cast<uint8>(EBuilding::Furnace) && Source.Output > 0)
				{
					Item = static_cast<uint8>(EItem::Plate);
				}
				if (Item == 0)
				{
					continue;
				}
				const int32 Target = Ahead(Index, Source.Direction);
				if (Target < 0)
				{
					continue;
				}
				if (IsBelt(Target) && Tiles[Target].Item == 0 && Claimed[Target] == 0)
				{
					Claimed[Target] = 1;
					Sources.Add(Index);
					Targets.Add(Target);
					Items.Add(Item);
				}
				else if (TakesNow(Target, Item))
				{
					Give(Target, Item);
					Sources.Add(Index);
					Targets.Add(-1);
					Items.Add(Item);
				}
			}
			for (int32 Move = 0; Move < Sources.Num(); ++Move)
			{
				if (Targets[Move] >= 0)
				{
					Tiles[Targets[Move]].Item = Items[Move];
					TileHash.MarkDirty(Targets[Move]);
				}
				TileHash.MarkDirty(Sources[Move]);
				FTile& From = Tiles[Sources[Move]];
				if (From.Building == static_cast<uint8>(EBuilding::Belt))
				{
					From.Item = 0;
				}
				else
				{
					--From.Output;
				}
			}
		}

		void Mine()
		{
			const uint8 Ore = static_cast<uint8>(EItem::Ore);
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				if (Tiles[Index].Building != static_cast<uint8>(EBuilding::Miner))
				{
					continue;
				}
				const int32 Target = Ahead(Index, Tiles[Index].Direction);
				if (Target < 0)
				{
					continue;
				}
				if (IsBelt(Target) && Tiles[Target].Item == 0)
				{
					Tiles[Target].Item = Ore;
					TileHash.MarkDirty(Target);
					++Mined;
				}
				else if (TakesNow(Target, Ore))
				{
					Give(Target, Ore);
					++Mined;
				}
			}
		}

		void Smelt()
		{
			for (int32 Index = 0; Index < TileCount; ++Index)
			{
				FTile& Tile = Tiles[Index];
				if (Tile.Building != static_cast<uint8>(EBuilding::Furnace))
				{
					continue;
				}
				if (Tile.Progress > 0)
				{
					TileHash.MarkDirty(Index);
					++Tile.Progress;
					if (Tile.Progress >= SmeltTicks)
					{
						Tile.Progress = 0;
						++Tile.Output;
						++Smelted;
					}
				}
				// A batch starts when there is ore and room for its plate
				if (Tile.Progress == 0 && Tile.Input > 0 && Tile.Output < FurnaceOutputMax)
				{
					TileHash.MarkDirty(Index);
					--Tile.Input;
					Tile.Progress = 1;
				}
			}
		}

		TArray<FTile> Tiles;
		// The sum of the tiles' hashes with its cache and marks; mutable because Hash() is const and only refreshes a cache. Every write to a tile marks it.
		mutable FIncrementalHash TileHash;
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
