// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// A recorded game: the seed, the commands of every tick and the checksum of the simulation state every
	// ChecksumInterval ticks. Replaying the commands must reproduce the checksums on every platform and compiler.
	// The byte format is explicit and versioned, and reading rejects anything inconsistent instead of trusting it.
	struct DFSIMCORE_API FReplay
	{
		// "DFRP" read as little-endian bytes
		static constexpr uint32 Magic = 0x50524644;
		static constexpr uint32 FormatVersion = 1;

		// Identifies the simulation rules the replay was recorded with; the caller decides what is compatible
		uint32 SimVersion = 0;
		uint64 Seed = 0;
		uint32 TickCount = 0;
		uint32 ChecksumInterval = 1;

		// Sorted by Tick. The order inside a tick is the execution order.
		TArray<FCommand> Commands;

		// Checksums[N] is the state hash after (N + 1) * ChecksumInterval ticks
		TArray<uint64> Checksums;

		void Write(FByteWriter& Out) const;

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FReplay& Out);
	};
} // namespace DFSim
