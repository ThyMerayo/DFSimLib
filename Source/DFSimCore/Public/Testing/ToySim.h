// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Hash/StateHasher.h"
#include "Math/Fixed.h"
#include "Random/Pcg32.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// Placeholder simulation that exercises the same machinery the real one will: fixed-point multiply and divide with
	// wrapping, an owned RNG, and player commands, hashed field by field. It exists so the replay and checksum
	// pipeline can be tested before the factory simulation does; change its rules and every golden checksum changes.
	struct DFSIMCORE_API FToySim
	{
		static constexpr uint32 Version = 1;
		static constexpr int32 CellCount = 64;

		TArray<FFixed> Cells;
		FPcg32 Rng;
		uint32 Tick = 0;

		void Init(uint64 Seed);

		void Step(const FCommand* Commands, int32 Count);

		void Save(FByteWriter& Out) const;

		// Returns false, leaving the simulation as it was, when the bytes are truncated or cannot be a saved state
		[[nodiscard]] bool Load(FByteReader& In);

		[[nodiscard]] uint64 Hash() const;

	private:
		[[nodiscard]] static int32 CellIndex(int32 Value) { return static_cast<int32>(static_cast<uint32>(Value) % static_cast<uint32>(CellCount)); }

		void Apply(const FCommand& Command);
	};
} // namespace DFSim
