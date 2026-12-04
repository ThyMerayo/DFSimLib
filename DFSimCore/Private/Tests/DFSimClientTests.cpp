// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Lockstep/InputMessage.h"
#include "Lockstep/LockstepClient.h"
#include "Lockstep/MessageHeader.h"
#include "Lockstep/TickClock.h"
#include "Testing/ToySimulation.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_CLIENT_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	constexpr uint64 FrameMicros = 16'667;

	// Peers joined by a network that delivers every message Latency frames after it was sent, newest first
	struct FPeers
	{
		FPeers(int32 Count, uint32 InputDelay, uint32 Interval, uint32 InLatency) : Latency(InLatency)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Sims.Add(MakeUnique<FToySimulation>(7));
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				FLockstepConfig Config;
				Config.PlayerCount = static_cast<uint16>(Count);
				Config.LocalPlayer = static_cast<uint16>(Index);
				Config.InputDelay = InputDelay;
				Config.ChecksumInterval = Interval;
				Config.TickRate = 60;
				Config.MaxCatchUp = 4;
				Config.Seed = 7;
				Config.SimVersion = FToySim::Version;
				Clients.Add(MakeUnique<FLockstepClient>(Config, *Sims[Index]));
			}
		}

		struct FInFlight
		{
			uint32 DueFrame = 0;
			uint16 From = 0;
			uint16 To = 0;
			TArray<uint8> Bytes;
		};

		// Runs one frame on every peer: advance, send, then deliver what is due. Peers in Stalled do not advance.
		void Frame(const TArray<int32>& Stalled = TArray<int32>())
		{
			for (int32 Index = 0; Index < Clients.Num(); ++Index)
			{
				if (Stalled.Contains(Index))
				{
					continue;
				}
				TArray<TArray<uint8>> Out;
				Clients[Index]->Advance(FrameMicros, Out);
				for (const TArray<uint8>& Message : Out)
				{
					for (int32 To = 0; To < Clients.Num(); ++To)
					{
						if (To != Index)
						{
							FInFlight Packet;
							Packet.DueFrame = FrameNumber + Latency;
							Packet.From = static_cast<uint16>(Index);
							Packet.To = static_cast<uint16>(To);
							Packet.Bytes = Message;
							Network.Add(Packet);
						}
					}
				}
			}

			// Newest first, so messages overtake each other
			for (int32 Index = Network.Num() - 1; Index >= 0; --Index)
			{
				if (Network[Index].DueFrame <= FrameNumber)
				{
					const FInFlight& Packet = Network[Index];
					if (Clients[Packet.To]->Receive(Packet.From, Packet.Bytes.GetData(), Packet.Bytes.Num()) != EReceiveResult::Accepted)
					{
						++Refused;
					}
					Network.RemoveAt(Index);
				}
			}
			++FrameNumber;
		}

		uint32 Latency;
		uint32 FrameNumber = 0;
		int32 Refused = 0;
		TArray<TUniquePtr<FToySimulation>> Sims;
		TArray<TUniquePtr<FLockstepClient>> Clients;
		TArray<FInFlight> Network;
	};

	TArray<uint8> InputBytes(uint16 Player, uint32 Tick, const FCommand* Commands, int32 Count)
	{
		FInputMessage Message;
		Message.Player = Player;
		Message.Tick = Tick;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Message.Commands.Add(Commands[Index]);
		}
		FByteWriter Wire;
		FMessageHeader::Write(Wire, EMessageType::Input);
		(void)Message.Write(Wire);
		return Wire.Bytes;
	}

	TArray<uint8> ChecksumBytes(uint16 Player, uint32 TickCount, uint64 Hash)
	{
		FChecksumMessage Message;
		Message.Player = Player;
		Message.TickCount = TickCount;
		Message.Hash = Hash;
		FByteWriter Wire;
		FMessageHeader::Write(Wire, EMessageType::Checksum);
		Message.Write(Wire);
		return Wire.Bytes;
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimTickClockTest, "DFSim.Core.Client.TickClock", DFSIM_CLIENT_TEST_FLAGS)

