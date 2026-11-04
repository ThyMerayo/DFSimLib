// Copyright Diego Merayo Merayo. All Rights Reserved

// Standalone command line front end for the replay pipeline, built outside Unreal by Scripts/CompareReplayChecksums.py
// with every compiler available. The output is plain text so that runs from different compilers and platforms can be
// compared byte for byte.
//
//   ReplayTool record <seed> <ticks> <interval> <players> [file]   record a random game, print it, optionally save it
//   ReplayTool run <file>                                          replay a saved game and verify its checksums
//   ReplayTool lockstep <seed> <ticks> <interval> <players> <delay> [faultClient faultTick]
//                                                                  play a game between clients over a simulated
//                                                                  network; check they all agree, or that they all
//                                                                  find the desync injected with the fault
//   ReplayTool snapshot <seed> <ticks> <interval> <players> <atTick>
//                                                                  record a random game, snapshot the simulation after
//                                                                  atTick ticks, restore the bytes into another
//                                                                  simulation and check that the rest of the game
//                                                                  gives the checksums of the full run
//   ReplayTool factory <seed> <ticks> <interval> <players> <atTick>
//                                                                  the same on the factory simulation, with a random
//                                                                  game of building and removing

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Factory/FactorySimulation.h"
#include "Hash/StateHasher.h"
#include "Replay/ByteStream.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"
#include "Snapshot/Snapshot.h"
#include "Testing/FactoryReplayGenerator.h"
#include "Testing/LockstepSession.h"
#include "Testing/ReplayGenerator.h"
#include "Testing/ToySim.h"
#include "Testing/ToySimulation.h"

using namespace DFSim;

static void PrintChecksums(const FReplay& Replay)
{
	for (int32 Index = 0; Index < Replay.Checksums.Num(); ++Index)
	{
		std::printf("checksum %d %016llx\n", Index, static_cast<unsigned long long>(Replay.Checksums[Index]));
	}
}

static uint64 HashBytes(const TArray<uint8>& Bytes)
{
	FStateHasher Hasher;
	for (int32 Index = 0; Index < Bytes.Num(); ++Index)
	{
		Hasher.AddU8(Bytes[Index]);
	}
	return Hasher.Finish();
}

static bool ReadFile(const char* Path, TArray<uint8>& OutBytes)
{
	std::FILE* File = std::fopen(Path, "rb");
	if (File == nullptr)
	{
		return false;
	}
	int Byte = 0;
	while ((Byte = std::fgetc(File)) != EOF)
	{
		OutBytes.Add(static_cast<uint8>(Byte));
	}
	std::fclose(File);
	return true;
}

static bool WriteFile(const char* Path, const TArray<uint8>& Bytes)
{
	std::FILE* File = std::fopen(Path, "wb");
	if (File == nullptr)
	{
		return false;
	}
	const size_t Written = std::fwrite(Bytes.GetData(), 1, static_cast<size_t>(Bytes.Num()), File);
	std::fclose(File);
	return Written == static_cast<size_t>(Bytes.Num());
}

static int Record(int Argc, char** Argv)
{
	if (Argc < 6)
	{
		return 2;
	}
	const uint64 Seed = std::strtoull(Argv[2], nullptr, 10);
	const uint32 Ticks = static_cast<uint32>(std::strtoul(Argv[3], nullptr, 10));
	const uint32 Interval = static_cast<uint32>(std::strtoul(Argv[4], nullptr, 10));
	const uint16 Players = static_cast<uint16>(std::strtoul(Argv[5], nullptr, 10));
	if (Interval == 0)
	{
		return 2;
	}

	const FReplay Replay = RecordRandomReplay(Seed, Ticks, Interval, Players);
	FByteWriter Writer;
	Replay.Write(Writer);

	std::printf("record seed=%llu ticks=%u interval=%u players=%u\n", static_cast<unsigned long long>(Seed), Ticks, Interval, static_cast<unsigned>(Players));
	std::printf("commands %d\n", Replay.Commands.Num());
	std::printf("bytes %d\n", Writer.Bytes.Num());
	std::printf("filehash %016llx\n", static_cast<unsigned long long>(HashBytes(Writer.Bytes)));
	PrintChecksums(Replay);

	if (Argc >= 7 && !WriteFile(Argv[6], Writer.Bytes))
	{
		std::fprintf(stderr, "cannot write %s\n", Argv[6]);
		return 1;
	}
	return 0;
}

