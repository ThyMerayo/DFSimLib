// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"

namespace DFSim
{
	// What a peer broadcasts every checksum interval: the hash of its simulation after TickCount ticks
	struct FChecksumMessage
	{
		static constexpr int32 SerializedSize = 2 + 4 + 8;

		uint16 Player = 0;
		uint32 TickCount = 0;
		uint64 Hash = 0;

		void Write(FByteWriter& Out) const
		{
			Out.WriteU16(Player);
			Out.WriteU32(TickCount);
			Out.WriteU64(Hash);
		}

		// Returns false, leaving Out untouched, when the bytes are truncated or have trailing data
		[[nodiscard]] static bool Read(FByteReader& In, FChecksumMessage& Out)
		{
			FChecksumMessage Result;
			Result.Player = In.ReadU16();
			Result.TickCount = In.ReadU32();
			Result.Hash = In.ReadU64();
			if (In.bFailed || In.Remaining() != 0)
			{
				return false;
			}
			Out = Result;
			return true;
		}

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
	class FDesyncDetector
	{
	public:
		// Window is how many checkpoints ahead of the next undecided one the detector accepts. StartTick is the tick
		// the simulation is at when the detector starts: zero for a new game, the tick of the snapshot for a player who
		// joins late, who has nothing to compare before it.
		FDesyncDetector(uint16 InPlayerCount, uint32 InChecksumInterval, uint32 InWindow = 64, uint32 StartTick = 0)
			: PlayerCount(InPlayerCount)
			, Interval(InChecksumInterval > 0 ? InChecksumInterval : 1)
			, Window(InWindow > 0 ? InWindow : 1)
		{
			Next = StartTick / Interval;
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				Active.Add(1);
				ActiveFrom.Add(0);
			}
			Slots.Reserve(static_cast<int32>(Window));
			for (uint32 Index = 0; Index < Window; ++Index)
			{
				FSlot Slot;
				for (uint16 Player = 0; Player < PlayerCount; ++Player)
				{
					Slot.Present.Add(0);
					Slot.Hashes.Add(0);
				}
				Slots.Add(Slot);
			}
		}

		[[nodiscard]] EChecksumResult Submit(uint16 Player, uint32 TickCount, uint64 Hash)
		{
			if (Player >= PlayerCount)
			{
				return EChecksumResult::UnknownPlayer;
			}
			if (TickCount == 0 || TickCount % Interval != 0)
			{
				return EChecksumResult::NotACheckpoint;
			}
			const uint32 Checkpoint = TickCount / Interval - 1;
			if (Checkpoint < Next)
			{
				return EChecksumResult::Late;
			}
			if (Checkpoint - Next >= Window)
			{
				return EChecksumResult::TooFar;
			}

			FSlot& Slot = Slots[static_cast<int32>(Checkpoint % Window)];
			if (Slot.Present[Player] != 0)
			{
				return Slot.Hashes[Player] == Hash ? EChecksumResult::Duplicate : EChecksumResult::Conflict;
			}
			Slot.Present[Player] = 1;
			Slot.Hashes[Player] = Hash;
			++Slot.Count;
			Judge();
			if (bDesync && Checkpoint == Next)
			{
				// A hash of the disagreeing checkpoint arrived late: refine the report with it
				BuildReport(Slot);
			}
			return EChecksumResult::Accepted;
		}

		// Whether a player counts: a checkpoint is decided when the hashes of all active players are in. A player
		// nobody plays at the moment, one who left or has not joined yet, is not waited for; all are active at first.
		// Their hashes are still compared when they do arrive.
		//
		// A player who takes a seat in a game in progress starts at the tick of the snapshot they were given, FromTick,
		// and has no hash for the checkpoints before it: those, even if still undecided here, do not wait for them.
		void SetActive(uint16 Player, bool bActive, uint32 FromTick = 0)
		{
			if (Player < PlayerCount && ((Active[Player] != 0) != bActive || (bActive && ActiveFrom[Player] != FromTick / Interval)))
			{
				Active[Player] = bActive ? 1 : 0;
				ActiveFrom[Player] = bActive ? FromTick / Interval : 0;
				Judge();
			}
		}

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
		void Judge()
		{
			while (!bDesync)
			{
				FSlot& Slot = Slots[static_cast<int32>(Next % Window)];
				if (HasMismatch(Slot))
				{
					BuildReport(Slot);
					bDesync = true;
					return;
				}
				if (!IsComplete(Slot))
				{
					return;
				}
				for (uint16 Player = 0; Player < PlayerCount; ++Player)
				{
					Slot.Present[Player] = 0;
				}
				Slot.Count = 0;
				++Next;
			}
		}

		// The hashes of every active player are in, and there is somebody to compare
		[[nodiscard]] bool IsComplete(const FSlot& Slot) const
		{
			bool bAnyActive = false;
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				// Next is the checkpoint being decided
				if (Active[Player] != 0 && ActiveFrom[Player] <= Next)
				{
					bAnyActive = true;
					if (Slot.Present[Player] == 0)
					{
						return false;
					}
				}
			}
			return bAnyActive;
		}

		[[nodiscard]] bool HasMismatch(const FSlot& Slot) const
		{
			bool bAnySeen = false;
			uint64 First = 0;
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				if (Slot.Present[Player] == 0)
				{
					continue;
				}
				if (bAnySeen && Slot.Hashes[Player] != First)
				{
					return true;
				}
				bAnySeen = true;
				First = Slot.Hashes[Player];
			}
			return false;
		}

		void BuildReport(const FSlot& Slot)
		{
			Report.Suspects.Reset();
			Report.TickCount = (Next + 1) * Interval;
			Report.LastVerifiedTick = Next * Interval;
			Report.Present = Slot.Present;
			Report.Hashes = Slot.Hashes;

			// The hash most present players have; with a tie for the most there is no majority to trust
			int32 BestCount = 0;
			uint16 BestPlayer = 0;
			bool bTie = false;
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				if (Slot.Present[Player] == 0)
				{
					continue;
				}
				int32 Same = 0;
				bool bEarlier = false;
				for (uint16 Other = 0; Other < PlayerCount; ++Other)
				{
					if (Slot.Present[Other] != 0 && Slot.Hashes[Other] == Slot.Hashes[Player])
					{
						++Same;
						bEarlier |= Other < Player;
					}
				}
				if (bEarlier)
				{
					continue;
				}
				if (Same > BestCount)
				{
					BestCount = Same;
					BestPlayer = Player;
					bTie = false;
				}
				else if (Same == BestCount)
				{
					bTie = true;
				}
			}
			if (bTie)
			{
				return;
			}
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				if (Slot.Present[Player] != 0 && Slot.Hashes[Player] != Slot.Hashes[BestPlayer])
				{
					Report.Suspects.Add(Player);
				}
			}
		}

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
