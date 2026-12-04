// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// Cuts bytes into chunks of at most ChunkSize, in order, for a transport that carries messages of limited size
	inline void SplitBlob(const TArray<uint8>& Bytes, int32 ChunkSize, TArray<TArray<uint8>>& OutChunks)
	{
		OutChunks.Reset();
		const int32 Size = ChunkSize > 0 ? ChunkSize : 1;
		for (int32 Offset = 0; Offset < Bytes.Num(); Offset += Size)
		{
			const int32 Count = Bytes.Num() - Offset < Size ? Bytes.Num() - Offset : Size;
			TArray<uint8> Chunk;
			Chunk.Reserve(Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Chunk.Add(Bytes[Offset + Index]);
			}
			OutChunks.Add(Chunk);
		}
	}

	// Puts the chunks of a blob back together. The size is announced first, which is checked against a limit before
	// anything is allocated, and the chunks must then arrive in order, each exactly where the previous one ended and
	// none beyond the announced size: a transport that is reliable and ordered, as the engine's reliable RPCs are,
	// never breaks that, so anything else is refused rather than guessed at.
	class FBlobAssembler
	{
	public:
		FBlobAssembler(uint32 InTotal, uint32 MaxTotal) : Total(InTotal), bValid(InTotal > 0 && InTotal <= MaxTotal)
		{
			if (bValid)
			{
				Bytes.Reserve(static_cast<int32>(Total));
			}
		}

		// False when the announced size was refused, so nothing is accepted
		[[nodiscard]] bool IsValid() const { return bValid; }

		// Appends the next chunk. Returns false, changing nothing, for an empty chunk, a chunk that is not at the next
		// offset or that would pass the announced size.
		[[nodiscard]] bool Add(uint32 Offset, const uint8* Data, int32 Size)
		{
			if (!bValid || Size <= 0 || Offset != static_cast<uint32>(Bytes.Num()) || static_cast<uint64>(Offset) + static_cast<uint64>(Size) > Total)
			{
				return false;
			}
			for (int32 Index = 0; Index < Size; ++Index)
			{
				Bytes.Add(Data[Index]);
			}
			return true;
		}

		[[nodiscard]] bool IsComplete() const { return bValid && static_cast<uint32>(Bytes.Num()) == Total; }

		[[nodiscard]] const TArray<uint8>& GetBytes() const { return Bytes; }

	private:
		uint32 Total;
		bool bValid;
		TArray<uint8> Bytes;
	};
} // namespace DFSim