static int Lockstep(int Argc, char** Argv)
{
	if (Argc < 7)
	{
		return 2;
	}
	const uint64 Seed = std::strtoull(Argv[2], nullptr, 10);
	const uint32 Ticks = static_cast<uint32>(std::strtoul(Argv[3], nullptr, 10));
	const uint32 Interval = static_cast<uint32>(std::strtoul(Argv[4], nullptr, 10));
	const uint16 Players = static_cast<uint16>(std::strtoul(Argv[5], nullptr, 10));
	const uint32 Delay = static_cast<uint32>(std::strtoul(Argv[6], nullptr, 10));
	if (Interval == 0 || Players == 0)
	{
		return 2;
	}

	// Optionally break one client's simulation at a tick, to see the desync detectors find it
	FLockstepFault Fault;
	if (Argc >= 9)
	{
		Fault.Client = static_cast<int32>(std::strtol(Argv[7], nullptr, 10));
		Fault.Tick = static_cast<uint32>(std::strtoul(Argv[8], nullptr, 10));
	}

	const FLockstepSessionResult Session = RunLockstepSession(Seed, Ticks, Interval, Players, Delay, Fault);
	FByteWriter Writer;
	Session.Replay.Write(Writer);

	std::printf("lockstep seed=%llu ticks=%u interval=%u players=%u delay=%u\n", static_cast<unsigned long long>(Seed), Ticks, Interval, static_cast<unsigned>(Players), Delay);
	std::printf("commands %d\n", Session.Replay.Commands.Num());
	std::printf("bytes %d\n", Writer.Bytes.Num());
	std::printf("filehash %016llx\n", static_cast<unsigned long long>(HashBytes(Writer.Bytes)));
	std::printf("wire %llu %016llx\n", static_cast<unsigned long long>(Session.WireBytes), static_cast<unsigned long long>(Session.WireHash));
	PrintChecksums(Session.Replay);
	if (Fault.Client >= 0)
	{
		// With a fault the right outcome is that every client found the same desync
		std::printf("fault client=%d tick=%u\n", Fault.Client, Fault.Tick);
		std::printf("detecting %d match %d\n", Session.ClientsDetecting, Session.bReportsMatch ? 1 : 0);
		if (Session.ClientsDetecting > 0)
		{
			std::printf("desync tick=%u lastgood=%u suspects=", Session.Desync.TickCount, Session.Desync.LastVerifiedTick);
			for (int32 Index = 0; Index < Session.Desync.Suspects.Num(); ++Index)
			{
				std::printf("%s%u", Index > 0 ? "," : "", static_cast<unsigned>(Session.Desync.Suspects[Index]));
			}
			std::printf("\n");
		}
		const bool bFound = Session.ClientsDetecting == static_cast<int32>(Players) && Session.bReportsMatch;
		std::printf(bFound ? "desync found\n" : "desync NOT found\n");
		return bFound ? 0 : 1;
	}
	if (!Session.bAgreed)
	{
		std::printf("clients DISAGREE\n");
		return 1;
	}
	std::printf("clients agree\n");
	return 0;
}

