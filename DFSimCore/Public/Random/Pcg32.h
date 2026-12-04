// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// PCG-XSH-RR 32-bit generator (pcg-random.org). Its two words are the whole state, so they are saved,
	// hashed and snapshotted with the rest of the simulation. Give each system its own stream so that a new
	// random call in one system does not shift the results of the others.
	struct FPcg32
	{
		uint64 State = 0;
		uint64 Inc = 1;

		constexpr FPcg32() = default;

		constexpr FPcg32(uint64 InitState, uint64 StreamId) { Seed(InitState, StreamId); }

		constexpr void Seed(uint64 InitState, uint64 StreamId)
		{
			State = 0;
			Inc = (StreamId << 1) | 1;
			Next();
			State += InitState;
			Next();
		}

		constexpr uint32 Next()
		{
			const uint64 OldState = State;
			State = OldState * 6364136223846793005ULL + Inc;
			const uint32 XorShifted = static_cast<uint32>(((OldState >> 18) ^ OldState) >> 27);
			const uint32 Rot = static_cast<uint32>(OldState >> 59);
			return (XorShifted >> Rot) | (XorShifted << ((0u - Rot) & 31));
		}

		// Uniform in [0, Bound) without modulo bias. Bound must be > 0, otherwise 0 is returned.
		constexpr uint32 NextBounded(uint32 Bound)
		{
			if (Bound == 0)
			{
				return 0;
			}
			const uint32 Threshold = (0u - Bound) % Bound;
			for (;;)
			{
				const uint32 Value = Next();
				if (Value >= Threshold)
				{
					return Value % Bound;
				}
			}
		}
	};
} // namespace DFSim
