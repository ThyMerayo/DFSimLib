// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Lockstep/DesyncDetector.h"
#include "Replay/ByteStream.h"
#include "Testing/LockstepSession.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_DESYNC_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	constexpr uint64 HashA = 0x1111111111111111ULL;
	constexpr uint64 HashB = 0x2222222222222222ULL;

	// Submits the same hash for every listed player
	void SubmitAll(FDesyncDetector& Detector, uint32 TickCount, uint64 Hash, std::initializer_list<uint16> Players)
	{
		for (const uint16 Player : Players)
		{
			(void)Detector.Submit(Player, TickCount, Hash);
		}
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimChecksumMessageTest, "DFSim.Core.Desync.Message", DFSIM_DESYNC_TEST_FLAGS)

bool FDFSimChecksumMessageTest::RunTest(const FString& Parameters)
{
	DFSim::FChecksumMessage Message;
	Message.Player = 3;
	Message.TickCount = 4200;
	Message.Hash = 0x0123456789abcdefULL;

	DFSim::FByteWriter Writer;
	Message.Write(Writer);
	TestEqual(TEXT("Serialized size"), Writer.Bytes.Num(), DFSim::FChecksumMessage::SerializedSize);

	// Little endian, field by field
	const uint8 Expected[] = { 3, 0, 0x68, 0x10, 0, 0, 0xef, 0xcd, 0xab, 0x89, 0x67, 0x45, 0x23, 0x01 };
	TestEqual(TEXT("Byte count"), Writer.Bytes.Num(), int32(UE_ARRAY_COUNT(Expected)));
	for (int32 Index = 0; Index < Writer.Bytes.Num() && Index < int32(UE_ARRAY_COUNT(Expected)); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Byte %d"), Index), int32(Writer.Bytes[Index]), int32(Expected[Index]));
	}

	DFSim::FByteReader Reader(Writer.Bytes);
	DFSim::FChecksumMessage Loaded;
	TestTrue(TEXT("Reads back"), DFSim::FChecksumMessage::Read(Reader, Loaded));
	TestTrue(TEXT("Same message"), Loaded == Message);

	// Truncated and padded messages are rejected, and leave the output alone
	DFSim::FChecksumMessage Untouched;
	for (int32 Length = 0; Length < Writer.Bytes.Num(); ++Length)
	{
		DFSim::FByteReader Short(Writer.Bytes.GetData(), Length);
		TestFalse(*FString::Printf(TEXT("Truncated to %d bytes"), Length), DFSim::FChecksumMessage::Read(Short, Untouched));
	}
	TArray<uint8> Padded = Writer.Bytes;
	Padded.Add(0);
	DFSim::FByteReader Long(Padded);
	TestFalse(TEXT("Trailing byte"), DFSim::FChecksumMessage::Read(Long, Untouched));
	TestTrue(TEXT("Output untouched by rejected messages"), Untouched == DFSim::FChecksumMessage());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimDetectorAgreementTest, "DFSim.Core.Desync.Agreement", DFSIM_DESYNC_TEST_FLAGS)