static int SnapshotGame(int Argc, char** Argv)
{
	if (Argc < 7)
	{
		return 2;
	}
	const uint64 Seed = std::strtoull(Argv[2], nullptr, 10);
	const uint32 Ticks = static_cast<uint32>(std::strtoul(Argv[3], nullptr, 10));
	const uint32 Interval = static_cast<uint32>(std::strtoul(Argv[4], nullptr, 10));
	const uint16 Players = static_cast<uint16>(std::strtoul(Argv[5], nullptr, 10));
	const uint32 At = static_cast<uint32>(std::strtoul(Argv[6], nullptr, 10));
	if (Interval == 0 || Players == 0 || At > Ticks)
	{
		return 2;
	}

	const FReplay Replay = RecordRandomReplay(Seed, Ticks, Interval, Players);
	FToySimulation Original(Seed);
	TArray<uint64> Ignored;
	if (!RunReplay(Replay, Original, Ignored, 0, At))
	{
		return 1;
	}
	const FSnapshot Snapshot = FSnapshot::Capture(Original, FToySim::Version);
	FByteWriter Writer;
	Snapshot.Write(Writer);

	std::printf("snapshot seed=%llu ticks=%u interval=%u players=%u at=%u\n", static_cast<unsigned long long>(Seed), Ticks, Interval, static_cast<unsigned>(Players), At);
	std::printf("bytes %d\n", Writer.Bytes.Num());
	std::printf("filehash %016llx\n", static_cast<unsigned long long>(HashBytes(Writer.Bytes)));
	std::printf("statehash %016llx\n", static_cast<unsigned long long>(Snapshot.Hash));

	// Through the bytes, into a simulation that began as another game
	FByteReader Reader(Writer.Bytes);
	FSnapshot Received;
	FToySimulation Restored(Seed + 1);
	if (!FSnapshot::Read(Reader, Received) || !Received.Restore(Restored, FToySim::Version))
	{
		std::printf("restore FAILED\n");
		return 1;
	}

	TArray<uint64> Checksums;
	const bool bPlayed = RunReplay(Replay, Restored, Checksums, At);
	for (int32 Index = 0; Index < Checksums.Num(); ++Index)
	{
		std::printf("checksum %u %016llx\n", At / Interval + static_cast<uint32>(Index), static_cast<unsigned long long>(Checksums[Index]));
	}
	TArray<uint64> Expected;
	for (int32 Index = static_cast<int32>(At / Interval); Index < Replay.Checksums.Num(); ++Index)
	{
		Expected.Add(Replay.Checksums[Index]);
	}
	if (!bPlayed || FindFirstMismatch(Checksums, Expected) >= 0)
	{
		std::printf("snapshot MISMATCH\n");
		return 1;
	}
	std::printf("restore ok\n");
	return 0;
}

static int Run(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		return 2;
	}
	TArray<uint8> Bytes;
	if (!ReadFile(Argv[2], Bytes))
	{
		std::fprintf(stderr, "cannot read %s\n", Argv[2]);
		return 1;
	}

	FByteReader Reader(Bytes);
	FReplay Replay;
	if (!FReplay::Read(Reader, Replay))
	{
		std::fprintf(stderr, "%s is not a valid replay\n", Argv[2]);
		return 1;
	}
	if (Replay.SimVersion != FToySim::Version)
	{
		std::fprintf(stderr, "replay was recorded with sim version %u, this is %u\n", Replay.SimVersion, FToySim::Version);
		return 1;
	}

	FToySim Sim;
	Sim.Init(Replay.Seed);
	FReplay Replayed = Replay;
	Replayed.Checksums.Reset();
	const bool bConsumed = RunReplay(Replay, Sim, Replayed.Checksums);

	PrintChecksums(Replayed);
	const int32 Mismatch = FindFirstMismatch(Replay.Checksums, Replayed.Checksums);
	if (!bConsumed || Mismatch >= 0)
	{
		std::printf("verify MISMATCH at checksum %d\n", Mismatch);
		return 1;
	}
	std::printf("verify ok\n");
	return 0;
}

