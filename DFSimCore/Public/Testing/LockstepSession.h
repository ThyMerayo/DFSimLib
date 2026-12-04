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
	[[nodiscard]] DFSIMCORE_API FLockstepSessionResult RunLockstepSession(
		uint64 Seed, uint32 TickCount, uint32 ChecksumInterval, uint16 PlayerCount, uint32 InputDelay, FLockstepFault Fault = FLockstepFault());
} // namespace DFSim
