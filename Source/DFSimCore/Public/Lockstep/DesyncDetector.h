// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"

namespace DFSim
{
	// What a peer broadcasts every checksum interval: the hash of its simulation after TickCount ticks
	struct DFSIMCORE_API FChecksumMessage
	{
		static constexpr int32 SerializedSize = 2 + 4 + 8;

		uint16 Player = 0;
		uint32 TickCount = 0;
		uint64 Hash = 0;

		void Write(FByteWriter& Out) const;

		// Returns false, leaving Out untouched, when the bytes are truncated or have trailing data
		[[nodiscard]] static bool Read(FByteReader& In, FChecksumMessage& Out);

		friend bool operator==(const FChecksumMessage&, const FChecksumMessage&) = default;
	};

	enum class EChecksumResult : uint8
	{
		Accepted,
		// The same hash was already stored for that player and checkpoint; nothing changed
		Duplicate,
		// A different hash was already stored for that player and checkpoint; the first one is kept
		Conflict,
		// That checkpoint was already verified
		Late,
		// The checkpoint is further ahead than the detector holds
		TooFar,
		UnknownPlayer,
		// TickCount is zero or not a multiple of the checksum interval
		NotACheckpoint,
	};

	// The first checkpoint where the peers disagreed
	struct FDesyncReport
	{
		// The peers disagree on the state after this many ticks...
		uint32 TickCount = 0;

		// ...and agreed after this many (0 for the start), so the divergence happened in ticks [LastVerifiedTick, TickCount)
		uint32 LastVerifiedTick = 0;

		// Per player, whether its hash had arrived when the disagreement was found, and the hash
		TArray<uint8> Present;
		TArray<uint64> Hashes;

		// The players whose hash differs from the one most players have. Empty when there is no strict majority,
		// as with two peers, or while too few hashes are in to tell.
		TArray<uint16> Suspects;
	};

	// Compares the state checksums that peers exchange every ChecksumInterval ticks, to find a desync soon after it
	// happens and say where. Every peer feeds it its own checksum and the ones received from the others; checkpoints
	// are judged in order, so the report always names the earliest disagreement, whatever order the messages arrived
	// in. A checkpoint is decided when all players' hashes are in, or as soon as two of them differ.
	//
	// The detector does not stop the simulation: it is up to the caller to halt, show the report and save the replay.
	// After a desync it keeps the first one and judges nothing more, except that the report is refined with the
	// hashes of the same checkpoint that arrive afterwards, so the suspects get firmer as the other peers report.
	class DFSIMCORE_API FDesyncDetector
	{
	public:
		// Window is how many checkpoints ahead of the next undecided one the detector accepts. StartTick is the tick
		// the simulation is at when the detector starts: zero for a new game, the tick of the snapshot for a player who
		// joins late, who has nothing to compare before it.
		FDesyncDetector(uint16 InPlayerCount, uint32 InChecksumInterval, uint32 InWindow = 64, uint32 StartTick = 0);

		[[nodiscard]] EChecksumResult Submit(uint16 Player, uint32 TickCount, uint64 Hash);

		// Whether a player counts: a checkpoint is decided when the hashes of all active players are in. A player
		// nobody plays at the moment, one who left or has not joined yet, is not waited for; all are active at first.
		// Their hashes are still compared when they do arrive.
		//
		// A player who takes a seat in a game in progress starts at the tick of the snapshot they were given, FromTick,
		// and has no hash for the checkpoints before it: those, even if still undecided here, do not wait for them.
		void SetActive(uint16 Player, bool bActive, uint32 FromTick = 0);

		[[nodiscard]] bool HasDesync() const { return bDesync; }

		// Valid when HasDesync is true
		[[nodiscard]] const FDesyncReport& GetReport() const { return Report; }

		// The tick count up to which every peer is known to agree; 0 until the first checkpoint is verified
		[[nodiscard]] uint32 VerifiedTick() const { return Next * Interval; }

	private:
		struct FSlot
		{
			TArray<uint8> Present;
			TArray<uint64> Hashes;
			int32 Count = 0;
		};

		// Decides the checkpoints that can be decided, in order
		void Judge();

		// The hashes of every active player are in, and there is somebody to compare
		[[nodiscard]] bool IsComplete(const FSlot& Slot) const;

		[[nodiscard]] bool HasMismatch(const FSlot& Slot) const;

		void BuildReport(const FSlot& Slot);

		uint16 PlayerCount;
		uint32 Interval;
		uint32 Window;
		// The next checkpoint to decide, as an index: checkpoint N is the state after (N + 1) * Interval ticks
		uint32 Next = 0;
		bool bDesync = false;
		FDesyncReport Report;
		TArray<uint8> Active;

		// The first checkpoint each active player has a hash for
		TArray<uint32> ActiveFrom;
		TArray<FSlot> Slots;
	};
} // namespace DFSim
