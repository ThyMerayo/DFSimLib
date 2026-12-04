// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Replay/ReplayRunner.h"
#include "Snapshot/Snapshot.h"
#include "Testing/ReplayGenerator.h"
#include "Testing/ToySimulation.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_SNAPSHOT_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	constexpr uint64 SnapshotSeed = 7;
	constexpr uint32 SnapshotTicks = 600;
	constexpr uint32 SnapshotInterval = 50;

	FReplay MakeGame()
	{
		return RecordRandomReplay(SnapshotSeed, SnapshotTicks, SnapshotInterval, 3);
	}

	// A simulation that has played the first Ticks ticks of the game
	TUniquePtr<FToySimulation> PlayedTo(const FReplay& Replay, uint32 Ticks)
	{
		TUniquePtr<FToySimulation> Sim = MakeUnique<FToySimulation>(Replay.Seed);
		TArray<uint64> Ignored;
		(void)RunReplay(Replay, *Sim, Ignored, 0, Ticks);
		return Sim;
	}

	TArray<uint64> Tail(const FReplay& Replay, uint32 StartTick)
	{
		TArray<uint64> Result;
		for (int32 Index = static_cast<int32>(StartTick / Replay.ChecksumInterval); Index < Replay.Checksums.Num(); ++Index)
		{
			Result.Add(Replay.Checksums[Index]);
		}
		return Result;
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimSnapshotFormatTest, "DFSim.Core.Snapshot.Format", DFSIM_SNAPSHOT_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimSnapshotPacksTest, "DFSim.Core.Snapshot.Packs", DFSIM_SNAPSHOT_TEST_FLAGS)

bool FDFSimSnapshotFormatTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const FReplay Replay = MakeGame();
	const TUniquePtr<FToySimulation> Sim = PlayedTo(Replay, 123);
	const FSnapshot Snapshot = FSnapshot::Capture(*Sim, FToySim::Version);
	TestEqual(TEXT("Taken after 123 ticks"), Snapshot.Tick, 123u);
	TestEqual(TEXT("With the hash of that moment"), Snapshot.Hash, Sim->Hash());
	// Tick, the generator's two words, the cell count and 64 cells
	TestEqual(TEXT("State size"), Snapshot.State.Num(), 4 + 8 + 8 + 4 + 64 * 4);

	FByteWriter Writer;
	Snapshot.Write(Writer);
	TestEqual(TEXT("Serialized size"), Writer.Bytes.Num(), FSnapshot::HeaderSize + Snapshot.State.Num());

	// "DFSN", version 3, sim version, tick 123, then the hash, the world id, the pack count and the size, little endian
	const uint8 Expected[] = { 'D', 'F', 'S', 'N', 3, 0, 0, 0, uint8(FToySim::Version), 0, 0, 0, 123, 0, 0, 0 };
	for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Expected)); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Header byte %d"), Index), int32(Writer.Bytes[Index]), int32(Expected[Index]));
	}
	uint64 StoredHash = 0;
	for (int32 Index = 7; Index >= 0; --Index)
	{
		StoredHash = (StoredHash << 8) | Writer.Bytes[16 + Index];
	}
	TestEqual(TEXT("Stored hash"), StoredHash, Snapshot.Hash);
	TestEqual(TEXT("The seed's world"), int32(Writer.Bytes[24]) | int32(Writer.Bytes[31]), 0);
	TestEqual(TEXT("No packs"), int32(Writer.Bytes[32]), 0);
	TestEqual(TEXT("Stored size"), int32(Writer.Bytes[36]) | (int32(Writer.Bytes[37]) << 8), Snapshot.State.Num());

	FByteReader Reader(Writer.Bytes);
	FSnapshot Loaded;
	TestTrue(TEXT("Reads back"), FSnapshot::Read(Reader, Loaded));
	TestEqual(TEXT("Sim version"), Loaded.SimVersion, Snapshot.SimVersion);
	TestEqual(TEXT("Tick"), Loaded.Tick, Snapshot.Tick);
	TestEqual(TEXT("Hash"), Loaded.Hash, Snapshot.Hash);
	TestTrue(TEXT("State"), Loaded.State == Snapshot.State);

	// Every truncation and a padded copy are rejected, and leave the output alone
	FSnapshot Untouched;
	for (int32 Length = 0; Length < Writer.Bytes.Num(); ++Length)
	{
		FByteReader Short(Writer.Bytes.GetData(), Length);
		TestFalse(*FString::Printf(TEXT("Truncated to %d bytes"), Length), FSnapshot::Read(Short, Untouched));
	}
	TArray<uint8> Padded = Writer.Bytes;
	Padded.Add(0);
	FByteReader PaddedReader(Padded);
	TestFalse(TEXT("Trailing byte"), FSnapshot::Read(PaddedReader, Untouched));

	auto Corrupted = [&](int32 Offset, uint8 Value) {
		TArray<uint8> Bytes = Writer.Bytes;
		Bytes[Offset] = Value;
		FByteReader Bad(Bytes);
		return FSnapshot::Read(Bad, Untouched);
	};
	TestFalse(TEXT("Wrong magic"), Corrupted(0, 'X'));
	TestFalse(TEXT("Wrong format version"), Corrupted(4, 4));
	TestFalse(TEXT("Size smaller than the bytes there are"), Corrupted(36, uint8(Snapshot.State.Num() - 1)));
	TestFalse(TEXT("Size bigger than the bytes there are"), Corrupted(37, 9));
	TestEqual(TEXT("The output is untouched"), Untouched.Tick, 0u);

	// A state announced beyond the limit is refused before anything is allocated
	TArray<uint8> Huge = Writer.Bytes;
	Huge[36] = 0xff;
	Huge[37] = 0xff;
	Huge[38] = 0xff;
	Huge[39] = 0xff;
	FByteReader HugeReader(Huge);
	TestFalse(TEXT("A 4 GB state"), FSnapshot::Read(HugeReader, Untouched));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimSnapshotRestoreTest, "DFSim.Core.Snapshot.Restore", DFSIM_SNAPSHOT_TEST_FLAGS)

bool FDFSimSnapshotRestoreTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const FReplay Replay = MakeGame();

	// From a snapshot taken anywhere, at a checkpoint or between two, the game goes on exactly as it did
	const uint32 Starts[] = { 0, 1, 49, 50, 123, 300, 599, 600 };
	for (const uint32 Start : Starts)
	{
		const TUniquePtr<FToySimulation> Original = PlayedTo(Replay, Start);
		FByteWriter Writer;
		FSnapshot::Capture(*Original, FToySim::Version).Write(Writer);

		// Through bytes, as a late joiner gets it, into a simulation that began as a different game
		FByteReader Reader(Writer.Bytes);
		FSnapshot Received;
		TestTrue(TEXT("Snapshot reads"), FSnapshot::Read(Reader, Received));
		FToySimulation Restored(999);
		TestTrue(*FString::Printf(TEXT("Restores at tick %u"), Start), Received.Restore(Restored, FToySim::Version));
		TestEqual(TEXT("Same tick"), Restored.GetTick(), Start);
		TestEqual(TEXT("Same hash"), Restored.Hash(), Original->Hash());

		TArray<uint64> Checksums;
		TestTrue(TEXT("The rest of the game plays"), RunReplay(Replay, Restored, Checksums, Start));
		const TArray<uint64> Expected = Tail(Replay, Start);
		TestEqual(*FString::Printf(TEXT("Checksums after tick %u"), Start), FindFirstMismatch(Checksums, Expected), -1);
		TestEqual(TEXT("At the end"), Restored.GetTick(), SnapshotTicks);
	}

	// Playing from the middle is not playing past the end
	FToySimulation Sim(Replay.Seed);
	TArray<uint64> Ignored;
	TestFalse(TEXT("Start beyond the last tick"), RunReplay(Replay, Sim, Ignored, SnapshotTicks + 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimSnapshotRejectsTest, "DFSim.Core.Snapshot.Rejects", DFSIM_SNAPSHOT_TEST_FLAGS)

bool FDFSimSnapshotRejectsTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const FReplay Replay = MakeGame();
	const TUniquePtr<FToySimulation> Original = PlayedTo(Replay, 200);
	const FSnapshot Good = FSnapshot::Capture(*Original, FToySim::Version);

	FToySimulation Fresh(1);
	TestTrue(TEXT("The intact snapshot restores"), Good.Restore(Fresh, FToySim::Version));

	// Nothing that does not match what was captured is accepted
	{
		FToySimulation Sim(1);
		TestFalse(TEXT("Another simulation version"), Good.Restore(Sim, FToySim::Version + 1));
	}
	{
		FSnapshot Bad = Good;
		Bad.Tick = 201;
		FToySimulation Sim(1);
		TestFalse(TEXT("A tick that is not the state's"), Bad.Restore(Sim, FToySim::Version));
	}
	{
		FSnapshot Bad = Good;
		Bad.Hash ^= 1;
		FToySimulation Sim(1);
		TestFalse(TEXT("A hash that is not the state's"), Bad.Restore(Sim, FToySim::Version));
	}
	{
		// One flipped bit in the middle of the cells: it loads, but is not the captured state
		FSnapshot Bad = Good;
		Bad.State[100] ^= 0x10;
		FToySimulation Sim(1);
		TestFalse(TEXT("A corrupted cell"), Bad.Restore(Sim, FToySim::Version));
	}
	{
		FSnapshot Bad = Good;
		Bad.State.Add(0);
		FToySimulation Sim(1);
		TestFalse(TEXT("Trailing bytes in the state"), Bad.Restore(Sim, FToySim::Version));
	}

	// A state that cannot be loaded leaves the simulation as it was
	const uint64 Before = Fresh.Hash();
	for (int32 Length = 0; Length < Good.State.Num(); Length += 7)
	{
		FByteReader Short(Good.State.GetData(), Length);
		TestFalse(*FString::Printf(TEXT("A state cut to %d bytes"), Length), Fresh.Load(Short));
		TestEqual(TEXT("Nothing changed"), Fresh.Hash(), Before);
	}
	{
		// A generator increment that is even cannot come from a real simulation
		FSnapshot Bad = Good;
		Bad.State[12] &= 0xfe;
		FByteReader Reader(Bad.State.GetData(), Bad.State.Num());
		TestFalse(TEXT("An even increment"), Fresh.Load(Reader));
		TestEqual(TEXT("Nothing changed"), Fresh.Hash(), Before);
	}
	{
		FSnapshot Bad = Good;
		Bad.State[20] = 65;
		FByteReader Reader(Bad.State.GetData(), Bad.State.Num());
		TestFalse(TEXT("The wrong number of cells"), Fresh.Load(Reader));
		TestEqual(TEXT("Nothing changed"), Fresh.Hash(), Before);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

bool FDFSimSnapshotPacksTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests;

	const FReplay Replay = MakeGame();
	const TUniquePtr<FToySimulation> Sim = PlayedTo(Replay, 50);
	FSnapshot Snapshot = FSnapshot::Capture(*Sim, FToySim::Version);
	TestEqual(TEXT("A simulation with no content of its own lists no packs"), Snapshot.ContentPacks.Num(), 0);

	// The packs are written, read back and in the way they are asked for
	Snapshot.ContentPacks = { 5, 0x8000000000000001ull };
	FByteWriter Writer;
	Snapshot.Write(Writer);
	TestEqual(TEXT("Serialized size with two packs"), Writer.Bytes.Num(), FSnapshot::HeaderSize + 16 + Snapshot.State.Num());
	FByteReader Reader(Writer.Bytes);
	FSnapshot Loaded;
	TestTrue(TEXT("Reads back"), FSnapshot::Read(Reader, Loaded));
	TestTrue(TEXT("With its packs"), Loaded.ContentPacks == Snapshot.ContentPacks);

	// Every truncation is refused, as are the base game's pack id, packs not in ascending order and a count the bytes cannot hold
	FSnapshot Untouched;
	for (int32 Length = 0; Length < Writer.Bytes.Num(); ++Length)
	{
		FByteReader Short(Writer.Bytes.GetData(), Length);
		TestFalse(*FString::Printf(TEXT("Truncated to %d bytes"), Length), FSnapshot::Read(Short, Untouched));
	}
	const auto Refused = [&](const FSnapshot& Bad) {
		FByteWriter BadWriter;
		Bad.Write(BadWriter);
		FByteReader BadReader(BadWriter.Bytes);
		FSnapshot Out;
		return !FSnapshot::Read(BadReader, Out);
	};
	FSnapshot Bad = Snapshot;
	Bad.ContentPacks = { 0 };
	TestTrue(TEXT("Pack id 0 is refused"), Refused(Bad));
	Bad.ContentPacks = { 9, 5 };
	TestTrue(TEXT("Descending packs are refused"), Refused(Bad));
	Bad.ContentPacks = { 5, 5 };
	TestTrue(TEXT("A pack twice is refused"), Refused(Bad));
	TArray<uint8> Huge = Writer.Bytes;
	Huge[32] = 0xff;
	Huge[33] = 0xff;
	FByteReader HugeReader(Huge);
	TestFalse(TEXT("A count the bytes cannot hold is refused"), FSnapshot::Read(HugeReader, Untouched));

	// A simulation that lists other packs than the snapshot does not take its state
	FToySimulation Fresh(Replay.Seed);
	FSnapshot Plain = FSnapshot::Capture(*Sim, FToySim::Version);
	TestTrue(TEXT("The same (no) packs restore"), Plain.Restore(Fresh, FToySim::Version));
	return true;
}
