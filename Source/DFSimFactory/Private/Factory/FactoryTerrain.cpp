// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Factory/FactoryTerrain.h"

#include "Factory/FactoryUnits.h"
#include "Hash/StateHasher.h"
#include "Random/Pcg32.h"

namespace DFSim
{
	namespace
	{
		constexpr uint32 TerrainMagic = 0x54534644; // "DFST" in the bytes
		constexpr uint8 TerrainVersion = 1;
	} // namespace

	FTerrain::FTerrain(int32 InWidth, int32 InDepth) : Width(InWidth), Depth(InDepth)
	{
		Heights.SetNumZeroed((InWidth + 1) * (InDepth + 1));
		Kinds.SetNumZeroed(InWidth * InDepth);
		Resources.SetNumZeroed(InWidth * InDepth);
	}

	FTerrain FTerrain::MakeGenerated(uint64 Seed, int32 InWidth, int32 InDepth, int32 Deposits, int32 Radius)
	{
		FTerrain Terrain(InWidth, InDepth);
		FPcg32 Rng;
		Rng.Seed(Seed, 77);
		for (int32 Deposit = 0; Deposit < Deposits; ++Deposit)
		{
			const int32 CenterX = static_cast<int32>(Rng.NextBounded(static_cast<uint32>(InWidth)));
			const int32 CenterY = static_cast<int32>(Rng.NextBounded(static_cast<uint32>(InDepth)));
			for (int32 OffsetY = -Radius; OffsetY <= Radius; ++OffsetY)
			{
				for (int32 OffsetX = -Radius; OffsetX <= Radius; ++OffsetX)
				{
					const int32 Distance = (OffsetX < 0 ? -OffsetX : OffsetX) + (OffsetY < 0 ? -OffsetY : OffsetY);
					const int32 X = CenterX + OffsetX;
					const int32 Y = CenterY + OffsetY;
					if (Distance <= Radius && X >= 0 && X < InWidth && Y >= 0 && Y < InDepth)
					{
						Terrain.Resources[Y * InWidth + X] = 1;
					}
				}
			}
		}
		return Terrain;
	}

	int32 FTerrain::FlatHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const
	{
		const int32 First = HeightAt(X, Y);
		for (int32 Row = Y; Row <= Y + Rows; ++Row)
		{
			for (int32 Column = X; Column <= X + Columns; ++Column)
			{
				if (HeightAt(Column, Row) != First)
				{
					return -1;
				}
			}
		}
		return First;
	}

	int32 FTerrain::LowestHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const
	{
		int32 Lowest = HeightAt(X, Y);
		for (int32 Row = Y; Row <= Y + Rows; ++Row)
		{
			for (int32 Column = X; Column <= X + Columns; ++Column)
			{
				Lowest = HeightAt(Column, Row) < Lowest ? HeightAt(Column, Row) : Lowest;
			}
		}
		return Lowest;
	}

	int32 FTerrain::HighestHeight(int32 X, int32 Y, int32 Columns, int32 Rows) const
	{
		int32 Highest = HeightAt(X, Y);
		for (int32 Row = Y; Row <= Y + Rows; ++Row)
		{
			for (int32 Column = X; Column <= X + Columns; ++Column)
			{
				Highest = HeightAt(Column, Row) > Highest ? HeightAt(Column, Row) : Highest;
			}
		}
		return Highest;
	}

	bool FTerrain::IsValid() const
	{
		if (Width < 1 || Width > MaxSide || Depth < 1 || Depth > MaxSide || Heights.Num() != (Width + 1) * (Depth + 1) || Kinds.Num() != Width * Depth
			|| Resources.Num() != Width * Depth)
		{
			return false;
		}
		for (const int16 Height : Heights)
		{
			if (Height < 0 || Height >= MaxLevels)
			{
				return false;
			}
		}
		for (const uint8 Kind : Kinds)
		{
			if (Kind >= static_cast<uint8>(EGroundKind::Count))
			{
				return false;
			}
		}
		for (const uint8 Resource : Resources)
		{
			if (Resource > 1)
			{
				return false;
			}
		}
		return true;
	}

	uint64 FTerrain::HashGround() const
	{
		FStateHasher Hasher;
		Hasher.AddI32(Width);
		Hasher.AddI32(Depth);
		for (const int16 Height : Heights)
		{
			Hasher.AddU16(static_cast<uint16>(Height));
		}
		for (const uint8 Kind : Kinds)
		{
			Hasher.AddU8(Kind);
		}
		return Hasher.Finish();
	}

	uint64 FTerrain::Hash() const
	{
		FStateHasher Hasher;
		Hasher.AddU64(HashGround());
		for (const uint8 Resource : Resources)
		{
			Hasher.AddU8(Resource);
		}
		return Hasher.Finish();
	}

	void FTerrain::Save(FByteWriter& Out) const
	{
		Out.WriteU32(TerrainMagic);
		Out.WriteU8(TerrainVersion);
		Out.WriteI32(Width);
		Out.WriteI32(Depth);
		for (const int16 Height : Heights)
		{
			Out.WriteU16(static_cast<uint16>(Height));
		}
		for (const uint8 Kind : Kinds)
		{
			Out.WriteU8(Kind);
		}
		for (const uint8 Resource : Resources)
		{
			Out.WriteU8(Resource);
		}
	}

	bool FTerrain::Load(FByteReader& In, FTerrain& OutTerrain)
	{
		OutTerrain = FTerrain();
		if (In.ReadU32() != TerrainMagic || In.ReadU8() != TerrainVersion)
		{
			return false;
		}
		const int32 InWidth = In.ReadI32();
		const int32 InDepth = In.ReadI32();
		if (In.bFailed || InWidth < 1 || InWidth > MaxSide || InDepth < 1 || InDepth > MaxSide)
		{
			return false;
		}
		// The bytes the size says there are, checked before they are made room for
		const int64 Needed = static_cast<int64>(InWidth + 1) * (InDepth + 1) * 2 + static_cast<int64>(InWidth) * InDepth * 2;
		if (Needed != In.Remaining())
		{
			return false;
		}
		FTerrain Terrain(InWidth, InDepth);
		for (int16& Height : Terrain.Heights)
		{
			Height = static_cast<int16>(In.ReadU16());
		}
		for (uint8& Kind : Terrain.Kinds)
		{
			Kind = In.ReadU8();
		}
		for (uint8& Resource : Terrain.Resources)
		{
			Resource = In.ReadU8();
		}
		if (In.bFailed || !Terrain.IsValid())
		{
			return false;
		}
		OutTerrain = MoveTemp(Terrain);
		return true;
	}
} // namespace DFSim
