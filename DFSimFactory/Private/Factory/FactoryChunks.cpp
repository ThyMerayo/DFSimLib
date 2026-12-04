// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Factory/FactoryChunks.h"

#include "Algo/Sort.h"

namespace DFSim
{
	FChunkIndex::FChunkIndex()
	{
		Chunks.SetNum(ChunksPerSide * ChunksPerSide);
	}

	bool FChunkIndex::IsListable(EntitySlot Slot, const FCellBox& Box)
	{
		return Slot >= 0 && IsInWorld(Box) && Box.Width <= CellsPerChunk && Box.Depth <= CellsPerChunk && Box.Height <= MaxBoxHeight;
	}

	int32 FChunkIndex::LowerBound(const TArray<FChunkEntry>& Chunk, int32 Level, EntitySlot Slot)
	{
		int32 Low = 0;
		int32 High = Chunk.Num();
		while (Low < High)
		{
			const int32 Middle = Low + (High - Low) / 2;
			const FChunkEntry& Entry = Chunk[Middle];
			if (Entry.Level() < Level || (Entry.Level() == Level && Entry.Slot < Slot))
			{
				Low = Middle + 1;
			}
			else
			{
				High = Middle;
			}
		}
		return Low;
	}

	bool FChunkIndex::Add(EntitySlot Slot, const FCellBox& Box)
	{
		if (!IsListable(Slot, Box))
		{
			return false;
		}
		const FChunkRange Range = ChunksTouched(Box);
		const int32 Level = Box.Corner.Level;

		// Nothing is changed unless every chunk can take it
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				const TArray<FChunkEntry>& Chunk = ChunkAt(X, Y);
				const int32 At = LowerBound(Chunk, Level, Slot);
				if (At < Chunk.Num() && Chunk[At].Level() == Level && Chunk[At].Slot == Slot)
				{
					return false;
				}
			}
		}
		FChunkEntry Entry;
		Entry.Slot = Slot;
		Entry.Box = Box;
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				TArray<FChunkEntry>& Chunk = ChunkAt(X, Y);
				Chunk.Insert(Entry, LowerBound(Chunk, Level, Slot));
				++Entries;
			}
		}
		return true;
	}

	bool FChunkIndex::Remove(EntitySlot Slot, const FCellBox& Box)
	{
		if (!IsListable(Slot, Box))
		{
			return false;
		}
		const FChunkRange Range = ChunksTouched(Box);
		const int32 Level = Box.Corner.Level;
		const auto Find = [&](int32 X, int32 Y) {
			const TArray<FChunkEntry>& Chunk = ChunkAt(X, Y);
			const int32 At = LowerBound(Chunk, Level, Slot);
			// The entry must be this structure's, with the box it was added with: another box means the caller's idea of where it is has gone stale
			const bool bFound = At < Chunk.Num() && Chunk[At].Level() == Level && Chunk[At].Slot == Slot && Chunk[At].Box.Corner == Box.Corner && Chunk[At].Box.Width == Box.Width
				&& Chunk[At].Box.Depth == Box.Depth && Chunk[At].Box.Height == Box.Height;
			return bFound ? At : -1;
		};
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				if (Find(X, Y) < 0)
				{
					return false;
				}
			}
		}
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				ChunkAt(X, Y).RemoveAt(Find(X, Y));
				--Entries;
			}
		}
		return true;
	}

	bool FChunkIndex::IsFree(const FCellBox& Box) const
	{
		check(IsInWorld(Box));
		const int32 Top = Box.Corner.Level + Box.Height;
		const FChunkRange Range = ChunksTouched(Box);
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				const TArray<FChunkEntry>& Chunk = ChunkAt(X, Y);
				// A box that starts lower than this cannot reach the query, and one that starts at or above its top cannot either
				for (int32 At = LowerBound(Chunk, Box.Corner.Level - (MaxBoxHeight - 1), -1); At < Chunk.Num() && Chunk[At].Level() < Top; ++At)
				{
					if (Overlaps(Chunk[At].Box, Box))
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	void FChunkIndex::Find(const FCellBox& Query, TArray<EntitySlot>& OutSlots) const
	{
		check(IsInWorld(Query));
		const int32 First = OutSlots.Num();
		const int32 Top = Query.Corner.Level + Query.Height;
		const FChunkRange Range = ChunksTouched(Query);
		for (int32 Y = Range.MinY; Y <= Range.MaxY; ++Y)
		{
			for (int32 X = Range.MinX; X <= Range.MaxX; ++X)
			{
				const TArray<FChunkEntry>& Chunk = ChunkAt(X, Y);
				for (int32 At = LowerBound(Chunk, Query.Corner.Level - (MaxBoxHeight - 1), -1); At < Chunk.Num() && Chunk[At].Level() < Top; ++At)
				{
					if (Overlaps(Chunk[At].Box, Query))
					{
						OutSlots.Add(Chunk[At].Slot);
					}
				}
			}
		}
		// A structure in several chunks was found in each: ascending and once
		Algo::Sort(MakeArrayView(OutSlots).Slice(First, OutSlots.Num() - First));
		int32 Kept = First;
		for (int32 Index = First; Index < OutSlots.Num(); ++Index)
		{
			if (Index == First || OutSlots[Index] != OutSlots[Kept - 1])
			{
				OutSlots[Kept++] = OutSlots[Index];
			}
		}
		OutSlots.SetNum(Kept, EAllowShrinking::No);
	}

	EntitySlot FChunkIndex::At(const FCell& Cell) const
	{
		FCellBox Box;
		Box.Corner = Cell;
		check(IsInWorld(Box));
		const TArray<FChunkEntry>& Chunk = ChunkAt(ChunkOf(Cell.X), ChunkOf(Cell.Y));
		for (int32 At = LowerBound(Chunk, Cell.Level - (MaxBoxHeight - 1), -1); At < Chunk.Num() && Chunk[At].Level() <= Cell.Level; ++At)
		{
			if (Contains(Chunk[At].Box, Cell))
			{
				return Chunk[At].Slot;
			}
		}
		return -1;
	}

	TConstArrayView<FChunkEntry> FChunkIndex::GetChunk(int32 ChunkX, int32 ChunkY) const
	{
		check(ChunkX >= 0 && ChunkX < ChunksPerSide && ChunkY >= 0 && ChunkY < ChunksPerSide);
		return ChunkAt(ChunkX, ChunkY);
	}

	void FChunkIndex::Reset()
	{
		for (TArray<FChunkEntry>& Chunk : Chunks)
		{
			Chunk.Reset();
		}
		Entries = 0;
	}
} // namespace DFSim
