// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// Space, as the simulation measures it: a grid of cells of 1 m in all three axes, and a height is a level of 1 m. Every position and size is a whole number of
	// cells, so nothing is rounded and an overlap test compares integer ranges. See Requirements and scale, Units and coordinates.

	// The world is this many cells on a side (the exact side is still open, 4096 is proposed), so x and y fit 12 bits and are held in 16
	constexpr int32 WorldSide = 4096;

	// The build height, in levels from the world's zero level: above it is out of bounds. One limit for the whole world, to be set by profiling
	constexpr int32 MaxLevels = 1000;

	// How many cells a chunk is on a side (proposed), so a world holds WorldSide / CellsPerChunk of them on a side
	constexpr int32 CellsPerChunk = 16;
	constexpr int32 ChunksPerSide = WorldSide / CellsPerChunk;

	// The tallest a structure's box can be, in levels (proposed): a taller thing is made of pieces, as a vertical conveyor is. It bounds how far below a query a
	// box can start and still reach it, which is what lets a chunk be searched by height
	constexpr int32 MaxBoxHeight = 32;

	// A cell: its column, its row and its level. A position is the corner of a box, the lowest of each
	struct FCell
	{
		int16 X = 0;
		int16 Y = 0;
		int16 Level = 0;

		[[nodiscard]] friend bool operator==(const FCell& A, const FCell& B) { return A.X == B.X && A.Y == B.Y && A.Level == B.Level; }
	};

	// A box of whole cells: its corner (the lowest cell of each axis) and how many cells it covers in width (x), depth (y) and height (levels), each at least 1
	struct FCellBox
	{
		FCell Corner;
		int16 Width = 1;
		int16 Depth = 1;
		int16 Height = 1;
	};

	// The chunks a box touches: an inclusive range of chunk columns and rows
	struct FChunkRange
	{
		int32 MinX = 0;
		int32 MinY = 0;
		int32 MaxX = 0;
		int32 MaxY = 0;

		[[nodiscard]] int32 Count() const { return (MaxX - MinX + 1) * (MaxY - MinY + 1); }
	};

	// The quotient and remainder that round down, as a chunk lookup needs: C++ rounds toward zero, which puts -1 / 16 in chunk 0 instead of chunk -1. The divisor must
	// be positive. Every place that needs a floor uses these, and they are tested at the borders.
	[[nodiscard]] DFSIMFACTORY_API int32 FloorDiv(int32 Value, int32 Divisor);
	[[nodiscard]] DFSIMFACTORY_API int32 FloorMod(int32 Value, int32 Divisor);

	// The chunk a column or row of cells is in, and its place inside the chunk (0 to CellsPerChunk - 1)
	[[nodiscard]] DFSIMFACTORY_API int32 ChunkOf(int32 Cell);
	[[nodiscard]] DFSIMFACTORY_API int32 CellInChunk(int32 Cell);

	// Whether a box lies wholly inside the world: every size at least 1, the corner at or above zero on all axes, and the far side within WorldSide and MaxLevels
	[[nodiscard]] DFSIMFACTORY_API bool IsInWorld(const FCellBox& Box);

	// Whether a cell is inside a box
	[[nodiscard]] DFSIMFACTORY_API bool Contains(const FCellBox& Box, const FCell& Cell);

	// Whether two boxes share a cell: boxes that only touch, face to face, do not overlap
	[[nodiscard]] DFSIMFACTORY_API bool Overlaps(const FCellBox& A, const FCellBox& B);

	// The chunks a box in the world touches (a box at most one chunk wide and deep touches at most four)
	[[nodiscard]] DFSIMFACTORY_API FChunkRange ChunksTouched(const FCellBox& Box);

	// Areas, volumes and distances are worked out in 64 bits
	[[nodiscard]] DFSIMFACTORY_API int64 Footprint(const FCellBox& Box);
	[[nodiscard]] DFSIMFACTORY_API int64 Volume(const FCellBox& Box);
	[[nodiscard]] DFSIMFACTORY_API int64 DistanceSquared(const FCell& A, const FCell& B);
} // namespace DFSim
