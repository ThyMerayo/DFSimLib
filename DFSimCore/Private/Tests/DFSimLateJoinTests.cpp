// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Lockstep/DesyncDetector.h"
#include "Lockstep/LockstepQueue.h"
#include "Snapshot/BlobTransfer.h"
#include "Snapshot/LateJoinBundle.h"
#include "Testing/ToySimulation.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_LATEJOIN_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLateStartTest, "DFSim.Core.LateJoin.Start", DFSIM_LATEJOIN_TEST_FLAGS)

bool FDFSimLateStartTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	// A queue that starts at a later tick expects nothing before it; the ticks before the input delay are still empty
	{
		FLockstepQueue Queue(2, 3, 128, 10);
		TestEqual(TEXT("Starts at 10"), Queue.NextTick(), 10u);
		TestFalse(TEXT("Nobody's input is in"), Queue.IsReady());
		TestTrue(TEXT("Input for the tick is accepted"), Queue.Submit(0, 10, nullptr, 0) == ESubmitResult::Accepted);
		TestTrue(TEXT("Earlier ticks are late"), Queue.Submit(1, 9, nullptr, 0) == ESubmitResult::Late);
		TestTrue(TEXT("Ticks well ahead are refused"), Queue.Submit(1, 10 + 128, nullptr, 0) == ESubmitResult::TooFar);

		FLockstepQueue Early(2, 3, 128, 1);
		TArray<FCommand> Commands;
		TestTrue(TEXT("Tick 1 is before the first input: empty and ready"), Early.PopTick(Commands));
		TestTrue(TEXT("So is tick 2"), Early.PopTick(Commands));
		TestFalse(TEXT("Tick 3 needs input"), Early.PopTick(Commands));
		TestEqual(TEXT("Now at 3"), Early.NextTick(), 3u);
	}

	// A detector that starts at a later tick has nothing to compare before it
	{
		FDesyncDetector Detector(3, 10, 64, 25);
		TestEqual(TEXT("Verified up to the checkpoint before"), Detector.VerifiedTick(), 20u);
		TestTrue(TEXT("That checkpoint is over"), Detector.Submit(0, 20, 1) == EChecksumResult::Late);
		for (uint16 Player = 0; Player < 3; ++Player)
		{
			TestTrue(TEXT("The next is judged"), Detector.Submit(Player, 30, 7) == EChecksumResult::Accepted);
		}
		TestEqual(TEXT("Verified at 30"), Detector.VerifiedTick(), 30u);
	}

	// Seats nobody plays are not waited for
	{
		FDesyncDetector Detector(3, 10);
		Detector.SetActive(2, false);
		(void)Detector.Submit(0, 10, 5);
		TestEqual(TEXT("One of two is not enough"), Detector.VerifiedTick(), 0u);
		(void)Detector.Submit(1, 10, 5);
		TestEqual(TEXT("The two who play decide it"), Detector.VerifiedTick(), 10u);
		TestTrue(TEXT("The empty seat's late hash is too late"), Detector.Submit(2, 10, 5) == EChecksumResult::Late);
		TestFalse(TEXT("No desync"), Detector.HasDesync());

		// Somebody takes the seat: their hash is waited for again
		(void)Detector.Submit(0, 20, 6);
		Detector.SetActive(2, true);
		(void)Detector.Submit(1, 20, 6);
		TestEqual(TEXT("The checkpoint now waits for them"), Detector.VerifiedTick(), 10u);
		(void)Detector.Submit(2, 20, 6);
		TestEqual(TEXT("Decided"), Detector.VerifiedTick(), 20u);

		// Letting the seat go empty decides what only it was holding up
		(void)Detector.Submit(0, 30, 8);
		(void)Detector.Submit(1, 30, 8);
		TestEqual(TEXT("Waiting for the seat"), Detector.VerifiedTick(), 20u);
		Detector.SetActive(2, false);
		TestEqual(TEXT("Decided when it left"), Detector.VerifiedTick(), 30u);
	}

	// A seat taken from a later tick is not waited for before it: a checkpoint still in flight when the player joins never gets their hash
	{
		FDesyncDetector Detector(3, 10);
		Detector.SetActive(2, false);
		(void)Detector.Submit(0, 10, 5);
		Detector.SetActive(2, true, 25);
		TestEqual(TEXT("Still waiting for the other player"), Detector.VerifiedTick(), 0u);
		(void)Detector.Submit(1, 10, 5);
		TestEqual(TEXT("The checkpoint from before they joined does not wait for them"), Detector.VerifiedTick(), 10u);
		(void)Detector.Submit(0, 20, 6);
		(void)Detector.Submit(1, 20, 6);
		TestEqual(TEXT("Nor does the one after it"), Detector.VerifiedTick(), 20u);
		(void)Detector.Submit(0, 30, 7);
		(void)Detector.Submit(1, 30, 7);
		TestEqual(TEXT("The first they play from waits for them"), Detector.VerifiedTick(), 20u);
		(void)Detector.Submit(2, 30, 7);
		TestEqual(TEXT("And is decided with their hash"), Detector.VerifiedTick(), 30u);
		TestFalse(TEXT("No desync"), Detector.HasDesync());
	}

	// A hash from an empty seat that arrives is still compared
	{
		FDesyncDetector Detector(3, 10);
		Detector.SetActive(2, false);
		(void)Detector.Submit(0, 10, 1);
		(void)Detector.Submit(2, 10, 2);
		TestTrue(TEXT("It disagrees with the one who plays"), Detector.HasDesync());
	}

	// Nobody active: nothing is decided, and nothing loops
	{
		FDesyncDetector Detector(2, 10);
		Detector.SetActive(0, false);
		Detector.SetActive(1, false);
		(void)Detector.Submit(0, 10, 1);
		TestEqual(TEXT("Nothing judged"), Detector.VerifiedTick(), 0u);
		Detector.SetActive(1, true);
		TestEqual(TEXT("Waiting for the one who plays"), Detector.VerifiedTick(), 0u);
		(void)Detector.Submit(1, 10, 1);
		TestEqual(TEXT("Decided"), Detector.VerifiedTick(), 10u);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBlobTest, "DFSim.Core.LateJoin.Blob", DFSIM_LATEJOIN_TEST_FLAGS)

