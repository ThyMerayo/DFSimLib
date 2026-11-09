// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Factory/FactoryUnits.h"

namespace DFSim
{
	int32 FloorDiv(int32 Value, int32 Divisor)
	{
		check(Divisor > 0);
		const int32 Quotient = Value / Divisor;
		// Division rounds toward zero: a negative value with a remainder is one too high
		return (Value % Divisor != 0 && Value < 0) ? Quotient - 1 : Quotient;
	}

	int32 FloorMod(int32 Value, int32 Divisor)
	{
		return Value - FloorDiv(Value, Divisor) * Divisor;
	}

	int32 ChunkOf(int32 Cell)
	{
		return FloorDiv(Cell, CellsPerChunk);
	}

	int32 CellInChunk(int32 Cell)
	{
		return FloorMod(Cell, CellsPerChunk);
	}

	bool IsInWorld(const FCellBox& Box)
	{
		if (Box.Width < 1 || Box.Depth < 1 || Box.Height < 1)
		{
			return false;
		}
		const FCell& Corner = Box.Corner;
		return Corner.X >= 0 && Corner.Y >= 0 && Corner.Level >= 0 && Corner.X + static_cast<int32>(Box.Width) <= WorldSide && Corner.Y + static_cast<int32>(Box.Depth) <= WorldSide
			&& Corner.Level + static_cast<int32>(Box.Height) <= MaxLevels;
	}

	bool Contains(const FCellBox& Box, const FCell& Cell)
	{
		return Cell.X >= Box.Corner.X && Cell.X < Box.Corner.X + static_cast<int32>(Box.Width) && Cell.Y >= Box.Corner.Y && Cell.Y < Box.Corner.Y + static_cast<int32>(Box.Depth)
			&& Cell.Level >= Box.Corner.Level && Cell.Level < Box.Corner.Level + static_cast<int32>(Box.Height);
	}

	bool Overlaps(const FCellBox& A, const FCellBox& B)
	{
		// Two ranges of cells share one when each starts before the other ends, on every axis
		const auto Shares = [](int32 StartA, int32 SizeA, int32 StartB, int32 SizeB) { return StartA < StartB + SizeB && StartB < StartA + SizeA; };
		return Shares(A.Corner.X, A.Width, B.Corner.X, B.Width) && Shares(A.Corner.Y, A.Depth, B.Corner.Y, B.Depth) && Shares(A.Corner.Level, A.Height, B.Corner.Level, B.Height);
	}

	FChunkRange ChunksTouched(const FCellBox& Box)
	{
		check(IsInWorld(Box));
		FChunkRange Range;
		Range.MinX = ChunkOf(Box.Corner.X);
		Range.MinY = ChunkOf(Box.Corner.Y);
		Range.MaxX = ChunkOf(Box.Corner.X + Box.Width - 1);
		Range.MaxY = ChunkOf(Box.Corner.Y + Box.Depth - 1);
		return Range;
	}

	int64 Footprint(const FCellBox& Box)
	{
		return static_cast<int64>(Box.Width) * Box.Depth;
	}

	int64 Volume(const FCellBox& Box)
	{
		return Footprint(Box) * Box.Height;
	}

	int64 DistanceSquared(const FCell& A, const FCell& B)
	{
		const int64 X = static_cast<int64>(A.X) - B.X;
		const int64 Y = static_cast<int64>(A.Y) - B.Y;
		const int64 Level = static_cast<int64>(A.Level) - B.Level;
		return X * X + Y * Y + Level * Level;
	}
} // namespace DFSim
