// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/LockstepClient.h"
#include "Replay/ByteStream.h"
#include "Snapshot/Snapshot.h"

namespace DFSim
{
	// Everything a player needs to join a game in progress, as the host sends it: the seat they take, the simulation
	// as it stands after Snapshot.Tick ticks, which seats have somebody in them, and the messages the other peers sent
	// that the host has already relayed for the ticks from there on (the ones sent after that reach the new player
	// as usual). With these the new player's client is in the same position as every other: the next tick it runs is
	// Snapshot.Tick, with all the input for it and the ticks after it that exist so far.
	//
	// The byte format is explicit and versioned, like the replay's, and reading rejects anything inconsistent.
	struct DFSIMCORE_API FLateJoinBundle
	{
		// "DFLJ" read as little-endian bytes
		static constexpr uint32 Magic = 0x4a4c4644;
		static constexpr uint32 FormatVersion = 1;

		// Limits checked before anything is allocated
		static constexpr uint32 MaxMessageSize = 8192;
		static constexpr uint32 MaxMessages = 1u << 20;
		static constexpr uint32 MaxPlayers = 1u << 16;

		// What the host relayed: who it came from and the message as sent
		struct FMessage
		{
			uint16 From = 0;
			TArray<uint8> Bytes;
		};

		// The seat the new player takes
		uint16 Player = 0;

		// The first tick the new player has to send input for
		uint32 NextIssue = 0;

		// Per seat, whether somebody plays it now, the new player's included
		TArray<uint8> Active;

		FSnapshot Snapshot;

		// In the order they were relayed
		TArray<FMessage> Messages;

		void Write(FByteWriter& Out) const;

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FLateJoinBundle& Out);

		// Brings a client that was started from this bundle level with the others: who is playing, then the relayed
		// messages as if they had just arrived. Returns false when one of them is refused as damaged, spoofed,
		// contradictory or out of range; repeats and ticks the snapshot already covers are harmless.
		[[nodiscard]] bool Prime(FLockstepClient& Client) const;
	};
} // namespace DFSim
