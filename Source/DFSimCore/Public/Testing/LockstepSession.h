// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Hash/StateHasher.h"
#include "Lockstep/DesyncDetector.h"
#include "Lockstep/InputMessage.h"
#include "Lockstep/LockstepQueue.h"
#include "Lockstep/MessageHeader.h"
#include "Random/Pcg32.h"
#include "Replay/Command.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRecorder.h"
#include "Testing/ToySim.h"

namespace DFSim
{
	// Breaks one client's simulation on purpose, the way a nondeterminism bug would: while running Tick, that client
	// simulates one command the others never received. Client < 0 means no fault.
	struct FLockstepFault
	{
		int32 Client = -1;
		uint32 Tick = 0;
	};

	struct FLockstepSessionResult
	{
		// Every client ran all the ticks, every packet was accepted exactly once, nobody ended up with another state
		// and no client found a desync
		bool bAgreed = false;

		// How many clients' desync detectors reported a desync, and whether they all reported the same one
		int32 ClientsDetecting = 0;
		bool bReportsMatch = false;

		// Everything the clients sent, as bytes: how many and a hash of them in sending order, so that the byte formats
		// are part of what the cross-compiler comparison checks
		uint64 WireBytes = 0;
		uint64 WireHash = 0;

		// What client 0 recorded
		FReplay Replay;

		// Client 0's desync report; meaningful when ClientsDetecting is not zero
		FDesyncReport Desync;
	};