bool FDFSimDetectorAgreementTest::RunTest(const FString& Parameters)
{
	using DFSim::EChecksumResult;
	DFSim::FDesyncDetector Detector(3, 10, 4);
	TestEqual(TEXT("Nothing verified yet"), Detector.VerifiedTick(), 0u);

	// Checkpoint 20 arrives first, then 10; nothing is verified until the earlier one is
	TestTrue(TEXT("Player 1 at 20"), Detector.Submit(1, 20, DFSim::Tests::HashB) == EChecksumResult::Accepted);
	DFSim::Tests::SubmitAll(Detector, 20, DFSim::Tests::HashB, { 0, 2 });
	TestEqual(TEXT("A later checkpoint does not verify the earlier"), Detector.VerifiedTick(), 0u);
	DFSim::Tests::SubmitAll(Detector, 10, DFSim::Tests::HashA, { 2, 0 });
	TestEqual(TEXT("Waiting for player 1 at 10"), Detector.VerifiedTick(), 0u);
	TestTrue(TEXT("Player 1 at 10"), Detector.Submit(1, 10, DFSim::Tests::HashA) == EChecksumResult::Accepted);
	TestEqual(TEXT("Both checkpoints verified"), Detector.VerifiedTick(), 20u);
	TestFalse(TEXT("No desync"), Detector.HasDesync());

	// Messages that cannot be used
	TestTrue(TEXT("Unknown player"), Detector.Submit(3, 30, DFSim::Tests::HashA) == EChecksumResult::UnknownPlayer);
	TestTrue(TEXT("Not a multiple of the interval"), Detector.Submit(0, 25, DFSim::Tests::HashA) == EChecksumResult::NotACheckpoint);
	TestTrue(TEXT("Tick zero"), Detector.Submit(0, 0, DFSim::Tests::HashA) == EChecksumResult::NotACheckpoint);
	TestTrue(TEXT("Verified checkpoint is late"), Detector.Submit(0, 20, DFSim::Tests::HashA) == EChecksumResult::Late);
	TestTrue(TEXT("Too far ahead"), Detector.Submit(0, 70, DFSim::Tests::HashA) == EChecksumResult::TooFar);
	TestTrue(TEXT("Last checkpoint of the window"), Detector.Submit(0, 60, DFSim::Tests::HashA) == EChecksumResult::Accepted);
	TestTrue(TEXT("A resend is a duplicate"), Detector.Submit(0, 60, DFSim::Tests::HashA) == EChecksumResult::Duplicate);
	TestTrue(TEXT("Another hash from the same player is a conflict"), Detector.Submit(0, 60, DFSim::Tests::HashB) == EChecksumResult::Conflict);
	TestFalse(TEXT("A conflict is not a desync by itself"), Detector.HasDesync());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimDetectorFirstDivergenceTest, "DFSim.Core.Desync.FirstDivergence", DFSIM_DESYNC_TEST_FLAGS)

