// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Factory/FactorySimulation.h"

namespace DFSim
{
	namespace
	{
		// Whether the box lies inside the grid of the prototype
		bool FitsGrid(const FCellBox& Box)
		{
			return Box.Corner.X >= 0 && Box.Corner.Y >= 0 && Box.Corner.X + Box.Width <= FFactorySimulation::Width && Box.Corner.Y + Box.Depth <= FFactorySimulation::Height;
		}

		// Calls Visit(X, Y, Level) for every cell of the ring around a box, at every level of it: the cells may be off the map, which the caller finds out by asking the
		// index
		template <typename TVisit>
		void ForEachAround(const FCellBox& Box, TVisit Visit)
		{
			for (int32 Level = Box.Corner.Level; Level < Box.Corner.Level + Box.Height; ++Level)
			{
				for (int32 Y = Box.Corner.Y - 1; Y <= Box.Corner.Y + Box.Depth; ++Y)
				{
					for (int32 X = Box.Corner.X - 1; X <= Box.Corner.X + Box.Width; ++X)
					{
						const bool bInside = X >= Box.Corner.X && X < Box.Corner.X + Box.Width && Y >= Box.Corner.Y && Y < Box.Corner.Y + Box.Depth;
						if (!bInside)
						{
							Visit(X, Y, Level);
						}
					}
				}
			}
		}
	} // namespace
} // namespace DFSim

namespace DFSim
{
	FFactorySimulation::FFactorySimulation(uint64 Seed, const FContent& InContent)
		: FFactorySimulation(Seed, InContent, FTerrain::MakeGenerated(Seed, Width, Height, DepositCount, DepositRadius))
	{
		WorldId = 0;
	}

	FFactorySimulation::FFactorySimulation(uint64 Seed, const FContent& InContent, const FTerrain& InTerrain)
		: Content(InContent), ContentHash(InContent.Hash()), Stride(InContent.MaxStacks()), Terrain(InTerrain), TerrainHash(InTerrain.Hash()), WorldId(InTerrain.Hash())
	{
		check(Terrain.IsValid() && Terrain.Width == Width && Terrain.Depth == Height);
		Rng.Seed(Seed, 77);
		EntityHash.Reset(0);
	}