	// Plays a whole game between PlayerCount clients, each with its own queue, toy simulation, recorder and desync
	// detector, over a simulated network: every message, input or checksum, is serialized to bytes and reaches every
	// client (the sender included), where it is parsed again, after a random delay of one to MaxLatency steps, so
	// messages overtake each other. Inputs, delays and the order of
	// delivery all derive from Seed, so the result is the same on every platform and compiler.
	[[nodiscard]] inline FLockstepSessionResult RunLockstepSession(
		uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount, uint32 InputDelay, FLockstepFault Fault = FLockstepFault())
	{
		constexpr uint32 MaxLatency = 5;
		constexpr uint32 MaxCommandsPerTick = 3;

		struct FPacket
		{
			uint16 To = 0;
			TArray<uint8> Bytes;
		};

		struct FClient
		{
			FClient(uint16 Players, uint32 Delay, uint64 InSeed, uint32 Interval) : Queue(Players, Delay), Detector(Players, Interval), Recorder(FToySim::Version, InSeed, Interval), NextIssue(Delay)
			{
				Sim.Init(InSeed);
			}

			FLockstepQueue Queue;
			FDesyncDetector Detector;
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
		FStateHasher WireHasher;

		auto Deliver = [&](uint64 Step) {
			TArray<FPacket>& Arriving = Mailboxes[Step % (MaxLatency + 1)];
			for (int32 Index = 0; Index < Arriving.Num(); ++Index)
			{
				const FPacket& Packet = Arriving[Index];
				FClient& Receiver = Clients[Packet.To];

				FByteReader Reader(Packet.Bytes);
				EMessageType Type = EMessageType::Input;
				if (!FMessageHeader::Read(Reader, Type))
				{
					bPacketsOk = false;
					continue;
				}
				// The body is everything after the header
				FByteReader Body(Packet.Bytes.GetData() + FMessageHeader::SerializedSize, Packet.Bytes.Num() - FMessageHeader::SerializedSize);
				if (Type == EMessageType::Checksum)
				{
					FChecksumMessage Message;
					if (!FChecksumMessage::Read(Body, Message))
					{
						bPacketsOk = false;
						continue;
					}
					// Once a desync is found the detector judges nothing more, and may refuse what comes after
					bPacketsOk &= Receiver.Detector.Submit(Message.Player, Message.TickCount, Message.Hash) == EChecksumResult::Accepted || Receiver.Detector.HasDesync();
				}
				else
				{
					FInputMessage Message;
					if (!FInputMessage::Read(Body, Message))
					{
						bPacketsOk = false;
						continue;
					}
					bPacketsOk &= Receiver.Queue.Submit(Message.Player, Message.Tick, Message.Commands.GetData(), Message.Commands.Num()) == ESubmitResult::Accepted;
				}
			}
			Arriving.Reset();
		};

		auto Send = [&](uint64 Step, const FByteWriter& Message) {
			Result.WireBytes += static_cast<uint64>(Message.Bytes.Num());
			for (int32 Index = 0; Index < Message.Bytes.Num(); ++Index)
			{
				WireHasher.AddU8(Message.Bytes[Index]);
			}
			for (uint16 To = 0; To < PlayerCount; ++To)
			{
				FPacket Packet;
				Packet.To = To;
				Packet.Bytes = Message.Bytes;
				Mailboxes[(Step + 1 + Network.NextBounded(MaxLatency)) % (MaxLatency + 1)].Add(Packet);
			}
		};

		// Generous: a client advances at least one tick every InputDelay + MaxLatency steps or the session has stalled
		const uint64 MaxSteps = static_cast<uint64>(TickCount + 1) * (InputDelay + MaxLatency + 2);
		int32 Finished = 0;
		uint64 Step = 0;
		for (; Finished < Clients.Num() && Step < MaxSteps; ++Step)
		{
			Deliver(Step);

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
						FInputMessage Message;
						Message.Player = static_cast<uint16>(ClientIndex);
						Message.Tick = Client.NextIssue;
						const uint32 Count = Input.NextBounded(MaxCommandsPerTick + 1);
						for (uint32 Index = 0; Index < Count; ++Index)
						{
							FCommand Command;
							Command.Type = static_cast<uint16>(Input.NextBounded(3));
							for (int32 Arg = 0; Arg < 4; ++Arg)
							{
								Command.Args[Arg] = static_cast<int32>(Input.Next());
							}
							Message.Commands.Add(Command);
						}
						FByteWriter Wire;
						FMessageHeader::Write(Wire, EMessageType::Input);
						bPacketsOk &= Message.Write(Wire);
						Send(Step, Wire);
						++Client.NextIssue;
					}

					if (!Client.Queue.PopTick(TickCommands))
					{
						break;
					}

					// What the recorder keeps is what the clients agreed on; the fault only affects this client's simulation
					TArray<FCommand> Simulated = TickCommands;
					if (ClientIndex == Fault.Client && Client.Sim.Tick == Fault.Tick)
					{
						FCommand Extra;
						Extra.Tick = Fault.Tick;
						Extra.Type = 0;
						Extra.Args[1] = 1;
						Simulated.Add(Extra);
					}
					Client.Sim.Step(Simulated.GetData(), Simulated.Num());
					Client.Recorder.RecordTick(TickCommands.GetData(), TickCommands.Num());
					if (Client.Recorder.ChecksumDue())
					{
						const uint64 Hash = Client.Sim.Hash();
						Client.Recorder.RecordChecksum(Hash);

						FChecksumMessage Message;
						Message.Player = static_cast<uint16>(ClientIndex);
						Message.TickCount = Client.Recorder.GetReplay().TickCount;
						Message.Hash = Hash;
						FByteWriter Wire;
						FMessageHeader::Write(Wire, EMessageType::Checksum);
						Message.Write(Wire);
						Send(Step, Wire);
					}
				}
				Finished += Client.Queue.NextTick() >= TickCount ? 1 : 0;
			}
		}

		// The checksums of the last ticks are still on their way
		for (uint32 Drain = 0; Drain <= MaxLatency; ++Drain, ++Step)
		{
			Deliver(Step);
		}

		Result.WireHash = WireHasher.Finish();
		const FReplay& First = Clients[0].Recorder.GetReplay();
		Result.Replay = First;
		Result.Desync = Clients[0].Detector.GetReport();
		Result.bReportsMatch = true;
		for (int32 ClientIndex = 0; ClientIndex < Clients.Num(); ++ClientIndex)
		{
			const FDesyncDetector& Detector = Clients[ClientIndex].Detector;
			Result.ClientsDetecting += Detector.HasDesync() ? 1 : 0;
			if (Detector.HasDesync() != Clients[0].Detector.HasDesync()
				|| (Detector.HasDesync() && (Detector.GetReport().TickCount != Result.Desync.TickCount || Detector.GetReport().Suspects.Num() != Result.Desync.Suspects.Num())))
			{
				Result.bReportsMatch = false;
			}
		}

		// Without a desync, every checkpoint of the game must have been verified by every client
		const uint32 Interval = ChecksumInterval > 0 ? ChecksumInterval : 1;
		const uint32 LastCheckpoint = TickCount / Interval * Interval;
		bool bVerified = true;
		for (int32 ClientIndex = 0; ClientIndex < Clients.Num(); ++ClientIndex)
		{
			bVerified &= Clients[ClientIndex].Detector.VerifiedTick() == LastCheckpoint;
		}

		Result.bAgreed = bPacketsOk && Finished == Clients.Num() && Result.ClientsDetecting == 0 && bVerified;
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