bool FDFSimTickClockTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// 60 ticks a second is 60 ticks a second, however the second is cut up
	{
		FTickClock Clock(60, 1000);
		uint32 Ticks = 0;
		for (int32 Frame = 0; Frame < 1000; ++Frame)
		{
			// Uneven frames that add up to exactly one second
			Clock.Advance(Frame % 2 == 0 ? 500 : 1500);
			while (Clock.Take())
			{
				++Ticks;
			}
		}
		TestEqual(TEXT("1000 frames averaging 1 ms is one second: 60 ticks"), Ticks, 60u);
		TestEqual(TEXT("Nothing dropped"), Clock.GetDropped(), uint64(0));
	}

	// A rate that does not divide a second: 7 ticks a second is a tick every 142857.14 microseconds
	{
		FTickClock Clock(7, 1000);
		uint32 Ticks = 0;
		for (int32 Second = 0; Second < 100; ++Second)
		{
			for (int32 Slice = 0; Slice < 10; ++Slice)
			{
				Clock.Advance(100'000);
				while (Clock.Take())
				{
					++Ticks;
				}
			}
		}
		TestEqual(TEXT("100 seconds at 7 Hz: exactly 700 ticks, no drift"), Ticks, 700u);
	}

	// A hitch is caught up only as far as MaxPending, and the rest of the time is dropped
	{
		FTickClock Clock(60, 4);
		Clock.Advance(500'000);
		TestEqual(TEXT("30 ticks due, 4 kept"), Clock.GetPending(), 4u);
		TestEqual(TEXT("26 dropped"), Clock.GetDropped(), uint64(26));
		for (int32 Index = 0; Index < 4; ++Index)
		{
			TestTrue(TEXT("Take while pending"), Clock.Take());
		}
		TestFalse(TEXT("Nothing left"), Clock.Take());

		// An absurd delta counts as one second at most
		Clock.Advance(0xffffffffffffffffull);
		TestEqual(TEXT("Still capped"), Clock.GetPending(), 4u);
		TestEqual(TEXT("60 ticks of that second, 56 dropped, plus the earlier 26"), Clock.GetDropped(), uint64(26 + 56));
	}

	// Degenerate parameters are clamped, not divided by
	{
		FTickClock Clock(0, 0);
		Clock.Advance(FTickClock::MicrosPerSecond);
		TestEqual(TEXT("Rate 0 acts as 1, max pending 0 as 1"), Clock.GetPending(), 1u);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimClientIssueTest, "DFSim.Core.Client.Issue", DFSIM_CLIENT_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimClientPeersTest, "DFSim.Core.Client.Peers", DFSIM_CLIENT_TEST_FLAGS)

bool FDFSimClientIssueTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	// The input of a tick is issued just before the tick that needs it runs, so a command queued between two ticks is in the message for InputDelay ticks past the
	// next tick to run, and not a tick later (which it was when the message of each tick was issued as soon as the one before it had run)
	for (const uint32 InputDelay : { 0u, 1u, 3u })
	{
		FToySimulation Sim(7);
		FLockstepConfig Config;
		Config.InputDelay = InputDelay;
		Config.TickRate = 60;
		Config.Seed = 7;
		Config.SimVersion = FToySim::Version;
		FLockstepClient Client(Config, Sim);
		TArray<TArray<uint8>> Out;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Out.Reset();
			TestEqual(TEXT("A tick a frame"), Client.Advance(FrameMicros, Out), 1u);
		}

		// Between ticks: nothing is due, so nothing is issued, and the command waits for the next tick
		FCommand Command;
		Command.Type = 1;
		TestTrue(TEXT("A command"), Client.QueueCommand(Command));
		Out.Reset();
		TestEqual(TEXT("No tick is due in a short while"), Client.Advance(1000, Out), 0u);
		TestEqual(TEXT("And nothing is sent"), Out.Num(), 0);

		const uint32 Next = Client.GetTick();
		Out.Reset();
		TestEqual(TEXT("The next tick runs"), Client.Advance(FrameMicros, Out), 1u);
		int32 Carrying = 0;
		for (const TArray<uint8>& Wire : Out)
		{
			FByteReader Reader(Wire.GetData(), Wire.Num());
			EMessageType Type = EMessageType::Checksum;
			FInputMessage Message;
			if (FMessageHeader::Read(Reader, Type) && Type == EMessageType::Input && FInputMessage::Read(Reader, Message) && Message.Commands.Num() == 1)
			{
				++Carrying;
				TestEqual(*FString::Printf(TEXT("Delay %u: the command is for the tick InputDelay past the one that was due"), InputDelay), Message.Tick, Next + InputDelay);
			}
		}
		TestEqual(TEXT("In exactly one message"), Carrying, 1);
	}
	return true;
}

