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

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Hash/StateHasher.h"
#include "Replay/ByteStream.h"
#include "Replay/Replay.h"
#include "Replay/ReplayRunner.h"
#include "Testing/LockstepSession.h"
#include "Testing/ReplayGenerator.h"
#include "Testing/ToySim.h"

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
	if (Result == 2)
	{
		std::fprintf(stderr, "usage: ReplayTool record <seed> <ticks> <interval> <players> [file] | run <file> | lockstep <seed> <ticks> <interval> <players> <delay> [faultClient faultTick]\n");
	}
	return Result;
}
