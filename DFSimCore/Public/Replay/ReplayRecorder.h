// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/Simulation.h"
#include "Replay/Command.h"
#include "Replay/Replay.h"

namespace DFSim
{
	// Builds an FReplay while a game runs. Per tick, after the simulation has stepped:
	//   Recorder.RecordTick(Commands, Count);
	//   if (Recorder.ChecksumDue()) { Recorder.RecordChecksum(Sim.Hash()); }
	// The commands must carry the tick they ran on, which FLockstepQueue::PopTick guarantees.
	class FReplayRecorder
	{
	public:
		FReplayRecorder(uint32 SimVersion, uint64 Seed, uint32 ChecksumInterval)
		{
			Replay.SimVersion = SimVersion;
			Replay.Seed = Seed;
			Replay.ChecksumInterval = ChecksumInterval > 0 ? ChecksumInterval : 1;
		}

		// The mods of the game, as the simulation lists them (ISimulation::GetContentPacks)
		void SetContentPacks(const ISimulation& Sim);

		void RecordTick(const FCommand* Commands, int32 Count)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Replay.Commands.Add(Commands[Index]);
			}
			++Replay.TickCount;
		}

		// True when the tick just recorded ends a checksum interval and its checksum is not recorded yet
		[[nodiscard]] bool ChecksumDue() const { return Replay.TickCount % Replay.ChecksumInterval == 0 && static_cast<uint32>(Replay.Checksums.Num()) < Replay.TickCount / Replay.ChecksumInterval; }

		void RecordChecksum(uint64 Hash) { Replay.Checksums.Add(Hash); }

		[[nodiscard]] const FReplay& GetReplay() const { return Replay; }

	private:
		FReplay Replay;
	};
} // namespace DFSim