bool FDFSimClientPeersTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	constexpr uint32 InputDelay = 3;
	FPeers Peers(3, InputDelay, 10, 2);

	// Each player issues a few commands of its own at known frames
	struct FIssued
	{
		int32 Frame;
		int32 Player;
		uint32 TickAtIssue = 0;
	};
	TArray<FIssued> Issued = { { 20, 0 }, { 20, 1 }, { 21, 1 }, { 90, 2 }, { 150, 0 } };

	for (int32 Frame = 0; Frame < 400; ++Frame)
	{
		for (int32 Index = 0; Index < Issued.Num(); ++Index)
		{
			if (Issued[Index].Frame == Frame)
			{
				FCommand Command;
				Command.Type = 0;
				Command.Args[0] = Index;
				Command.Args[1] = 1 << 16;
				Issued[Index].TickAtIssue = Peers.Clients[Issued[Index].Player]->GetTick();
				TestTrue(TEXT("Command queued"), Peers.Clients[Issued[Index].Player]->QueueCommand(Command));
			}
		}
		Peers.Frame();
	}

	const FReplay& First = Peers.Clients[0]->GetReplay();
	TestTrue(TEXT("The game ran"), First.TickCount > 300);
	TestEqual(TEXT("Nobody halted or refused anything"), Peers.Refused, 0);

	for (int32 Index = 0; Index < Peers.Clients.Num(); ++Index)
	{
		TestFalse(TEXT("Not halted"), Peers.Clients[Index]->IsHalted());
		// The peers differ by how far the network has delivered, so compare what they all ran
		const FReplay& Replay = Peers.Clients[Index]->GetReplay();
		const uint32 Common = FMath::Min(First.TickCount, Replay.TickCount);
		TestTrue(TEXT("Peers run in step"), FMath::Abs(int32(First.TickCount) - int32(Replay.TickCount)) <= int32(InputDelay) + 1);
		TestTrue(TEXT("Same checksums"), Replay.Checksums.Num() >= 1);
		for (int32 Check = 0; Check < Replay.Checksums.Num() && Check < First.Checksums.Num(); ++Check)
		{
			TestEqual(TEXT("Checksum"), Replay.Checksums[Check], First.Checksums[Check]);
		}
		int32 Matched = 0;
		for (int32 CommandIndex = 0; CommandIndex < Replay.Commands.Num(); ++CommandIndex)
		{
			if (Replay.Commands[CommandIndex].Tick < Common)
			{
				TestTrue(TEXT("Same command in the same place"), CommandIndex < First.Commands.Num() && Replay.Commands[CommandIndex] == First.Commands[CommandIndex]);
				++Matched;
			}
		}
		TestTrue(TEXT("Some commands compared"), Matched > 0);
	}

	// Every issued command ran exactly once, as its player's, at least InputDelay ticks after it was issued
	for (int32 Index = 0; Index < Issued.Num(); ++Index)
	{
		int32 Found = 0;
		for (const FCommand& Command : First.Commands)
		{
			if (Command.Args[0] == Index && Command.Type == 0)
			{
				++Found;
				TestEqual(TEXT("Stamped with its player"), int32(Command.Player), Issued[Index].Player);
				TestTrue(TEXT("Not before the input delay"), Command.Tick >= Issued[Index].TickAtIssue + InputDelay);
			}
		}
		TestEqual(*FString::Printf(TEXT("Command %d ran once"), Index), Found, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimClientWaitTest, "DFSim.Core.Client.Wait", DFSIM_CLIENT_TEST_FLAGS)

bool FDFSimClientWaitTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	constexpr uint32 InputDelay = 3;
	FPeers Peers(2, InputDelay, 10, 1);

	// Peer 1 never runs: peer 0 can only do the ticks nobody has input for, then waits
	TArray<int32> Stalled = { 1 };
	for (int32 Frame = 0; Frame < 200; ++Frame)
	{
		Peers.Frame(Stalled);
	}
	TestEqual(TEXT("Peer 0 ran the empty ticks and stopped"), Peers.Clients[0]->GetTick(), InputDelay);
	TestTrue(TEXT("It is waiting for input"), Peers.Clients[0]->IsWaitingForInput());
	TestEqual(TEXT("Waiting does not pile up ticks"), Peers.Clients[0]->GetClock().GetPending(), 4u);
	TestTrue(TEXT("The excess time was dropped"), Peers.Clients[0]->GetClock().GetDropped() > 0);

	// Peer 1 wakes up and the game goes on, nothing lost
	for (int32 Frame = 0; Frame < 200; ++Frame)
	{
		Peers.Frame();
	}
	TestTrue(TEXT("Both run again"), Peers.Clients[0]->GetTick() > 100 && Peers.Clients[1]->GetTick() > 100);
	TestFalse(TEXT("No longer waiting for the other"), Peers.Clients[1]->IsHalted());
	TestFalse(TEXT("Nobody halted"), Peers.Clients[0]->IsHalted());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimClientDesyncTest, "DFSim.Core.Client.Desync", DFSIM_CLIENT_TEST_FLAGS)