	FTile FFactorySimulation::GetTile(int32 X, int32 Y, int32 Level) const
	{
		FTile Tile;
		Tile.Ore = Terrain.ResourceAt(X, Y);
		const EntitySlot Slot = SlotAt(X, Y, Level);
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
		}
		return Tile;
	}

	uint32 FFactorySimulation::GetStored(int32 X, int32 Y, uint32 Item, int32 Level) const
	{
		const EntitySlot Slot = SlotAt(X, Y, Level);
		if (Slot < 0)
		{
			return 0;
		}
		uint32 Total = 0;
		for (int32 Index = 0; Index < Stride; ++Index)
		{
			const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
			Total += Stack.Item == Item ? Stack.Count : 0;
		}
		return Total;
	}

	FEntityId FFactorySimulation::FindAt(int32 X, int32 Y, int32 Level) const
	{
		const EntitySlot Slot = SlotAt(X, Y, Level);
		if (Slot < 0)
		{
			return FEntityId();
		}
		FEntityId Id;
		Id.Index = Slot;
		Id.Generation = Entities.Headers[Id.Index].Generation;
		return Id;
	}

	int32 FFactorySimulation::CountItemsOnBelts() const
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

	int32 FFactorySimulation::CountBuildings() const
	{
		int32 Count = 0;
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			Count += Entities.Headers[Slot].Kind != 0 ? 1 : 0;
		}
		return Count;
	}

	bool FFactorySimulation::Inject(int32 X, int32 Y, uint32 Item, int32 Level)
	{
		if (!InBounds(X, Y) || !Content.IsItem(Item))
		{
			return false;
		}
		const EntitySlot Slot = SlotAt(X, Y, Level);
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

	EFactoryResult FFactorySimulation::Apply(const FCommand& Command)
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

	void FFactorySimulation::Step(const FCommand* Commands, int32 Count)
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

	uint64 FFactorySimulation::HashFromScratch() const
	{
		uint64 SlotSum = 0;
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			SlotSum += HashSlot(Slot);
		}
		return Combine(SlotSum);
	}

	void FFactorySimulation::Save(FByteWriter& Out) const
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
			Out.WriteU8(Terrain.Resources[Cell]);
		}
		// The ground (heights and kinds) is not in a save, only which it is
		Out.WriteU64(Terrain.HashGround());
		// A pack is named by its position among the packs of the content, which the content hash fixes, so it takes a byte and not eight
		const TArray<PackId> Packs = Content.Packs();
		const auto PackByte = [&Packs](PackId Pack) {
			int32 Position = 0;
			while (Position < Packs.Num() && Packs[Position] != Pack)
			{
				++Position;
			}
			return static_cast<uint8>(Position);
		};
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			const FEntityHeader& Header = Entities.Headers[Slot];
			Out.WriteU32(Header.Generation);
			Out.WriteU32(static_cast<uint32>(Header.Cell));
			Out.WriteU32(static_cast<uint32>(Header.NextFree));
			// The permanent id of the kind, not its runtime index, and 0 for a free slot
			Out.WriteU8(Header.Kind == 0 ? 0 : PackByte(Content.GetDef(Header.Kind).Pack));
			Out.WriteU16(Header.Kind == 0 ? 0 : Content.GetDef(Header.Kind).Id);
			Out.WriteU8(Header.Direction);
			Out.WriteU16(Header.Owner);
			Out.WriteU16(Header.Level);
			// Items by their permanent id, and 0 for none
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				const FStack& Stack = Entities.Stacks[Slot * Stride + Index];
				Out.WriteU8(Stack.Item == 0 ? 0 : PackByte(Content.GetItem(Stack.Item).Pack));
				Out.WriteU16(IdOfItem(Stack.Item));
				Out.WriteU16(Stack.Count);
			}
			Out.WriteU8(Entities.Progress[Slot]);
		}
	}

	void FFactorySimulation::GetContentPacks(TArray<uint64>& Out) const
	{
		const TArray<PackId> Packs = Content.Packs();
		for (int32 Index = 0; Index < Packs.Num(); ++Index)
		{
			if (Packs[Index] != 0)
			{
				Out.Add(Packs[Index]);
			}
		}
	}

	bool FFactorySimulation::Load(FByteReader& In)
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
		// The increment of a generator is always odd, and there is at most one structure to a cell of a level, so never more slots than cells of all the levels
		if (In.bFailed || (LoadedInc & 1) == 0 || LoadedContentHash != ContentHash || SlotCount > static_cast<uint32>(TileCount) * static_cast<uint32>(MaxLevels))
		{
			return false;
		}
		TArray<uint8> LoadedResources;
		LoadedResources.Reserve(TileCount);
		for (GridCell Cell = 0; Cell < TileCount; ++Cell)
		{
			LoadedResources.Add(In.ReadU8());
			if (In.bFailed || LoadedResources[Cell] > 1)
			{
				return false;
			}
		}
		// A world is loaded only onto the ground it was made on
		if (In.ReadU64() != Terrain.HashGround() || In.bFailed)
		{
			return false;
		}
		FEntities Loaded;
		FChunkIndex LoadedChunks;
		const TArray<PackId> Packs = Content.Packs();
		int32 FreeSlots = 0;
		for (EntitySlot Slot = 0; Slot < static_cast<EntitySlot>(SlotCount); ++Slot)
		{
			(void)Loaded.AddSlot(Stride);
			FEntityHeader& Header = Loaded.Headers[Slot];
			Header.Generation = In.ReadU32();
			Header.Cell = static_cast<GridCell>(In.ReadU32());
			Header.NextFree = static_cast<EntitySlot>(In.ReadU32());
			// A saved id is mapped to the runtime index of the content it is loaded into, and one that content does not have is refused
			const uint8 SavedPack = In.ReadU8();
			const KindId SavedId = In.ReadU16();
			if (SavedPack >= Packs.Num())
			{
				return false;
			}
			Header.Kind = static_cast<KindIndex>(Content.FindById(Packs[SavedPack], SavedId));
			Header.Direction = In.ReadU8();
			Header.Owner = In.ReadU16();
			Header.Level = In.ReadU16();
			// Items are mapped in the same way
			bool bItemsKnown = true;
			for (int32 Index = 0; Index < Stride; ++Index)
			{
				const uint8 StackPack = In.ReadU8();
				const ItemId StackId = In.ReadU16();
				if (StackPack >= Packs.Num())
				{
					return false;
				}
				FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
				Stack.Item = static_cast<ItemIndex>(Content.FindItemById(Packs[StackPack], StackId));
				Stack.Count = In.ReadU16();
				bItemsKnown = bItemsKnown && (StackId == 0 || Stack.Item != 0);
			}
			Loaded.Progress[Slot] = In.ReadU8();
			if (In.bFailed || !bItemsKnown || (SavedId != 0 && Header.Kind == 0) || !IsConsistent(Loaded, Slot, LoadedResources))
			{
				return false;
			}
			if (Header.Kind == 0)
			{
				++FreeSlots;
			}
			else
			{
				// A box that overlaps another structure's is refused: the index lists boxes, it does not judge them
				const FCellBox Box = BoxOfHeader(Header);
				if (!LoadedChunks.IsFree(Box) || !LoadedChunks.Add(Slot, Box))
				{
					return false;
				}
			}
		}
		// Every structure above the ground stands on a surface, which is now in the index with the rest
		for (EntitySlot Slot = 0; Slot < static_cast<EntitySlot>(SlotCount); ++Slot)
		{
			const FCellBox Standing = Loaded.Headers[Slot].Kind != 0 ? BoxOfHeader(Loaded.Headers[Slot]) : FCellBox();
			if (Loaded.Headers[Slot].Kind != 0 && GroundLevelOf(Standing) != Loaded.Headers[Slot].Level)
			{
				const EntitySlot Support = FindSupport(LoadedChunks, Loaded, Standing);
				const FStructureDef& HangingDef = Content.GetDef(Loaded.Headers[Slot].Kind);
				if (Support < 0 || HangingDef.bHanging)
				{
					// A kind that hangs, above the ground: on no surface, and then (checked below, once the links are made) held by a chain of links to one that stands, or
					// on one, which holds it without counting it
					if (!HangingDef.bHanging || HangingDef.bRequiresOre || Standing.Corner.Level < Terrain.HighestHeight(Standing.Corner.X, Standing.Corner.Y, Standing.Width, Standing.Depth))
					{
						return false;
					}
					continue;
				}
				Loaded.Parents[Slot] = Support;
				++Loaded.Children[Support];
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
		// The links are worked out in the world as it will be, and a world with a piece that hangs from nothing is refused: the one that was there is put back
		FEntities Previous = MoveTemp(Entities);
		FChunkIndex PreviousChunks = MoveTemp(Chunks);
		Entities = MoveTemp(Loaded);
		Chunks = MoveTemp(LoadedChunks);
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			if (Entities.Headers[Slot].Kind != 0)
			{
				Relink(Slot);
			}
		}
		if (!AreAllHeld())
		{
			Entities = MoveTemp(Previous);
			Chunks = MoveTemp(PreviousChunks);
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
		Terrain.Resources = LoadedResources;
		TerrainHash = Terrain.Hash();
		EntityHash.Reset(Entities.Num());
		return true;
	}

	EntitySlot FFactorySimulation::FEntities::AddSlot(int32 Stride)
	{
		Headers.Add(FEntityHeader());
		for (int32 Index = 0; Index < Stride; ++Index)
		{
			Stacks.Add(FStack());
		}
		Progress.Add(0);
		Targets.Add(-1);
		Parents.Add(-1);
		Children.Add(0);
		return Headers.Num() - 1;
	}

	uint64 FFactorySimulation::Combine(uint64 SlotSum) const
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

	uint64 FFactorySimulation::HashStacks(EntitySlot Slot) const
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

	uint64 FFactorySimulation::HashSlot(EntitySlot Slot) const
	{
		const FEntityHeader& Header = Entities.Headers[Slot];
		const uint64 Word0 = static_cast<uint64>(static_cast<uint32>(Slot)) | static_cast<uint64>(Header.Kind) << 32 | static_cast<uint64>(Header.Owner) << 48;
		const uint64 Word1 = static_cast<uint64>(Header.Generation) | static_cast<uint64>(static_cast<uint32>(Header.NextFree)) << 32;
		const uint64 Word2 = HashStacks(Slot);
		const uint64 Word3 = static_cast<uint64>(static_cast<uint32>(Header.Cell)) | static_cast<uint64>(Header.Direction) << 32 | static_cast<uint64>(Entities.Progress[Slot]) << 40
			| static_cast<uint64>(Header.Level) << 48;
		const uint64 First = FoldedMultiply(Word0 ^ 0xa0761d6478bd642fULL, Word1 ^ 0xe7037ed1a0b428dbULL);
		const uint64 Second = FoldedMultiply(Word2 ^ 0x8ebc6af09c88c6e3ULL, Word3 ^ 0x589965cc75374cc3ULL);
		return FoldedMultiply(First ^ 0x1d8e4e27c47d124fULL, Second ^ 0xeb44accab455d165ULL);
	}

	void FFactorySimulation::PrefetchSlot(EntitySlot Slot) const
	{
		Prefetch(&Entities.Headers[Slot]);
		Prefetch(&Entities.Stacks[Slot * Stride]);
		Prefetch(&Entities.Progress[Slot]);
	}

	bool FFactorySimulation::IsConsistent(const FEntities& Loaded, EntitySlot Slot, const TArray<uint8>& Resources) const
	{
		const FEntityHeader& Header = Loaded.Headers[Slot];
		if (Header.Direction >= static_cast<uint8>(EDirection::Count))
		{
			return false;
		}
		const FStructureDef* Def = Header.Kind == 0 ? nullptr : &Content.GetDef(Header.Kind);
		const FMachineParams* Machine = Def == nullptr ? nullptr : &Content.GetMachine(*Def);
		const int32 Held = Machine == nullptr ? 0 : Machine->Stacks();
		for (int32 Index = 0; Index < Stride; ++Index)
		{
			const FStack& Stack = Loaded.Stacks[Slot * Stride + Index];
			if (Index >= Held || Stack.Item == 0)
			{
				if (Stack.Item != 0 || Stack.Count != 0)
				{
					return false;
				}
				continue;
			}
			const bool bInput = Index < Machine->InputSlots;
			const ItemIndex Only = Content.BoundItem(*Machine, Index);
			const uint8 Limit = bInput ? Machine->InputLimit : Machine->OutputLimit;
			if (Stack.Count == 0 || Stack.Count > Content.StackLimit(Stack.Item, Limit) || (Only != 0 && Stack.Item != Only))
			{
				return false;
			}
		}
		if (Def == nullptr)
		{
			return Header.Direction == 0 && Header.Owner == 0 && Header.Level == 0 && Header.Cell == -1 && Loaded.Progress[Slot] == 0;
		}
		const FRecipe* Recipe = Content.GetRecipe(*Machine);
		if (Loaded.Progress[Slot] >= (Recipe == nullptr ? 1 : Recipe->Ticks))
		{
			return false;
		}
		if (Header.NextFree != -1 || Header.Cell < 0 || Header.Cell >= TileCount)
		{
			return false;
		}
		// The box is on the map and under the build height. One on the ground (at the level of the flat ground under it) is on ground that can be built on, and a kind
		// that needs ore has it under every cell; any other is above the ground, which a kind that needs ore is not.
		const FCellBox Box = BoxOfHeader(Header);
		if (!FitsGrid(Box) || Header.Level + Box.Height > MaxLevels)
		{
			return false;
		}
		if (GroundLevelOf(Box) != Header.Level)
		{
			return !Def->bRequiresOre;
		}
		for (int32 Y = Box.Corner.Y; Y < Box.Corner.Y + Box.Depth; ++Y)
		{
			for (int32 X = Box.Corner.X; X < Box.Corner.X + Box.Width; ++X)
			{
				if (Terrain.KindAt(X, Y) != static_cast<uint8>(EGroundKind::Buildable) || (Def->bRequiresOre && Resources[IndexOf(X, Y)] != 1))
				{
					return false;
				}
			}
		}
		return true;
	}

	FCellBox FFactorySimulation::BoxFor(int32 X, int32 Y, int32 Kind, int32 Direction, int32 Level) const
	{
		const FStructureDef& Def = Content.GetDef(static_cast<uint32>(Kind));
		// A quarter turn (north or south) swaps width and depth
		const bool bTurned = Direction == static_cast<int32>(EDirection::North) || Direction == static_cast<int32>(EDirection::South);
		FCellBox Box;
		Box.Corner.X = static_cast<int16>(X);
		Box.Corner.Y = static_cast<int16>(Y);
		Box.Corner.Level = static_cast<int16>(Level);
		Box.Width = bTurned ? Def.Depth : Def.Width;
		Box.Depth = bTurned ? Def.Width : Def.Depth;
		Box.Height = Def.Height;
		return Box;
	}

	FCellBox FFactorySimulation::BoxOfHeader(const FEntityHeader& Header) const
	{
		return BoxFor(Header.Cell % Width, Header.Cell / Width, Header.Kind, Header.Direction, Header.Level);
	}

	FCellBox FFactorySimulation::GetBox(EntitySlot Slot) const
	{
		return BoxOfHeader(Entities.Headers[Slot]);
	}

	EntitySlot FFactorySimulation::SlotAt(int32 X, int32 Y, int32 Level) const
	{
		if (!InBounds(X, Y) || Level < 0 || Level >= MaxLevels)
		{
			return -1;
		}
		FCell Cell;
		Cell.X = static_cast<int16>(X);
		Cell.Y = static_cast<int16>(Y);
		Cell.Level = static_cast<int16>(Level);
		return Chunks.At(Cell);
	}

	EntitySlot FFactorySimulation::FindSupport(const FChunkIndex& Index, const FEntities& Slots, const FCellBox& Box) const
	{
		if (Box.Corner.Level <= 0)
		{
			return -1;
		}
		FCell Under = Box.Corner;
		--Under.Level;
		const EntitySlot Parent = Index.At(Under);
		if (Parent < 0 || !Content.GetDef(Slots.Headers[Parent].Kind).bSurface)
		{
			return -1;
		}
		const FCellBox Below = BoxOfHeader(Slots.Headers[Parent]);
		const bool bTop = Below.Corner.Level + Below.Height == Box.Corner.Level;
		const bool bInside = Box.Corner.X >= Below.Corner.X && Box.Corner.X + Box.Width <= Below.Corner.X + Below.Width && Box.Corner.Y >= Below.Corner.Y
			&& Box.Corner.Y + Box.Depth <= Below.Corner.Y + Below.Depth;
		return bTop && bInside ? Parent : -1;
	}

	EFactoryResult FFactorySimulation::CheckPlace(int32 X, int32 Y, int32 Kind, int32 Direction, int32 Level) const
	{
		if (!InBounds(X, Y))
		{
			return EFactoryResult::OutOfBounds;
		}
		// Compared as unsigned so a negative value cannot slip under the upper bound
		if (!Content.IsKind(static_cast<uint32>(Kind)))
		{
			return EFactoryResult::BadBuilding;
		}
		if (static_cast<uint32>(Direction) >= static_cast<uint32>(EDirection::Count))
		{
			return EFactoryResult::BadDirection;
		}
		const FCellBox Box = BoxFor(X, Y, Kind, Direction, Level);
		if (!FitsGrid(Box) || Level < 0 || Level + Box.Height > MaxLevels)
		{
			return EFactoryResult::OutOfBounds;
		}
		if (!Chunks.IsFree(Box))
		{
			return EFactoryResult::Occupied;
		}
		const int32 Ground = GroundLevelOf(Box);
		if (Level != Ground)
		{
			// Above the ground a structure stands on a surface that takes its whole footprint, and ore is the ground's. A footprint with a step in it, at the level of
			// its lowest point, is a footprint on the ground that is not flat.
			const FStructureDef& Def = Content.GetDef(static_cast<uint32>(Kind));
			if (Def.bRequiresOre)
			{
				return Ground < 0 && Level == Terrain.LowestHeight(X, Y, Box.Width, Box.Depth) ? EFactoryResult::NotFlat : EFactoryResult::Unsupported;
			}
			if (FindSupport(Chunks, Entities, Box) >= 0)
			{
				return EFactoryResult::Done;
			}
			// A piece that hangs is held by a link to a structure: over the ground, not in it, and linked with one that is there
			if (Def.bHanging && Level >= Terrain.HighestHeight(X, Y, Box.Width, Box.Depth) && IsHeldAt(Def, Box, static_cast<uint8>(Direction)))
			{
				return EFactoryResult::Done;
			}
			return Ground < 0 && Level == Terrain.LowestHeight(X, Y, Box.Width, Box.Depth) ? EFactoryResult::NotFlat : EFactoryResult::Unsupported;
		}
		// On the ground: every cell of the footprint is ground that can be built on, and has ore if the kind needs it
		const bool bNeedsOre = Content.GetDef(static_cast<uint32>(Kind)).bRequiresOre;
		for (int32 CellY = Y; CellY < Y + Box.Depth; ++CellY)
		{
			for (int32 CellX = X; CellX < X + Box.Width; ++CellX)
			{
				if (Terrain.KindAt(CellX, CellY) != static_cast<uint8>(EGroundKind::Buildable))
				{
					return EFactoryResult::Unbuildable;
				}
				if (bNeedsOre && Terrain.ResourceAt(CellX, CellY) == 0)
				{
					return EFactoryResult::NeedsOre;
				}
			}
		}
		return EFactoryResult::Done;
	}

	EFactoryResult FFactorySimulation::Place(const FCommand& Command)
	{
		// The direction is the low byte and the level the rest, as an unsigned number: a negative argument is a direction that is none
		const uint32 Packed = static_cast<uint32>(Command.Args[3]);
		const int32 Direction = static_cast<int32>(Packed & 0xff);
		const uint32 PackedLevel = Packed >> 8;
		const int32 Level = PackedLevel >= static_cast<uint32>(MaxLevels) ? MaxLevels : static_cast<int32>(PackedLevel);
		const EFactoryResult Checked = CheckPlace(Command.Args[0], Command.Args[1], Command.Args[2], Direction, Level);
		if (Checked != EFactoryResult::Done)
		{
			return Checked;
		}
		const FCellBox Box = BoxFor(Command.Args[0], Command.Args[1], Command.Args[2], Direction, Level);
		const EntitySlot Support = GroundLevelOf(Box) == Level ? -1 : FindSupport(Chunks, Entities, Box);
		const EntitySlot Slot = Allocate();
		FEntityHeader& Header = Entities.Headers[Slot];
		Header.Cell = IndexOf(Command.Args[0], Command.Args[1]);
		Header.Kind = static_cast<KindIndex>(Command.Args[2]);
		Header.Direction = static_cast<uint8>(Direction);
		Header.Level = static_cast<uint16>(Level);
		Header.Owner = Command.Player;
		// A piece that may hang is not counted among what stands on a surface: it is held by the surface, or by its links, whichever is there when it matters
		const bool bHangs = Content.GetDef(static_cast<uint32>(Command.Args[2])).bHanging;
		Entities.Parents[Slot] = bHangs ? -1 : Support;
		Entities.Children[Slot] = 0;
		if (Support >= 0 && !bHangs)
		{
			++Entities.Children[Support];
		}
		const bool bListed = Chunks.Add(Slot, Box);
		check(bListed);
		EntityHash.MarkDirty(Slot);
		// The new structure faces what is there, and what faces its box now faces it
		Relink(Slot);
		RelinkAround(Box);
		++Placed;
		return EFactoryResult::Done;
	}

	EFactoryResult FFactorySimulation::Remove(const FCommand& Command)
	{
		if (!InBounds(Command.Args[0], Command.Args[1]))
		{
			return EFactoryResult::OutOfBounds;
		}
		const EntitySlot Slot = SlotAt(Command.Args[0], Command.Args[1], Command.Args[2]);
		if (Slot < 0)
		{
			return EFactoryResult::Empty;
		}
		// What others stand on stays until they are down
		if (Entities.Children[Slot] > 0)
		{
			return EFactoryResult::HasChildren;
		}
		// What others hang from stays unless each of them has another way to a structure that stands
		{
			const FCellBox Held = GetBox(Slot);
			bool bLeavesOneHanging = false;
			const auto Check = [this, Slot, &bLeavesOneHanging](EntitySlot Near) {
				if (Near >= 0 && Near != Slot && !bLeavesOneHanging && !Stands(Near, Slot) && !ReachesStanding(Near, Slot))
				{
					bLeavesOneHanging = true;
				}
			};
			Check(Entities.Targets[Slot]);
			// A surface is held up for the pieces that hang over it too: they need another way to a structure that stands
			if (DefOf(Slot).bSurface)
			{
				const int32 Top = Held.Corner.Level + Held.Height;
				for (int32 Y = Held.Corner.Y; Y < Held.Corner.Y + Held.Depth; ++Y)
				{
					for (int32 X = Held.Corner.X; X < Held.Corner.X + Held.Width; ++X)
					{
						const EntitySlot Over = SlotAt(X, Y, Top);
						if (Over >= 0 && FindSupport(Chunks, Entities, GetBox(Over)) == Slot)
						{
							Check(Over);
						}
					}
				}
			}
			ForEachAround(Held, [this, &Check, Slot](int32 X, int32 Y, int32 Level) {
				const EntitySlot Near = SlotAt(X, Y, Level);
				if (Near >= 0 && Entities.Targets[Near] == Slot)
				{
					Check(Near);
				}
			});
			if (bLeavesOneHanging)
			{
				return EFactoryResult::Holds;
			}
		}
		if (Entities.Parents[Slot] >= 0)
		{
			--Entities.Children[Entities.Parents[Slot]];
			Entities.Parents[Slot] = -1;
		}
		const FCellBox Box = GetBox(Slot);
		const bool bUnlisted = Chunks.Remove(Slot, Box);
		check(bUnlisted);
		// The slot goes to the head of the free list, with a new generation so that no old id reaches it
		FEntityHeader& Header = Entities.Headers[Slot];
		Header.Kind = 0;
		Header.Direction = 0;
		Header.Owner = 0;
		Header.Level = 0;
		Header.Cell = -1;
		++Header.Generation;
		Header.NextFree = Entities.FreeHead;
		Entities.FreeHead = Slot;
		for (int32 Index = 0; Index < Stride; ++Index)
		{
			Entities.Stacks[Slot * Stride + Index] = FStack();
		}
		Entities.Progress[Slot] = 0;
		Entities.Targets[Slot] = -1;
		EntityHash.MarkDirty(Slot);
		RelinkAround(Box);
		++Removed;
		return EFactoryResult::Done;
	}

	EntitySlot FFactorySimulation::Allocate()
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

	GridCell FFactorySimulation::Ahead(const FCellBox& Box, uint8 Direction)
	{
		const int32 X = Box.Corner.X;
		const int32 Y = Box.Corner.Y;
		switch (static_cast<EDirection>(Direction))
		{
			case EDirection::East:
				return InBounds(X + Box.Width, Y) ? IndexOf(X + Box.Width, Y) : -1;
			case EDirection::North:
				return InBounds(X, Y - 1) ? IndexOf(X, Y - 1) : -1;
			case EDirection::West:
				return InBounds(X - 1, Y) ? IndexOf(X - 1, Y) : -1;
			default:
				return InBounds(X, Y + Box.Depth) ? IndexOf(X, Y + Box.Depth) : -1;
		}
	}

	bool FFactorySimulation::AcceptsFrom(EntitySlot Target, int32 X, int32 Y, int32 Level, uint8 FromDirection, uint8 Type) const
	{
		const FEntityHeader& Header = Entities.Headers[Target];
		return AcceptsFromDef(Content.GetDef(Header.Kind), BoxOfHeader(Header), Header.Direction, X, Y, Level, FromDirection, Type);
	}

	bool FFactorySimulation::AcceptsFromDef(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, int32 X, int32 Y, int32 Level, uint8 FromDirection, uint8 Type) const
	{
		if (Def.NumInputs() == 0)
		{
			return true;
		}
		const uint8 Back = static_cast<uint8>((FromDirection + 2) % 4);
		for (int32 Index = 0; Index < Def.NumPorts; ++Index)
		{
			const FPortDef& Port = Def.Ports[Index];
			if (Port.bOutput || Port.Type != Type)
			{
				continue;
			}
			const FPlacedPort PortAt = PlacePort(Def, Port, Box.Corner.X, Box.Corner.Y, Facing);
			if (PortAt.Cell.X == X && PortAt.Cell.Y == Y && Box.Corner.Level + PortAt.Cell.Level == Level && PortAt.Direction == Back)
			{
				return true;
			}
		}
		return false;
	}

	bool FFactorySimulation::FindOutlet(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, int32& OutX, int32& OutY, int32& OutLevel, uint8& OutThrough, uint8& OutType)
	{
		// What it hands on to is on its own level, or on the level of its output port
		OutLevel = Box.Corner.Level;
		OutThrough = Facing;
		OutType = 0;
		const FPortDef* Output = Def.FindOutput();
		if (Output == nullptr)
		{
			const GridCell Next = Ahead(Box, Facing);
			if (Next < 0)
			{
				return false;
			}
			OutX = Next % Width;
			OutY = Next / Width;
			return true;
		}
		// Through the output port: the cell outside its face. Up and down ports meet nothing yet.
		const FPlacedPort PortAt = PlacePort(Def, *Output, Box.Corner.X, Box.Corner.Y, Facing);
		if (PortAt.Direction >= 4)
		{
			return false;
		}
		const int32 StepX = PortAt.Direction == 0 ? 1 : (PortAt.Direction == 2 ? -1 : 0);
		const int32 StepY = PortAt.Direction == 3 ? 1 : (PortAt.Direction == 1 ? -1 : 0);
		OutX = PortAt.Cell.X + StepX;
		OutY = PortAt.Cell.Y + StepY;
		if (!InBounds(OutX, OutY))
		{
			return false;
		}
		OutLevel = Box.Corner.Level + PortAt.Cell.Level;
		OutThrough = PortAt.Direction;
		OutType = Output->Type;
		return true;
	}

	void FFactorySimulation::Relink(EntitySlot Slot)
	{
		const FEntityHeader& Header = Entities.Headers[Slot];
		Entities.Targets[Slot] = -1;
		int32 X = 0;
		int32 Y = 0;
		int32 Level = 0;
		uint8 Through = 0;
		uint8 Type = 0;
		if (FindOutlet(Content.GetDef(Header.Kind), BoxOfHeader(Header), Header.Direction, X, Y, Level, Through, Type))
		{
			const EntitySlot Target = SlotAt(X, Y, Level);
			if (Target >= 0 && AcceptsFrom(Target, X, Y, Level, Through, Type))
			{
				Entities.Targets[Slot] = Target;
			}
		}
	}

	void FFactorySimulation::RelinkAround(const FCellBox& Box)
	{
		// Every cell of the ring around the box, at every level of it: a structure standing on one may face the box
		ForEachAround(Box, [this](int32 X, int32 Y, int32 Level) {
			const EntitySlot Near = SlotAt(X, Y, Level);
			if (Near >= 0)
			{
				Relink(Near);
			}
		});
	}

	bool FFactorySimulation::Stands(EntitySlot Slot, EntitySlot Without) const
	{
		const FCellBox Box = GetBox(Slot);
		if (GroundLevelOf(Box) == Entities.Headers[Slot].Level)
		{
			return true;
		}
		if (Entities.Parents[Slot] >= 0)
		{
			return Entities.Parents[Slot] != Without;
		}
		// A piece that hangs over a surface is held by it
		if (!Content.GetDef(Entities.Headers[Slot].Kind).bHanging)
		{
			return false;
		}
		const EntitySlot Support = FindSupport(Chunks, Entities, Box);
		return Support >= 0 && Support != Without;
	}

	bool FFactorySimulation::IsLinkedWith(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, EntitySlot Other) const
	{
		int32 X = 0;
		int32 Y = 0;
		int32 Level = 0;
		uint8 Through = 0;
		uint8 Type = 0;
		if (FindOutlet(Def, Box, Facing, X, Y, Level, Through, Type) && SlotAt(X, Y, Level) == Other && AcceptsFrom(Other, X, Y, Level, Through, Type))
		{
			return true;
		}
		const FEntityHeader& Header = Entities.Headers[Other];
		if (!FindOutlet(Content.GetDef(Header.Kind), BoxOfHeader(Header), Header.Direction, X, Y, Level, Through, Type))
		{
			return false;
		}
		const bool bInto = X >= Box.Corner.X && X < Box.Corner.X + Box.Width && Y >= Box.Corner.Y && Y < Box.Corner.Y + Box.Depth && Level >= Box.Corner.Level
			&& Level < Box.Corner.Level + Box.Height;
		return bInto && AcceptsFromDef(Def, Box, Facing, X, Y, Level, Through, Type);
	}

	bool FFactorySimulation::IsHeldAt(const FStructureDef& Def, const FCellBox& Box, uint8 Facing) const
	{
		bool bHeld = false;
		ForEachAround(Box, [this, &Def, &Box, Facing, &bHeld](int32 X, int32 Y, int32 Level) {
			if (!bHeld)
			{
				const EntitySlot Near = SlotAt(X, Y, Level);
				bHeld = Near >= 0 && IsLinkedWith(Def, Box, Facing, Near);
			}
		});
		return bHeld;
	}

	bool FFactorySimulation::ReachesStanding(EntitySlot Start, EntitySlot Without) const
	{
		if (SearchMarks.Num() < Entities.Num())
		{
			SearchMarks.SetNumZeroed(Entities.Num());
		}
		if (++SearchNumber == 0)
		{
			// The number came round: nothing is marked with it
			for (uint32& Mark : SearchMarks)
			{
				Mark = 0;
			}
			SearchNumber = 1;
		}
		const uint32 Number = SearchNumber;
		TArray<EntitySlot> Open;
		Open.Add(Start);
		SearchMarks[Start] = Number;
		int32 Visited = 0;
		while (Open.Num() > 0)
		{
			// The pieces are taken last in, first out, which is a fixed order, and the budget is what keeps the cost of a command bounded: when it runs out the
			// answer is no, and the removal is refused
			if (++Visited > SupportSearchBudget)
			{
				return false;
			}
			const EntitySlot Slot = Open.Pop();
			if (Stands(Slot, Without))
			{
				return true;
			}
			// Along the link it hands on through, and along the links that hand on to it
			const EntitySlot Onward = Entities.Targets[Slot];
			if (Onward >= 0 && Onward != Without && SearchMarks[Onward] != Number)
			{
				SearchMarks[Onward] = Number;
				Open.Add(Onward);
			}
			ForEachAround(GetBox(Slot), [this, Slot, Without, Number, &Open](int32 X, int32 Y, int32 Level) {
				const EntitySlot Near = SlotAt(X, Y, Level);
				if (Near >= 0 && Near != Without && SearchMarks[Near] != Number && Entities.Targets[Near] == Slot)
				{
					SearchMarks[Near] = Number;
					Open.Add(Near);
				}
			});
		}
		return false;
	}

	bool FFactorySimulation::AreAllHeld() const
	{
		// Pieces joined by a link are one group, and a group is held when one of them stands
		TArray<EntitySlot> Group;
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			Group.Add(Slot);
		}
		const auto Find = [&Group](EntitySlot Slot) {
			while (Group[Slot] != Slot)
			{
				Group[Slot] = Group[Group[Slot]];
				Slot = Group[Slot];
			}
			return Slot;
		};
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			if (Entities.Headers[Slot].Kind != 0 && Entities.Targets[Slot] >= 0)
			{
				Group[Find(Slot)] = Find(Entities.Targets[Slot]);
			}
		}
		TArray<uint8> Stood;
		Stood.SetNumZeroed(Entities.Num());
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			if (Entities.Headers[Slot].Kind != 0 && Stands(Slot))
			{
				Stood[Find(Slot)] = 1;
			}
		}
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			if (Entities.Headers[Slot].Kind != 0 && Stood[Find(Slot)] == 0)
			{
				return false;
			}
		}
		return true;
	}

	int32 FFactorySimulation::FindStack(EntitySlot Slot, int32 First, int32 Count, ItemIndex Item, uint8 Limit) const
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

	int32 FFactorySimulation::InputStackFor(EntitySlot Slot, ItemIndex Item) const
	{
		const FMachineParams& Machine = MachineOf(Slot);
		if (Machine.InputSlots == 0)
		{
			return -1;
		}
		if (Machine.Recipe < 0)
		{
			return FindStack(Slot, 0, Machine.InputSlots, Item, Machine.InputLimit);
		}
		// The stack of a recipe's line is for its item alone
		for (int32 Index = 0; Index < Machine.InputSlots; ++Index)
		{
			if (Content.BoundItem(Machine, Index) == Item)
			{
				return Entities.Stacks[Slot * Stride + Index].Count < Content.StackLimit(Item, Machine.InputLimit) ? Slot * Stride + Index : -1;
			}
		}
		return -1;
	}

	bool FFactorySimulation::HasRoomForOutputs(EntitySlot Slot, const FMachineParams& Machine, const FRecipe& Recipe) const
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

	bool FFactorySimulation::HasInputs(EntitySlot Slot, const FRecipe& Recipe) const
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

	void FFactorySimulation::Put(EntitySlot Slot, int32 Stack, ItemIndex Item)
	{
		Entities.Stacks[Stack].Item = Item;
		++Entities.Stacks[Stack].Count;
		EntityHash.MarkDirty(Slot);
	}

	int32 FFactorySimulation::HandOnStack(EntitySlot Slot) const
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

	void FFactorySimulation::Give(EntitySlot Target, ItemIndex Item)
	{
		Put(Target, InputStackFor(Target, Item), Item);
		if (MachineOf(Target).IsStore())
		{
			++Delivered;
		}
	}

	void FFactorySimulation::HandOn()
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

	void FFactorySimulation::Work()
	{
		for (EntitySlot Slot = 0; Slot < Entities.Num(); ++Slot)
		{
			if (Entities.Headers[Slot].Kind == 0)
			{
				continue;
			}
			const FMachineParams& Machine = MachineOf(Slot);
			const FRecipe* Recipe = Content.GetRecipe(Machine);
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
} // namespace DFSim