bool FDFSimDetectorFirstDivergenceTest::RunTest(const FString& Parameters)
{
	DFSim::FDesyncDetector Detector(4, 10);
	DFSim::Tests::SubmitAll(Detector, 10, DFSim::Tests::HashA, { 0, 1, 2, 3 });
	TestEqual(TEXT("Checkpoint 10 verified"), Detector.VerifiedTick(), 10u);

	// Checkpoint 30 disagrees and its messages arrive before checkpoint 20 is complete
	(void)Detector.Submit(0, 30, DFSim::Tests::HashA);
	(void)Detector.Submit(2, 30, DFSim::Tests::HashB);
	TestFalse(TEXT("An earlier checkpoint is still undecided"), Detector.HasDesync());
	DFSim::Tests::SubmitAll(Detector, 20, DFSim::Tests::HashA, { 0, 1 });
	TestFalse(TEXT("Checkpoint 20 agrees so far"), Detector.HasDesync());

	// Checkpoint 20 disagrees: the report names it, not 30
	(void)Detector.Submit(2, 20, DFSim::Tests::HashB);
	TestTrue(TEXT("Desync found as soon as the hashes differ, without waiting for player 3"), Detector.HasDesync());
	const DFSim::FDesyncReport& Report = Detector.GetReport();
	TestEqual(TEXT("The first disagreement"), Report.TickCount, 20u);
	TestEqual(TEXT("The last agreement"), Report.LastVerifiedTick, 10u);
	TestEqual(TEXT("Player 2 is the odd one out"), Report.Suspects.Num(), 1);
	if (Report.Suspects.Num() == 1)
	{
		TestEqual(TEXT("Suspect"), int32(Report.Suspects[0]), 2);
	}
	TestEqual(TEXT("Player 3 had not reported"), int32(Report.Present[3]), 0);

	// The last hash arrives afterwards and the report is refined, still about checkpoint 20
	(void)Detector.Submit(3, 20, DFSim::Tests::HashA);
	TestEqual(TEXT("Still the first disagreement"), Detector.GetReport().TickCount, 20u);
	TestEqual(TEXT("Player 3 is in the report now"), int32(Detector.GetReport().Present[3]), 1);
	TestTrue(TEXT("Player 3's hash"), Detector.GetReport().Hashes[3] == DFSim::Tests::HashA);
	TestEqual(TEXT("Still one suspect"), Detector.GetReport().Suspects.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimDetectorNoMajorityTest, "DFSim.Core.Desync.NoMajority", DFSIM_DESYNC_TEST_FLAGS)

bool FDFSimDetectorNoMajorityTest::RunTest(const FString& Parameters)
{
	// Two peers cannot tell which of them is wrong
	DFSim::FDesyncDetector Two(2, 5);
	(void)Two.Submit(0, 5, DFSim::Tests::HashA);
	(void)Two.Submit(1, 5, DFSim::Tests::HashB);
	TestTrue(TEXT("Two peers: desync"), Two.HasDesync());
	TestEqual(TEXT("Two peers: no suspect"), Two.GetReport().Suspects.Num(), 0);

	// Neither can two against two
	DFSim::FDesyncDetector Four(4, 5);
	DFSim::Tests::SubmitAll(Four, 5, DFSim::Tests::HashA, { 0, 1 });
	DFSim::Tests::SubmitAll(Four, 5, DFSim::Tests::HashB, { 2, 3 });
	TestTrue(TEXT("Four peers split in half: desync"), Four.HasDesync());
	TestEqual(TEXT("Four peers split in half: no suspect"), Four.GetReport().Suspects.Num(), 0);

	// Three against one can
	DFSim::FDesyncDetector Odd(4, 5);
	DFSim::Tests::SubmitAll(Odd, 5, DFSim::Tests::HashB, { 0, 1, 3 });
	(void)Odd.Submit(2, 5, DFSim::Tests::HashA);
	TestEqual(TEXT("Three against one: one suspect"), Odd.GetReport().Suspects.Num(), 1);
	if (Odd.GetReport().Suspects.Num() == 1)
	{
		TestEqual(TEXT("Three against one: the odd one"), int32(Odd.GetReport().Suspects[0]), 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimLockstepDesyncTest, "DFSim.Core.Desync.Session", DFSIM_DESYNC_TEST_FLAGS)

bool FDFSimLockstepDesyncTest::RunTest(const FString& Parameters)
{
	// The healthy game: every checkpoint verified by every client
	const DFSim::FLockstepSessionResult Healthy = DFSim::RunLockstepSession(3, 2000, 50, 4, 3);
	TestTrue(TEXT("Healthy game agrees"), Healthy.bAgreed);
	TestEqual(TEXT("Healthy game: nobody reports a desync"), Healthy.ClientsDetecting, 0);

	// Client 2 simulates one extra command at tick 333, the way a nondeterminism bug would. Its state first differs
	// in the checkpoint after 350 ticks, and every client must say so, naming client 2.
	const DFSim::FLockstepSessionResult Broken = DFSim::RunLockstepSession(3, 2000, 50, 4, 3, { 2, 333 });
	TestFalse(TEXT("A broken game does not agree"), Broken.bAgreed);
	TestEqual(TEXT("Every client found the desync"), Broken.ClientsDetecting, 4);
	TestTrue(TEXT("They all found the same one"), Broken.bReportsMatch);
	TestEqual(TEXT("The first checkpoint that differs"), Broken.Desync.TickCount, 350u);
	TestEqual(TEXT("The last checkpoint that agreed"), Broken.Desync.LastVerifiedTick, 300u);
	TestEqual(TEXT("One suspect"), Broken.Desync.Suspects.Num(), 1);
	if (Broken.Desync.Suspects.Num() == 1)
	{
		TestEqual(TEXT("The suspect is the broken client"), int32(Broken.Desync.Suspects[0]), 2);
	}

	// A fault on the last tick is found at the final checkpoint
	const DFSim::FLockstepSessionResult Late = DFSim::RunLockstepSession(3, 2000, 50, 4, 3, { 0, 1999 });
	TestEqual(TEXT("A fault on the last tick is found"), Late.ClientsDetecting, 4);
	TestEqual(TEXT("At the last checkpoint"), Late.Desync.TickCount, 2000u);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