bool FDFSimClientDesyncTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	FPeers Peers(3, 3, 10, 2);
	Peers.Sims[1]->FaultTick = 43;
	for (int32 Frame = 0; Frame < 400; ++Frame)
	{
		Peers.Frame();
	}

	for (int32 Index = 0; Index < Peers.Clients.Num(); ++Index)
	{
		const FLockstepClient& Client = *Peers.Clients[Index];
		TestTrue(TEXT("Every peer found the desync"), Client.IsHalted());
		TestTrue(TEXT("It stopped soon after the fault"), Client.GetTick() < 80);

		const FDesyncReport& Report = Client.GetDesyncDetector().GetReport();
		TestEqual(TEXT("At the checkpoint after the fault"), Report.TickCount, 50u);
		TestEqual(TEXT("After the last verified one"), Report.LastVerifiedTick, 40u);
		TestEqual(TEXT("One suspect"), Report.Suspects.Num(), 1);
		TestTrue(TEXT("Peer 1"), Report.Suspects.Contains(1));
	}

	// A halted client runs nothing more but keeps what it has
	const uint32 Halted = Peers.Clients[0]->GetTick();
	TArray<TArray<uint8>> Out;
	TestEqual(TEXT("No ticks after a halt"), Peers.Clients[0]->Advance(FTickClock::MicrosPerSecond, Out), 0u);
	TestEqual(TEXT("Nothing sent"), Out.Num(), 0);
	TestEqual(TEXT("Same tick"), Peers.Clients[0]->GetTick(), Halted);
	TestEqual(TEXT("The replay is kept"), Peers.Clients[0]->GetReplay().TickCount, Halted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimClientReceiveTest, "DFSim.Core.Client.Receive", DFSIM_CLIENT_TEST_FLAGS)

