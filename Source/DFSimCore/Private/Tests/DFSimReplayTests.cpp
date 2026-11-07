// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Hash/StateHasher.h"
#include "Replay/ByteStream.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"
#include "Testing/ReplayGenerator.h"
#include "Testing/ToySim.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_REPLAY_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	TArray<uint8> Serialize(const FReplay& Replay)
	{
		FByteWriter Writer;
		Replay.Write(Writer);
		return Writer.Bytes;
	}

	bool Deserialize(const TArray<uint8>& Bytes, FReplay& OutReplay)
	{
		FByteReader Reader(Bytes);
		return FReplay::Read(Reader, OutReplay);
	}

	// Replays the commands on a fresh toy simulation and returns its checksums
	TArray<uint64> Replayed(const FReplay& Replay)
	{
		FToySim Sim;
		Sim.Init(Replay.Seed);
		TArray<uint64> Checksums;
		(void)RunReplay(Replay, Sim, Checksums);
		return Checksums;
	}

	uint64 HashBytes(const TArray<uint8>& Bytes)
	{
		FStateHasher Hasher;
		for (int32 Index = 0; Index < Bytes.Num(); ++Index)
		{
			Hasher.AddU8(Bytes[Index]);
		}
		return Hasher.Finish();
	}
} // namespace DFSim::Tests

// The expected values come from Tools/ReplayTool (python Scripts/CompareReplayChecksums.py checks them against every
// compiler). They only change when the rules of FToySim, the generator or the byte format change on purpose.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimReplayGoldenTest, "DFSim.Core.Replay.Golden", DFSIM_REPLAY_TEST_FLAGS)

bool FDFSimReplayGoldenTest::RunTest(const FString& Parameters)
{
	const DFSim::FReplay Replay = DFSim::RecordRandomReplay(1, 2000, 500, 4);

	const uint64 ExpectedChecksums[] = { 0x098898b74ebc3cb3ULL, 0x525b4deec7012f81ULL, 0x325d0474d7afd3f6ULL, 0x3ef7172b349f4befULL };
	TestEqual(TEXT("Checksum count"), Replay.Checksums.Num(), int32(UE_ARRAY_COUNT(ExpectedChecksums)));
	for (int32 Index = 0; Index < Replay.Checksums.Num() && Index < int32(UE_ARRAY_COUNT(ExpectedChecksums)); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("Checksum %d"), Index), Replay.Checksums[Index] == ExpectedChecksums[Index]);
	}

	const TArray<uint8> Bytes = DFSim::Tests::Serialize(Replay);
	TestEqual(TEXT("Command count"), Replay.Commands.Num(), 2978);
	TestEqual(TEXT("Serialized size"), Bytes.Num(), 71544);
	TestTrue(TEXT("Serialized bytes hash"), DFSim::Tests::HashBytes(Bytes) == 0xf0177667a935c73cULL);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimReplayPacksTest, "DFSim.Core.Replay.Packs", DFSIM_REPLAY_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimReplayRoundTripTest, "DFSim.Core.Replay.RoundTrip", DFSIM_REPLAY_TEST_FLAGS)