bool FDFSimBlobTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	TArray<uint8> Bytes;
	for (int32 Index = 0; Index < 1000; ++Index)
	{
		Bytes.Add(static_cast<uint8>(Index * 7));
	}

	for (const int32 ChunkSize : { 1, 7, 100, 999, 1000, 5000 })
	{
		TArray<TArray<uint8>> Chunks;
		SplitBlob(Bytes, ChunkSize, Chunks);
		TestEqual(*FString::Printf(TEXT("Chunks of %d"), ChunkSize), Chunks.Num(), (1000 + ChunkSize - 1) / ChunkSize);

		FBlobAssembler Assembler(1000, 2000);
		TestTrue(TEXT("Valid"), Assembler.IsValid());
		uint32 Offset = 0;
		for (const TArray<uint8>& Chunk : Chunks)
		{
			TestFalse(TEXT("Not complete yet"), Assembler.IsComplete());
			TestTrue(TEXT("Chunk accepted"), Assembler.Add(Offset, Chunk.GetData(), Chunk.Num()));
			Offset += Chunk.Num();
		}
		TestTrue(TEXT("Complete"), Assembler.IsComplete());
		TestTrue(TEXT("Same bytes"), Assembler.GetBytes() == Bytes);
		TestFalse(TEXT("Nothing more is taken"), Assembler.Add(1000, Bytes.GetData(), 1));
	}

	TArray<TArray<uint8>> NoChunks;
	TArray<uint8> Empty;
	SplitBlob(Empty, 10, NoChunks);
	TestEqual(TEXT("Nothing to split"), NoChunks.Num(), 0);

	// What a reliable ordered transport never does is refused
	FBlobAssembler Assembler(100, 1000);
	TestFalse(TEXT("Not at the start"), Assembler.Add(10, Bytes.GetData(), 10));
	TestFalse(TEXT("Empty chunk"), Assembler.Add(0, Bytes.GetData(), 0));
	TestFalse(TEXT("Negative size"), Assembler.Add(0, Bytes.GetData(), -1));
	TestFalse(TEXT("Past the announced size"), Assembler.Add(0, Bytes.GetData(), 101));
	TestTrue(TEXT("The first chunk"), Assembler.Add(0, Bytes.GetData(), 40));
	TestFalse(TEXT("The same again"), Assembler.Add(0, Bytes.GetData(), 40));
	TestFalse(TEXT("A gap"), Assembler.Add(50, Bytes.GetData(), 10));
	TestFalse(TEXT("Overflowing"), Assembler.Add(40, Bytes.GetData(), 61));
	TestEqual(TEXT("Nothing of that was kept"), Assembler.GetBytes().Num(), 40);
	TestTrue(TEXT("The rest"), Assembler.Add(40, Bytes.GetData(), 60));
	TestTrue(TEXT("Complete"), Assembler.IsComplete());

	// An announced size beyond the limit, or none, is refused before anything is allocated
	FBlobAssembler Huge(0xffffffffu, 1000);
	TestFalse(TEXT("Too big"), Huge.IsValid());
	TestFalse(TEXT("Nothing is taken"), Huge.Add(0, Bytes.GetData(), 10));
	FBlobAssembler Zero(0, 1000);
	TestFalse(TEXT("Nothing announced"), Zero.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimBundleTest, "DFSim.Core.LateJoin.Bundle", DFSIM_LATEJOIN_TEST_FLAGS)