bool FDFSimClientReceiveTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	FToySimulation Sim(1);
	FLockstepConfig Config;
	Config.PlayerCount = 3;
	Config.LocalPlayer = 0;
	Config.InputDelay = 3;
	Config.ChecksumInterval = 10;
	FLockstepClient Client(Config, Sim);

	FCommand Command;
	Command.Type = 1;
	Command.Args[0] = 4;
	const TArray<uint8> Good = InputBytes(1, 5, &Command, 1);

	TestEqual(TEXT("A valid input"), Client.Receive(1, Good.GetData(), Good.Num()), EReceiveResult::Accepted);
	TestEqual(TEXT("The same again"), Client.Receive(1, Good.GetData(), Good.Num()), EReceiveResult::Stale);

	Command.Args[0] = 5;
	const TArray<uint8> Different = InputBytes(1, 5, &Command, 1);
	TestEqual(TEXT("Other data for the same tick"), Client.Receive(1, Different.GetData(), Different.Num()), EReceiveResult::Conflict);

	// The sender is what the connection says, not what the message says
	TestEqual(TEXT("Input claiming to be another player"), Client.Receive(2, Good.GetData(), Good.Num()), EReceiveResult::WrongSender);
	const TArray<uint8> Checksum = ChecksumBytes(1, 10, 0x1234);
	TestEqual(TEXT("Checksum claiming to be another player"), Client.Receive(2, Checksum.GetData(), Checksum.Num()), EReceiveResult::WrongSender);
	TestEqual(TEXT("A valid checksum"), Client.Receive(1, Checksum.GetData(), Checksum.Num()), EReceiveResult::Accepted);
	TestEqual(TEXT("The same checksum again"), Client.Receive(1, Checksum.GetData(), Checksum.Num()), EReceiveResult::Stale);
	const TArray<uint8> OtherChecksum = ChecksumBytes(1, 10, 0x4321);
	TestEqual(TEXT("Another hash for the same checkpoint"), Client.Receive(1, OtherChecksum.GetData(), OtherChecksum.Num()), EReceiveResult::Conflict);

	// Out of range and not allowed
	const TArray<uint8> Far = InputBytes(1, 1000000, nullptr, 0);
	TestEqual(TEXT("A tick too far ahead"), Client.Receive(1, Far.GetData(), Far.Num()), EReceiveResult::Rejected);
	const TArray<uint8> NotACheckpoint = ChecksumBytes(1, 7, 1);
	TestEqual(TEXT("A tick count that is no checkpoint"), Client.Receive(1, NotACheckpoint.GetData(), NotACheckpoint.Num()), EReceiveResult::Rejected);
	const TArray<uint8> Stranger = InputBytes(9, 5, nullptr, 0);
	TestEqual(TEXT("A player that is not in the game"), Client.Receive(9, Stranger.GetData(), Stranger.Num()), EReceiveResult::Rejected);

	// Garbage
	TestEqual(TEXT("Empty"), Client.Receive(1, nullptr, 0), EReceiveResult::Malformed);
	TArray<uint8> WrongVersion = Good;
	WrongVersion[0] = 99;
	TestEqual(TEXT("Wrong protocol version"), Client.Receive(1, WrongVersion.GetData(), WrongVersion.Num()), EReceiveResult::Malformed);
	TArray<uint8> Truncated = Good;
	Truncated.SetNum(Truncated.Num() - 1);
	TestEqual(TEXT("Truncated"), Client.Receive(1, Truncated.GetData(), Truncated.Num()), EReceiveResult::Malformed);
	TArray<uint8> Padded = Good;
	Padded.Add(0);
	TestEqual(TEXT("Trailing byte"), Client.Receive(1, Padded.GetData(), Padded.Num()), EReceiveResult::Malformed);

	// Too many local commands are refused, not queued without end
	int32 Queued = 0;
	while (Client.QueueCommand(Command) && Queued < 100000)
	{
		++Queued;
	}
	TestEqual(TEXT("The local queue is bounded"), Queued, 4096);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
