// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Replay/ReplayRecorder.h"

#include "Lockstep/Simulation.h"

namespace DFSim
{
	void FReplayRecorder::SetContentPacks(const ISimulation& Sim)
	{
		Sim.GetContentPacks(Replay.ContentPacks);
		Replay.WorldId = Sim.GetWorldId();
	}
} // namespace DFSim
