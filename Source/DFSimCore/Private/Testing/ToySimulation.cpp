// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Testing/ToySimulation.h"

namespace DFSim
{
	void FToySimulation::GetContentPacks(TArray<uint64>& Out) const
	{
		// The toy simulation has no content of its own
		(void)Out;
	}

	void FToySimulation::Step(const FCommand* Commands, int32 Count)
	{
		TArray<FCommand> Simulated;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Simulated.Add(Commands[Index]);
		}
		if (Toy.Tick == FaultTick)
		{
			FCommand Extra;
			Extra.Type = 0;
			Extra.Args[1] = 1;
			Simulated.Add(Extra);
		}
		Toy.Step(Simulated.GetData(), Simulated.Num());
	}
} // namespace DFSim
