// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/Simulation.h"
#include "Testing/ToySim.h"

namespace DFSim
{
	// The toy simulation behind the ISimulation interface, for testing what drives a simulation. It can be broken on
	// one tick, the way a nondeterminism bug would: while running FaultTick it simulates one command nobody sent.
	struct DFSIMCORE_API FToySimulation : ISimulation
	{
		static constexpr uint32 NoFault = 0xffffffffu;

		explicit FToySimulation(uint64 Seed) { Toy.Init(Seed); }

		void Step(const FCommand* Commands, int32 Count) override;

		[[nodiscard]] uint64 Hash() const override { return Toy.Hash(); }
		[[nodiscard]] uint32 GetTick() const override { return Toy.Tick; }
		void Save(FByteWriter& Out) const override { Toy.Save(Out); }
		[[nodiscard]] bool Load(FByteReader& In) override { return Toy.Load(In); }
		void GetContentPacks(TArray<uint64>& Out) const override;

		FToySim Toy;
		uint32 FaultTick = NoFault;
	};
} // namespace DFSim
