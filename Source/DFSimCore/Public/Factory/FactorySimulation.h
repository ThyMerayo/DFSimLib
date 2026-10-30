// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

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
	};

	// The factory on a tile grid. Everything is integers: tiles are addressed by column and row, never by position, so
	// there is nothing to round. This holds the world and the rules of building; what the buildings do each tick comes
	// on top of it.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same.
	class FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 1;
		static constexpr int32 Width = 32;
		static constexpr int32 Height = 32;
		static constexpr int32 TileCount = Width * Height;

		// Ore comes in deposits of a diamond of this radius around a few random tiles
		static constexpr int32 DepositCount = 8;
		static constexpr int32 DepositRadius = 2;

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
		}

		[[nodiscard]] static bool InBounds(int32 X, int32 Y) { return X >= 0 && X < Width && Y >= 0 && Y < Height; }

		[[nodiscard]] static int32 IndexOf(int32 X, int32 Y) { return Y * Width + X; }

		[[nodiscard]] const FTile& GetTile(int32 X, int32 Y) const { return Tiles[IndexOf(X, Y)]; }

		// How many commands were carried out and how many refused so far
		[[nodiscard]] uint32 GetPlaced() const { return Placed; }
		[[nodiscard]] uint32 GetRemoved() const { return Removed; }
		[[nodiscard]] uint32 GetRefused() const { return Refused; }

		[[nodiscard]] int32 CountBuildings() const
		{
			int32 Count = 0;
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Count += Tiles[Index].Building != static_cast<uint8>(EBuilding::None) ? 1 : 0;
			}
			return Count;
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
			++Tick;
		}

		[[nodiscard]] uint64 Hash() const override
		{
			FStateHasher Hasher;
			Hasher.AddU32(Tick);
			Hasher.AddU64(Rng.State);
			Hasher.AddU64(Rng.Inc);
			Hasher.AddU32(Placed);
			Hasher.AddU32(Removed);
			Hasher.AddU32(Refused);
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Hasher.AddU8(Tiles[Index].Ore);
				Hasher.AddU8(Tiles[Index].Building);
				Hasher.AddU8(Tiles[Index].Direction);
				Hasher.AddU16(Tiles[Index].Owner);
			}
			return Hasher.Finish();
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
			Out.WriteU32(static_cast<uint32>(Tiles.Num()));
			for (int32 Index = 0; Index < Tiles.Num(); ++Index)
			{
				Out.WriteU8(Tiles[Index].Ore);
				Out.WriteU8(Tiles[Index].Building);
				Out.WriteU8(Tiles[Index].Direction);
				Out.WriteU16(Tiles[Index].Owner);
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
			Tiles = LoadedTiles;
			return true;
		}

	private:
		// What a saved tile may hold: known values only, a miner only on ore, and an empty tile with nothing but its
		// terrain, so that one state has exactly one set of bytes
		[[nodiscard]] static bool IsConsistent(const FTile& Tile)
		{
			if (Tile.Ore > 1 || Tile.Building >= static_cast<uint8>(EBuilding::Count) || Tile.Direction >= static_cast<uint8>(EDirection::Count))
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
			FTile& Tile = Tiles[IndexOf(Command.Args[0], Command.Args[1])];
			if (Tile.Building != static_cast<uint8>(EBuilding::None))
			{
				return EFactoryResult::Occupied;
			}
			if (Command.Args[2] == static_cast<int32>(EBuilding::Miner) && Tile.Ore == 0)
			{
				return EFactoryResult::NeedsOre;
			}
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
			FTile& Tile = Tiles[IndexOf(Command.Args[0], Command.Args[1])];
			if (Tile.Building == static_cast<uint8>(EBuilding::None))
			{
				return EFactoryResult::Empty;
			}
			Tile.Building = static_cast<uint8>(EBuilding::None);
			Tile.Direction = 0;
			Tile.Owner = 0;
			++Removed;
			return EFactoryResult::Done;
		}

		TArray<FTile> Tiles;
		FPcg32 Rng;
		uint32 Tick = 0;
		uint32 Placed = 0;
		uint32 Removed = 0;
		uint32 Refused = 0;
	};
} // namespace DFSim
