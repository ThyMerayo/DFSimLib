// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Lockstep/DesyncDetector.h"

namespace DFSim
{
	void FChecksumMessage::Write(FByteWriter& Out) const
	{
		Out.WriteU16(Player);
		Out.WriteU32(TickCount);
		Out.WriteU64(Hash);
	}

	bool FChecksumMessage::Read(FByteReader& In, FChecksumMessage& Out)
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

	FDesyncDetector::FDesyncDetector(uint16 InPlayerCount, uint32 InChecksumInterval, uint32 InWindow, uint32 StartTick)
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

	EChecksumResult FDesyncDetector::Submit(uint16 Player, uint32 TickCount, uint64 Hash)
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

	void FDesyncDetector::SetActive(uint16 Player, bool bActive, uint32 FromTick)
	{
		if (Player < PlayerCount && ((Active[Player] != 0) != bActive || (bActive && ActiveFrom[Player] != FromTick / Interval)))
		{
			Active[Player] = bActive ? 1 : 0;
			ActiveFrom[Player] = bActive ? FromTick / Interval : 0;
			Judge();
		}
	}

	void FDesyncDetector::Judge()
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

	bool FDesyncDetector::IsComplete(const FSlot& Slot) const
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

	bool FDesyncDetector::HasMismatch(const FSlot& Slot) const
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

	void FDesyncDetector::BuildReport(const FSlot& Slot)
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
} // namespace DFSim
