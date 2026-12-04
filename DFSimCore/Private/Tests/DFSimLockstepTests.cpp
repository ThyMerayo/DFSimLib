// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Lockstep/LockstepQueue.h"
#include "Replay/ByteStream.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"
#include "Testing/LockstepSession.h"
#include "Testing/ToySim.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_LOCKSTEP_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	// A command with a recognizable Type; the tick and player are left wrong on purpose, the queue stamps them
	FCommand MakeCommand(uint16 Type)
	{
		FCommand Command;
		Command.Tick = 9999;
		Command.Player = 9999;
		Command.Type = Type;
		return Command;
	}

	ESubmitResult SubmitOne(FLockstepQueue& Queue, uint16 Player, uint32 Tick, uint16 Type)
	{
		const FCommand Command = MakeCommand(Type);
		return Queue.Submit(Player, Tick, &Command, 1);
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepBarrierTest, "DFSim.Core.Lockstep.Barrier", DFSIM_LOCKSTEP_TEST_FLAGS)

bool FDFSimLockstepBarrierTest::RunTest(const FString& Parameters)
{
	DFSim::FLockstepQueue Queue(3, 2);
	TestEqual(TEXT("A command issued at tick 5 runs at tick 7"), Queue.ScheduledTick(5), 7u);

	// The input delay leaves the first ticks empty, and they are ready without anyone sending anything
	TArray<DFSim::FCommand> Commands;
	for (uint32 Tick = 0; Tick < 2; ++Tick)
	{
		TestTrue(*FString::Printf(TEXT("Tick %u is ready"), Tick), Queue.IsReady());
		TestTrue(*FString::Printf(TEXT("Tick %u pops"), Tick), Queue.PopTick(Commands));
		TestEqual(*FString::Printf(TEXT("Tick %u is empty"), Tick), Commands.Num(), 0);
	}
	TestEqual(TEXT("Next tick"), Queue.NextTick(), 2u);

	// Tick 2 waits for all three players, whatever the order they arrive in
	TestFalse(TEXT("Nothing received yet"), Queue.IsReady());
	TestFalse(TEXT("Player 2 is missing"), Queue.HasInput(2, 2));
	TestTrue(TEXT("Player 2 accepted"), DFSim::Tests::SubmitOne(Queue, 2, 2, 20) == DFSim::ESubmitResult::Accepted);
	TestTrue(TEXT("Player 0 accepted"), DFSim::Tests::SubmitOne(Queue, 0, 2, 0) == DFSim::ESubmitResult::Accepted);
	TestTrue(TEXT("Player 2 is present"), Queue.HasInput(2, 2));
	TestFalse(TEXT("Player 1 is still missing"), Queue.IsReady());
	TestFalse(TEXT("A tick that is not ready does not pop"), Queue.PopTick(Commands));
	TestEqual(TEXT("A failed pop leaves the tick alone"), Queue.NextTick(), 2u);

	// An empty packet counts: it says the player did nothing
	TestTrue(TEXT("Player 1 accepted"), Queue.Submit(1, 2, nullptr, 0) == DFSim::ESubmitResult::Accepted);
	TestTrue(TEXT("Ready once all players sent"), Queue.IsReady());
	TestTrue(TEXT("Pops"), Queue.PopTick(Commands));
	TestEqual(TEXT("Next tick moved on"), Queue.NextTick(), 3u);
	TestFalse(TEXT("Tick 3 has no input yet"), Queue.IsReady());
	TestTrue(TEXT("A ran tick counts as present"), Queue.HasInput(1, 2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepOrderTest, "DFSim.Core.Lockstep.Order", DFSIM_LOCKSTEP_TEST_FLAGS)

bool FDFSimLockstepOrderTest::RunTest(const FString& Parameters)
{
	// The same packets in two different arrival orders must give the same commands in the same order
	DFSim::FLockstepQueue Forward(3, 0);
	DFSim::FLockstepQueue Reverse(3, 0);

	const DFSim::FCommand Packets[3][2] = {
		{ DFSim::Tests::MakeCommand(1), DFSim::Tests::MakeCommand(2) },
		{ DFSim::Tests::MakeCommand(11), DFSim::Tests::MakeCommand(12) },
		{ DFSim::Tests::MakeCommand(21), DFSim::Tests::MakeCommand(22) },
	};
	for (uint16 Player = 0; Player < 3; ++Player)
	{
		TestTrue(TEXT("Forward accepted"), Forward.Submit(Player, 0, Packets[Player], 2) == DFSim::ESubmitResult::Accepted);
	}
	for (int32 Player = 2; Player >= 0; --Player)
	{
		TestTrue(TEXT("Reverse accepted"), Reverse.Submit(static_cast<uint16>(Player), 0, Packets[Player], 2) == DFSim::ESubmitResult::Accepted);
	}

	TArray<DFSim::FCommand> A;
	TArray<DFSim::FCommand> B;
	TestTrue(TEXT("Forward pops"), Forward.PopTick(A));
	TestTrue(TEXT("Reverse pops"), Reverse.PopTick(B));
	TestEqual(TEXT("Command count"), A.Num(), 6);
	TestEqual(TEXT("Both have the same count"), B.Num(), A.Num());

	// Player by player, and in the order each player submitted its commands
	const uint16 ExpectedTypes[] = { 1, 2, 11, 12, 21, 22 };
	for (int32 Index = 0; Index < A.Num() && Index < 6 && Index < B.Num(); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Type %d"), Index), int32(A[Index].Type), int32(ExpectedTypes[Index]));
		TestEqual(*FString::Printf(TEXT("Player is stamped %d"), Index), int32(A[Index].Player), Index / 2);
		TestEqual(*FString::Printf(TEXT("Tick is stamped %d"), Index), A[Index].Tick, 0u);
		TestTrue(*FString::Printf(TEXT("Same command %d"), Index), A[Index] == B[Index]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepRejectsTest, "DFSim.Core.Lockstep.Rejects", DFSIM_LOCKSTEP_TEST_FLAGS)

bool FDFSimLockstepRejectsTest::RunTest(const FString& Parameters)
{
	using DFSim::ESubmitResult;
	DFSim::FLockstepQueue Queue(2, 0, 8);
	TArray<DFSim::FCommand> Commands;

	TestTrue(TEXT("Unknown player"), DFSim::Tests::SubmitOne(Queue, 2, 0, 1) == ESubmitResult::UnknownPlayer);
	TestTrue(TEXT("Window edge is too far"), DFSim::Tests::SubmitOne(Queue, 0, 8, 1) == ESubmitResult::TooFar);
	TestTrue(TEXT("Last tick of the window"), DFSim::Tests::SubmitOne(Queue, 0, 7, 1) == ESubmitResult::Accepted);

	TestTrue(TEXT("First packet"), DFSim::Tests::SubmitOne(Queue, 0, 0, 5) == ESubmitResult::Accepted);
	TestTrue(TEXT("A resend is a duplicate"), DFSim::Tests::SubmitOne(Queue, 0, 0, 5) == ESubmitResult::Duplicate);
	TestTrue(TEXT("Different input for the same slot is a conflict"), DFSim::Tests::SubmitOne(Queue, 0, 0, 6) == ESubmitResult::Conflict);
	TestTrue(TEXT("An empty packet over a full one is a conflict"), Queue.Submit(0, 0, nullptr, 0) == ESubmitResult::Conflict);
	TestTrue(TEXT("Second player"), Queue.Submit(1, 0, nullptr, 0) == ESubmitResult::Accepted);

	TestTrue(TEXT("Pops"), Queue.PopTick(Commands));
	TestEqual(TEXT("The first packet was kept"), Commands.Num(), 1);
	if (Commands.Num() == 1)
	{
		TestEqual(TEXT("The first packet's command was kept"), int32(Commands[0].Type), 5);
	}

	TestTrue(TEXT("A tick that already ran is late"), DFSim::Tests::SubmitOne(Queue, 1, 0, 1) == ESubmitResult::Late);
	TestTrue(TEXT("The window moved with the next tick"), DFSim::Tests::SubmitOne(Queue, 1, 8, 1) == ESubmitResult::Accepted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepSessionTest, "DFSim.Core.Lockstep.Session", DFSIM_LOCKSTEP_TEST_FLAGS)

bool FDFSimLockstepSessionTest::RunTest(const FString& Parameters)
{
	// Four clients, three ticks of input delay, packets overtaking each other. The expected values come from
	// Tools/ReplayTool (`ReplayTool lockstep 3 2000 500 4 3`), which every compiler must reproduce.
	const DFSim::FLockstepSessionResult Session = DFSim::RunLockstepSession(3, 2000, 500, 4, 3);
	TestTrue(TEXT("All clients agree"), Session.bAgreed);

	const uint64 ExpectedChecksums[] = { 0x4eb02129aa327d01ULL, 0x1c5561d74a43aec7ULL, 0xbdbf7725aa1a7448ULL, 0x0a8095f5ba6794f3ULL };
	TestEqual(TEXT("Checksum count"), Session.Replay.Checksums.Num(), int32(UE_ARRAY_COUNT(ExpectedChecksums)));
	for (int32 Index = 0; Index < Session.Replay.Checksums.Num() && Index < int32(UE_ARRAY_COUNT(ExpectedChecksums)); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("Checksum %d"), Index), Session.Replay.Checksums[Index] == ExpectedChecksums[Index]);
	}
	TestEqual(TEXT("Command count"), Session.Replay.Commands.Num(), 11947);

	// Everything the clients sent travelled as bytes, in the formats of InputMessage.h and DesyncDetector.h
	TestTrue(TEXT("Bytes on the wire"), Session.WireBytes == 295182ULL);
	TestTrue(TEXT("Hash of the bytes on the wire"), Session.WireHash == 0x5b2e626f802dac46ULL);

	// What the recorder wrote is a valid replay: it survives the byte format and plays back to the same checksums
	DFSim::FByteWriter Writer;
	Session.Replay.Write(Writer);
	DFSim::FByteReader Reader(Writer.Bytes);
	DFSim::FReplay Loaded;
	TestTrue(TEXT("The recorded replay reads back"), DFSim::FReplay::Read(Reader, Loaded));

	DFSim::FToySim Sim;
	Sim.Init(Loaded.Seed);
	TArray<uint64> Replayed;
	TestTrue(TEXT("Replay consumed every command"), DFSim::RunReplay(Loaded, Sim, Replayed));
	TestEqual(TEXT("Replaying the recording reproduces its checksums"), DFSim::FindFirstMismatch(Session.Replay.Checksums, Replayed), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepSessionShapesTest, "DFSim.Core.Lockstep.SessionShapes", DFSIM_LOCKSTEP_TEST_FLAGS)

bool FDFSimLockstepSessionShapesTest::RunTest(const FString& Parameters)
{
	// Other player counts and delays, down to a single client with no delay at all
	const struct
	{
		uint16 Players;
		uint32 Delay;
	} Shapes[] = { { 1, 0 }, { 2, 0 }, { 2, 1 }, { 5, 4 }, { 8, 12 } };
	for (const auto& Shape : Shapes)
	{
		const DFSim::FLockstepSessionResult Session = DFSim::RunLockstepSession(11, 400, 50, Shape.Players, Shape.Delay);
		TestTrue(*FString::Printf(TEXT("%d players, delay %u agree"), Shape.Players, Shape.Delay), Session.bAgreed);
		TestEqual(*FString::Printf(TEXT("%d players, delay %u ran every tick"), Shape.Players, Shape.Delay), Session.Replay.TickCount, 400u);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