bool FDFSimBundleTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;

	FToySimulation Sim(3);
	FCommand Command;
	Command.Type = 0;
	Command.Args[1] = 1 << 16;
	for (int32 Tick = 0; Tick < 25; ++Tick)
	{
		Sim.Step(&Command, 1);
	}

	FLateJoinBundle Bundle;
	Bundle.Player = 2;
	Bundle.NextIssue = 31;
	Bundle.Active.Add(1);
	Bundle.Active.Add(0);
	Bundle.Active.Add(1);
	Bundle.Snapshot = FSnapshot::Capture(Sim, FToySim::Version);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		FLateJoinBundle::FMessage Message;
		Message.From = static_cast<uint16>(Index);
		for (int32 Byte = 0; Byte < 5 + Index; ++Byte)
		{
			Message.Bytes.Add(static_cast<uint8>(Byte + Index));
		}
		Bundle.Messages.Add(Message);
	}

	FByteWriter Writer;
	Bundle.Write(Writer);
	FByteReader Reader(Writer.Bytes);
	FLateJoinBundle Loaded;
	TestTrue(TEXT("Reads back"), FLateJoinBundle::Read(Reader, Loaded));
	TestEqual(TEXT("Player"), int32(Loaded.Player), 2);
	TestEqual(TEXT("Next issue"), Loaded.NextIssue, 31u);
	TestTrue(TEXT("Active"), Loaded.Active == Bundle.Active);
	TestEqual(TEXT("Snapshot tick"), Loaded.Snapshot.Tick, 25u);
	TestTrue(TEXT("Snapshot state"), Loaded.Snapshot.State == Bundle.Snapshot.State);
	TestEqual(TEXT("Messages"), Loaded.Messages.Num(), 3);
	TestTrue(TEXT("Third message"), Loaded.Messages[2].From == 2 && Loaded.Messages[2].Bytes == Bundle.Messages[2].Bytes);

	// The magic reads "DFLJ"
	TestTrue(TEXT("Magic"), Writer.Bytes[0] == 'D' && Writer.Bytes[1] == 'F' && Writer.Bytes[2] == 'L' && Writer.Bytes[3] == 'J');

	// Every truncation and a padded copy are rejected, and leave the output alone
	FLateJoinBundle Untouched;
	for (int32 Length = 0; Length < Writer.Bytes.Num(); ++Length)
	{
		FByteReader Short(Writer.Bytes.GetData(), Length);
		TestFalse(*FString::Printf(TEXT("Truncated to %d bytes"), Length), FLateJoinBundle::Read(Short, Untouched));
	}
	TArray<uint8> Padded = Writer.Bytes;
	Padded.Add(0);
	FByteReader PaddedReader(Padded);
	TestFalse(TEXT("Trailing byte"), FLateJoinBundle::Read(PaddedReader, Untouched));
	TestEqual(TEXT("Untouched"), Untouched.Snapshot.Tick, 0u);

	auto Rejects = [&](const FLateJoinBundle& Bad) {
		FByteWriter Out;
		Bad.Write(Out);
		FByteReader BadReader(Out.Bytes);
		FLateJoinBundle Result;
		return !FLateJoinBundle::Read(BadReader, Result);
	};
	FLateJoinBundle Bad = Bundle;
	Bad.Player = 3;
	TestTrue(TEXT("A seat that does not exist"), Rejects(Bad));
	Bad = Bundle;
	Bad.Active[1] = 2;
	TestTrue(TEXT("A flag that is neither"), Rejects(Bad));
	Bad = Bundle;
	Bad.Active.Reset();
	TestTrue(TEXT("No seats"), Rejects(Bad));
	Bad = Bundle;
	Bad.Messages[1].Bytes.SetNumZeroed(static_cast<int32>(FLateJoinBundle::MaxMessageSize) + 1);
	TestTrue(TEXT("An oversized message"), Rejects(Bad));
	Bad = Bundle;
	Bad.Snapshot.State.Reset();
	TestTrue(TEXT("A snapshot with no state still reads"), !Rejects(Bad));

	// Counts announced beyond the bytes there are are refused before allocating: patch the message count to the maximum
	TArray<uint8> Huge = Writer.Bytes;
	const int32 CountOffset = Huge.Num() - 36 - 4;
	Huge[CountOffset] = 0xff;
	Huge[CountOffset + 1] = 0xff;
	Huge[CountOffset + 2] = 0xff;
	Huge[CountOffset + 3] = 0x7f;
	FByteReader HugeReader(Huge);
	TestFalse(TEXT("A message count the bytes cannot hold"), FLateJoinBundle::Read(HugeReader, Untouched));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