bool FDFSimReplayRoundTripTest::RunTest(const FString& Parameters)
{
	const DFSim::FReplay Original = DFSim::RecordRandomReplay(77, 1500, 100, 3);
	const TArray<uint8> Bytes = DFSim::Tests::Serialize(Original);

	DFSim::FReplay Loaded;
	if (!TestTrue(TEXT("Reads back"), DFSim::Tests::Deserialize(Bytes, Loaded)))
	{
		return false;
	}
	TestTrue(TEXT("Seed"), Loaded.Seed == Original.Seed);
	TestEqual(TEXT("Tick count"), Loaded.TickCount, Original.TickCount);
	TestEqual(TEXT("Checksum interval"), Loaded.ChecksumInterval, Original.ChecksumInterval);
	TestEqual(TEXT("Sim version"), Loaded.SimVersion, Original.SimVersion);
	TestEqual(TEXT("Command count"), Loaded.Commands.Num(), Original.Commands.Num());
	for (int32 Index = 0; Index < Loaded.Commands.Num() && Index < Original.Commands.Num(); ++Index)
	{
		if (!(Loaded.Commands[Index] == Original.Commands[Index]))
		{
			AddError(FString::Printf(TEXT("Command %d changed in the round trip"), Index));
			break;
		}
	}
	TestTrue(TEXT("Writing the loaded replay gives the same bytes"), DFSim::Tests::HashBytes(DFSim::Tests::Serialize(Loaded)) == DFSim::Tests::HashBytes(Bytes));

	// The replay of the loaded commands, twice, must reproduce what was recorded
	TestEqual(TEXT("Replay matches the recorded checksums"), DFSim::FindFirstMismatch(Loaded.Checksums, DFSim::Tests::Replayed(Loaded)), -1);
	TestEqual(TEXT("Replaying again gives the same checksums"), DFSim::FindFirstMismatch(DFSim::Tests::Replayed(Loaded), DFSim::Tests::Replayed(Loaded)), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimReplayRejectsBadDataTest, "DFSim.Core.Replay.RejectsBadData", DFSIM_REPLAY_TEST_FLAGS)

bool FDFSimReplayRejectsBadDataTest::RunTest(const FString& Parameters)
{
	const DFSim::FReplay Original = DFSim::RecordRandomReplay(5, 300, 50, 2);
	const TArray<uint8> Bytes = DFSim::Tests::Serialize(Original);
	DFSim::FReplay Loaded;

	TestTrue(TEXT("The untouched bytes are accepted"), DFSim::Tests::Deserialize(Bytes, Loaded));

	// Every proper prefix is a truncated file
	bool bAnyPrefixAccepted = false;
	for (int32 Length = 0; Length < Bytes.Num(); ++Length)
	{
		DFSim::FReplay Ignored;
		DFSim::FByteReader Reader(Bytes.GetData(), Length);
		bAnyPrefixAccepted |= DFSim::FReplay::Read(Reader, Ignored);
	}
	TestFalse(TEXT("Truncated data is rejected"), bAnyPrefixAccepted);

	TArray<uint8> Trailing = Bytes;
	Trailing.Add(0);
	TestFalse(TEXT("Trailing bytes are rejected"), DFSim::Tests::Deserialize(Trailing, Loaded));

	TArray<uint8> BadMagic = Bytes;
	BadMagic[0] ^= 0xFF;
	TestFalse(TEXT("A wrong magic is rejected"), DFSim::Tests::Deserialize(BadMagic, Loaded));

	TArray<uint8> BadVersion = Bytes;
	BadVersion[4] ^= 0xFF;
	TestFalse(TEXT("An unknown format version is rejected"), DFSim::Tests::Deserialize(BadVersion, Loaded));

	// A command count larger than the data must fail before anything is allocated (offset 28: after the 28-byte header)
	TArray<uint8> HugeCount = Bytes;
	HugeCount[28] = 0xFF;
	HugeCount[29] = 0xFF;
	HugeCount[30] = 0xFF;
	HugeCount[31] = 0xFF;
	TestFalse(TEXT("An impossible command count is rejected"), DFSim::Tests::Deserialize(HugeCount, Loaded));

	DFSim::FReplay PastTheEnd = Original;
	PastTheEnd.Commands[PastTheEnd.Commands.Num() - 1].Tick = PastTheEnd.TickCount;
	TestFalse(TEXT("A command after the last tick is rejected"), DFSim::Tests::Deserialize(DFSim::Tests::Serialize(PastTheEnd), Loaded));

	DFSim::FReplay Unsorted = Original;
	if (Unsorted.Commands.Num() >= 2)
	{
		const DFSim::FCommand First = Unsorted.Commands[0];
		Unsorted.Commands[0] = Unsorted.Commands[Unsorted.Commands.Num() - 1];
		Unsorted.Commands[Unsorted.Commands.Num() - 1] = First;
		TestFalse(TEXT("Commands out of tick order are rejected"), DFSim::Tests::Deserialize(DFSim::Tests::Serialize(Unsorted), Loaded));
	}

	DFSim::FReplay NoInterval = Original;
	NoInterval.ChecksumInterval = 0;
	TestFalse(TEXT("A zero checksum interval is rejected"), DFSim::Tests::Deserialize(DFSim::Tests::Serialize(NoInterval), Loaded));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimReplayDetectsDivergenceTest, "DFSim.Core.Replay.DetectsDivergence", DFSIM_REPLAY_TEST_FLAGS)

bool FDFSimReplayDetectsDivergenceTest::RunTest(const FString& Parameters)
{
	const DFSim::FReplay Original = DFSim::RecordRandomReplay(9, 1000, 100, 4);
	DFSim::FReplay Tampered = Original;

	// Change one command in the middle of the game: the checksums must diverge from that tick on, and not before
	const int32 Victim = Tampered.Commands.Num() / 2;
	const uint32 VictimTick = Tampered.Commands[Victim].Tick;
	Tampered.Commands[Victim].Type = 0;
	Tampered.Commands[Victim].Args[1] += 12345;

	const int32 Mismatch = DFSim::FindFirstMismatch(Original.Checksums, DFSim::Tests::Replayed(Tampered));
	TestEqual(TEXT("The first differing checksum is the one covering the changed tick"), Mismatch, int32(VictimTick / Original.ChecksumInterval));

	TArray<uint64> Short = Original.Checksums;
	Short.Pop();
	TestEqual(TEXT("A missing checksum is reported at the end of the shorter list"), DFSim::FindFirstMismatch(Original.Checksums, Short), Short.Num());
	return true;
}

#endif

bool FDFSimReplayPacksTest::RunTest(const FString& Parameters)
{
	DFSim::FReplay Replay = DFSim::RecordRandomReplay(5, 300, 50, 2);
	TestEqual(TEXT("A game with no mods lists none"), Replay.ContentPacks.Num(), 0);
	Replay.ContentPacks = { 7, 0x8000000000000001ull };
	const TArray<uint8> Bytes = DFSim::Tests::Serialize(Replay);
	DFSim::FReplay Loaded;
	TestTrue(TEXT("Reads back"), DFSim::Tests::Deserialize(Bytes, Loaded));
	TestTrue(TEXT("With its packs"), Loaded.ContentPacks == Replay.ContentPacks);
	TestTrue(TEXT("And the rest of the game"), Loaded.Checksums == Replay.Checksums && Loaded.Commands.Num() == Replay.Commands.Num());

	for (const TArray<uint64>& Bad : { TArray<uint64>{ 0 }, TArray<uint64>{ 9, 5 }, TArray<uint64>{ 5, 5 } })
	{
		DFSim::FReplay Other = Replay;
		Other.ContentPacks = Bad;
		DFSim::FReplay Out;
		TestFalse(TEXT("Pack id 0, descending packs and a pack twice are refused"), DFSim::Tests::Deserialize(DFSim::Tests::Serialize(Other), Out));
	}
	TArray<uint8> Huge = Bytes;
	Huge[28] = 0xff;
	Huge[29] = 0xff;
	DFSim::FReplay Out;
	TestFalse(TEXT("A count the bytes cannot hold is refused"), DFSim::Tests::Deserialize(Huge, Out));
	return true;
}
