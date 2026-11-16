// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"

namespace DFSim
{
	// What the ground under a cell lets be built on
	enum class EGroundKind : uint8
	{
		// Anything may be built
		Buildable = 0,
		// Nothing may be built: water, a cliff and the like
		Blocked,
		Count
	};

	// The terrain of the world as the simulation reads it: baked data, never generated or changed while a world runs (see Requirements, Terrain). It has three
	// layers over a map of Width by Depth cells:
	//   - a height in levels for every point of the lattice the cells sit on, (Width + 1) by (Depth + 1) points (the corners of the cells), at least 0 and under
	//     MaxLevels;
	//   - the kind of ground of every cell (EGroundKind);
	//   - the resource of every cell: 0 for none, 1 for ore. What is left of a deposit is simulation state, which the prototype does not have yet.
	// The heights and the kinds of ground are immutable once a simulation has them, and a save holds their hash and not their bytes, so a world loads only into the
	// ground it was made on. The resources are the deposits as they stand, which are state: a save holds them and a load puts them back. The simulation keeps its
	// own copy of all of it, as the map is not streamed per peer.
	struct DFSIMFACTORY_API FTerrain
	{
		int32 Width = 0;
		int32 Depth = 0;

		// Row by row, (Width + 1) per row
		TArray<int16> Heights;

		// Row by row, Width per row
		TArray<uint8> Kinds;
		TArray<uint8> Resources;

		FTerrain() = default;

		// Flat at level 0, everywhere buildable, with no resource
		FTerrain(int32 InWidth, int32 InDepth);

		// What the prototype's world was before terrain was data: flat, buildable, and a few diamonds of ore around cells a generator seeded with Seed picks. It is
		// a function of its arguments and nothing else, so every peer makes the same, but a real map is baked and not made.
		[[nodiscard]] static FTerrain MakeGenerated(uint64 Seed, int32 InWidth, int32 InDepth, int32 Deposits, int32 Radius);

		[[nodiscard]] int32 HeightAt(int32 X, int32 Y) const { return Heights[Y * (Width + 1) + X]; }
		[[nodiscard]] uint8 KindAt(int32 X, int32 Y) const { return Kinds[Y * Width + X]; }
		[[nodiscard]] uint8 ResourceAt(int32 X, int32 Y) const { return Resources[Y * Width + X]; }

		// The level of the ground under a footprint of Columns by Rows cells whose lowest column and row are X, Y: the height of its lattice points if they all are
		// the same, and -1 if there is a step in it (a footprint on the ground must be flat). The footprint must be on the map.
		[[nodiscard]] int32 FlatHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const;

		// The lowest of those lattice points
		[[nodiscard]] int32 LowestHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const;

		// And the highest: a footprint at or above it is over the ground, not in it
		[[nodiscard]] int32 HighestHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const;

		// Whether the layers are the size the map says and hold only values the simulation knows: the numbers of cells are in range, heights are from 0 to under
		// MaxLevels, kinds are kinds and resources are 0 or 1
		[[nodiscard]] bool IsValid() const;

		// The hash of all of it, and of the layers that never change in a world, the heights and the kinds of ground, alone: the resources are what is left of the
		// deposits, which is state a save holds
		[[nodiscard]] uint64 Hash() const;
		[[nodiscard]] uint64 HashGround() const;

		// Writes the terrain as bytes: a magic number, a version, the size, then each layer
		void Save(FByteWriter& Out) const;

		// Reads what Save wrote, into OutTerrain. False, with OutTerrain empty, when the bytes are cut short, have bytes after the end, give a size that is not 1 to
		// MaxSide, or are not valid terrain.
		[[nodiscard]] static bool Load(FByteReader& In, FTerrain& OutTerrain);

		// The most cells on a side a terrain read from bytes may have, so that a size that is a lie is refused before anything is made of it
		static constexpr int32 MaxSide = 4096;
	};
} // namespace DFSim
