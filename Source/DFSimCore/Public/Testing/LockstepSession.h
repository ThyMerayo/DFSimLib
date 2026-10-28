// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/LockstepQueue.h"
#include "Random/Pcg32.h"
#include "Replay/Command.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRecorder.h"
#include "Testing/ToySim.h"

namespace DFSim
{
	struct FLockstepSessionResult
	{
		// Every client ran all the ticks, every packet was accepted exactly once and nobody ended up with another state
		bool bAgreed = false;

		// What client 0 recorded
		FReplay Replay;
	};

	// Plays a whole game between PlayerCount clients, each with its own queue, toy simulation and recorder, over a
	// simulated network: every packet reaches every client (the sender included) after a random delay of one to
	// MaxLatency steps, so packets overtake each other. Inputs, delays and the order of delivery all derive from Seed,
	// so the result is the same on every platform and compiler.
	[[nodiscard]] inline FLockstepSessionResult RunLockstepSession(uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount, uint32 InputDelay)
	{
		constexpr uint32 MaxLatency = 5;
		constexpr uint32 MaxCommands = 3;

		struct FPacket
		{
			uint16 To = 0;
			uint16 From = 0;
			uint32 Tick = 0;
			int32 Count = 0;
			FCommand Commands[MaxCommands];
		};

		struct FClient
		{
			FClient(uint16 Players, uint32 Delay, uint64 InSeed, uint32 Interval) : Queue(Players, Delay), Recorder(FToySim::Version, InSeed, Interval), NextIssue(Delay) { Sim.Init(InSeed); }

			FLockstepQueue Queue;
			FToySim Sim;
			FReplayRecorder Recorder;
			// The next tick this client still has to send its own input for
			uint32 NextIssue;
		};

		FLockstepSessionResult Result;
		if (PlayerCount == 0)
		{
			return Result;
		}

		TArray<FClient> Clients;
		for (uint16 Player = 0; Player < PlayerCount; ++Player)
		{
			Clients.Add(FClient(PlayerCount, InputDelay, Seed, ChecksumInterval));
		}

		// Packets in flight, by the step they arrive on
		TArray<FPacket> Mailboxes[MaxLatency + 1];
		FPcg32 Network(Seed, 2);
		bool bPacketsOk = true;

		// Generous: a client advances at least one tick every InputDelay + MaxLatency steps or the session has stalled
		const uint64 MaxSteps = static_cast<uint64>(TickCount + 1) * (InputDelay + MaxLatency + 2);
		int32 Finished = 0;
		for (uint64 Step = 0; Finished < Clients.Num() && Step < MaxSteps; ++Step)
		{
			TArray<FPacket>& Arriving = Mailboxes[Step % (MaxLatency + 1)];
			for (int32 Index = 0; Index < Arriving.Num(); ++Index)
			{
				const FPacket& Packet = Arriving[Index];
				bPacketsOk &= Clients[Packet.To].Queue.Submit(Packet.From, Packet.Tick, Packet.Commands, Packet.Count) == ESubmitResult::Accepted;
			}
			Arriving.Reset();

			Finished = 0;
			for (int32 ClientIndex = 0; ClientIndex < Clients.Num(); ++ClientIndex)
			{
				FClient& Client = Clients[ClientIndex];
				TArray<FCommand> TickCommands;
				while (Client.Queue.NextTick() < TickCount)
				{
					// Send the input for every tick the client has reached; the first InputDelay ticks need none
					while (Client.NextIssue <= Client.Queue.ScheduledTick(Client.Queue.NextTick()) && Client.NextIssue < TickCount)
					{
						// Its own stream per player and tick, so the input does not depend on the order clients run in
						FPcg32 Input(Seed ^ (static_cast<uint64>(Client.NextIssue) * 0x9E3779B97F4A7C15ull), 16 + static_cast<uint64>(ClientIndex));
						FPacket Packet;
						Packet.From = static_cast<uint16>(ClientIndex);
						Packet.Tick = Client.NextIssue;
						Packet.Count = static_cast<int32>(Input.NextBounded(MaxCommands + 1));
						for (int32 Command = 0; Command < Packet.Count; ++Command)
						{
							Packet.Commands[Command].Type = static_cast<uint16>(Input.NextBounded(3));
							for (int32 Arg = 0; Arg < 4; ++Arg)
							{
								Packet.Commands[Command].Args[Arg] = static_cast<int32>(Input.Next());
							}
						}
						for (uint16 To = 0; To < PlayerCount; ++To)
						{
							Packet.To = To;
							Mailboxes[(Step + 1 + Network.NextBounded(MaxLatency)) % (MaxLatency + 1)].Add(Packet);
						}
						++Client.NextIssue;
					}

					if (!Client.Queue.PopTick(TickCommands))
					{
						break;
					}
					Client.Sim.Step(TickCommands.GetData(), TickCommands.Num());
					Client.Recorder.RecordTick(TickCommands.GetData(), TickCommands.Num());
					if (Client.Recorder.ChecksumDue())
					{
						Client.Recorder.RecordChecksum(Client.Sim.Hash());
					}
				}
				Finished += Client.Queue.NextTick() >= TickCount ? 1 : 0;
			}
		}

		const FReplay& First = Clients[0].Recorder.GetReplay();
		Result.Replay = First;
		Result.bAgreed = bPacketsOk && Finished == Clients.Num();
		for (int32 ClientIndex = 1; Result.bAgreed && ClientIndex < Clients.Num(); ++ClientIndex)
		{
			const FReplay& Other = Clients[ClientIndex].Recorder.GetReplay();
			bool bSame = Other.Commands.Num() == First.Commands.Num() && Other.Checksums.Num() == First.Checksums.Num();
			for (int32 Index = 0; bSame && Index < First.Commands.Num(); ++Index)
			{
				bSame = First.Commands[Index] == Other.Commands[Index];
			}
			for (int32 Index = 0; bSame && Index < First.Checksums.Num(); ++Index)
			{
				bSame = First.Checksums[Index] == Other.Checksums[Index];
			}
			Result.bAgreed = bSame;
		}
		return Result;
	}
} // namespace DFSim
