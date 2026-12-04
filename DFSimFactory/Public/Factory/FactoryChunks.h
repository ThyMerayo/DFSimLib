// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryTypes.h"
#include "Factory/FactoryUnits.h"

namespace DFSim
{
	// One structure in a chunk: which slot, and its whole box, so a query reads the box without looking the structure up
	struct FChunkEntry
	{
		EntitySlot Slot = -1;
		FCellBox Box;

		// The height of the bottom of the box, which is what a chunk is sorted by
		[[nodiscard]] int32 Level() const { return Box.Corner.Level; }
	};
	static_assert(sizeof(FChunkEntry) == 16, "an entry is a slot and a box of seven 16-bit numbers");

	// Where the structures of the world are, by place: a dense array of chunks (CellsPerChunk cells on a side, ChunksPerSide on a side of the world), each holding the
	// structures whose box touches it. A box up to a chunk wide and deep touches at most four chunks and is listed in each. A chunk is kept sorted by the height of the
	// bottom of each box and then by slot, so a query narrows to a range of heights by binary search (a box is at most MaxBoxHeight tall, which bounds how far below
	// a query to look) and a tower or a dense stack does not slow down the queries for the rest of its chunk.
	//
	// It is derived from the structures and neither saved nor hashed: a loaded world is indexed again by adding its structures. What it answers does not depend on the
	// order they were added in, since a chunk's order is by height and slot and a query's result is by slot.
	class DFSIMFACTORY_API FChunkIndex
	{
	public:
		FChunkIndex();

		// Lists a structure's box in every chunk it touches. False, and nothing changes, when the slot is negative, the box is not wholly in the world, it is wider or
		// deeper than a chunk or taller than MaxBoxHeight, or the slot is already listed at that height
		[[nodiscard]] bool Add(EntitySlot Slot, const FCellBox& Box);

		// Takes a structure out of every chunk it was listed in, given the box it was added with. False, and nothing changes, when it is not listed there
		[[nodiscard]] bool Remove(EntitySlot Slot, const FCellBox& Box);

		// Whether no structure's box overlaps the box: what a placement asks
		[[nodiscard]] bool IsFree(const FCellBox& Box) const;

		// Appends the slots of the structures whose box overlaps the query, in ascending order and each once (a structure in several chunks is found once)
		void Find(const FCellBox& Query, TArray<EntitySlot>& OutSlots) const;

		// The slot of the structure whose box contains a cell, or -1; the cell must be in the world
		[[nodiscard]] EntitySlot At(const FCell& Cell) const;

		// What a chunk holds, in order (by the height of the bottom, then by slot); the chunk's column and row must be in the world
		[[nodiscard]] TConstArrayView<FChunkEntry> GetChunk(int32 ChunkX, int32 ChunkY) const;

		// How many entries there are in all (a structure counts once for each chunk it touches)
		[[nodiscard]] int32 NumEntries() const { return Entries; }

		// Empties every chunk
		void Reset();

	private:
		[[nodiscard]] static bool IsListable(EntitySlot Slot, const FCellBox& Box);

		// The index in a chunk of the first entry that is not before (Level, Slot)
		[[nodiscard]] static int32 LowerBound(const TArray<FChunkEntry>& Chunk, int32 Level, EntitySlot Slot);

		[[nodiscard]] TArray<FChunkEntry>& ChunkAt(int32 ChunkX, int32 ChunkY) { return Chunks[ChunkY * ChunksPerSide + ChunkX]; }
		[[nodiscard]] const TArray<FChunkEntry>& ChunkAt(int32 ChunkX, int32 ChunkY) const { return Chunks[ChunkY * ChunksPerSide + ChunkX]; }

		TArray<TArray<FChunkEntry>> Chunks;
		int32 Entries = 0;
	};
} // namespace DFSim