// Plays a random factory game, snapshots the world after atTick ticks and plays on from the restored copy, which
// must agree with the original to the end; prints what the whole game came to
static int FactoryGame(int Argc, char** Argv)
{
	if (Argc < 7)
	{
		return 2;
	}
	const uint64 Seed = std::strtoull(Argv[2], nullptr, 10);
	const uint32 Ticks = static_cast<uint32>(std::strtoul(Argv[3], nullptr, 10));
	const uint32 Interval = static_cast<uint32>(std::strtoul(Argv[4], nullptr, 10));
	const uint16 Players = static_cast<uint16>(std::strtoul(Argv[5], nullptr, 10));
	const uint32 At = static_cast<uint32>(std::strtoul(Argv[6], nullptr, 10));
	if (Interval == 0 || Players == 0 || At > Ticks)
	{
		return 2;
	}

	const FReplay Replay = RecordFactoryReplay(Seed, Ticks, Interval, Players);
	FByteWriter ReplayBytes;
	Replay.Write(ReplayBytes);
	std::printf("factory seed=%llu ticks=%u interval=%u players=%u at=%u\n", static_cast<unsigned long long>(Seed), Ticks, Interval, static_cast<unsigned>(Players), At);
	std::printf("commands %d\n", Replay.Commands.Num());
	std::printf("filehash %016llx\n", static_cast<unsigned long long>(HashBytes(ReplayBytes.Bytes)));

	FFactorySimulation Original(Seed);
	TArray<uint64> Ignored;
	if (!RunReplay(Replay, Original, Ignored, 0, At))
	{
		return 1;
	}
	const FSnapshot Snapshot = FSnapshot::Capture(Original, FFactorySimulation::Version);
	FByteWriter Writer;
	Snapshot.Write(Writer);
	std::printf("snapshot bytes %d filehash %016llx statehash %016llx\n", Writer.Bytes.Num(), static_cast<unsigned long long>(HashBytes(Writer.Bytes)), static_cast<unsigned long long>(Snapshot.Hash));

	FByteReader Reader(Writer.Bytes);
	FSnapshot Received;
	FFactorySimulation Restored(Seed + 1);
	if (!FSnapshot::Read(Reader, Received) || !Received.Restore(Restored, FFactorySimulation::Version))
	{
		std::printf("restore FAILED\n");
		return 1;
	}

	TArray<uint64> Checksums;
	const bool bPlayed = RunReplay(Replay, Restored, Checksums, At);
	TArray<uint64> Expected;
	for (int32 Index = static_cast<int32>(At / Interval); Index < Replay.Checksums.Num(); ++Index)
	{
		Expected.Add(Replay.Checksums[Index]);
	}
	if (!bPlayed || FindFirstMismatch(Checksums, Expected) >= 0)
	{
		std::printf("factory MISMATCH\n");
		return 1;
	}
	PrintChecksums(Replay);
	std::printf("world buildings %d placed %u removed %u refused %u mined %u delivered %u produced %u on-belts %d\n", Restored.CountBuildings(), Restored.GetPlaced(), Restored.GetRemoved(), Restored.GetRefused(), Restored.GetMined(), Restored.GetDelivered(), Restored.GetProduced(), Restored.CountItemsOnBelts());
	std::printf("restore ok\n");
	return 0;
}

int main(int Argc, char** Argv)
{
	int Result = 2;
	if (Argc >= 2 && std::strcmp(Argv[1], "record") == 0)
	{
		Result = Record(Argc, Argv);
	}
	else if (Argc >= 2 && std::strcmp(Argv[1], "run") == 0)
	{
		Result = Run(Argc, Argv);
	}
	else if (Argc >= 2 && std::strcmp(Argv[1], "lockstep") == 0)
	{
		Result = Lockstep(Argc, Argv);
	}
	else if (Argc >= 2 && std::strcmp(Argv[1], "snapshot") == 0)
	{
		Result = SnapshotGame(Argc, Argv);
	}
	else if (Argc >= 2 && std::strcmp(Argv[1], "factory") == 0)
	{
		Result = FactoryGame(Argc, Argv);
	}
	if (Result == 2)
	{
		std::fprintf(stderr,
			"usage: ReplayTool record <seed> <ticks> <interval> <players> [file] | run <file> | lockstep <seed> <ticks> <interval> <players> <delay> [faultClient faultTick] | snapshot <seed> <ticks> <interval> <players> <atTick>\n");
	}
	return Result;
}
