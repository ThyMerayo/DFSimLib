// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Lockstep/LockstepQueue.h"

namespace DFSim
{
	FLockstepQueue::FLockstepQueue(uint16 InPlayerCount, uint32 InInputDelay, uint32 InWindow, uint32 InitialTick)
		: PlayerCount(InPlayerCount)
		, InputDelay(InInputDelay)
		, Window(InWindow > InInputDelay ? InWindow : InInputDelay + 1)
	{
		const uint32 SlotCount = Window * PlayerCount;
		Slots.Reserve(static_cast<int32>(SlotCount));
		for (uint32 Index = 0; Index < SlotCount; ++Index)
		{
			Slots.Add(FSlot());
		}
		Next = InitialTick;
		for (uint32 Tick = InitialTick; Tick < InputDelay; ++Tick)
		{
			for (uint16 Player = 0; Player < PlayerCount; ++Player)
			{
				Slots[SlotIndex(Player, Tick)].bReceived = true;
			}
		}
	}

	ESubmitResult FLockstepQueue::Submit(uint16 Player, uint32 Tick, const FCommand* Commands, int32 Count)
	{
		if (Player >= PlayerCount)
		{
			return ESubmitResult::UnknownPlayer;
		}
		if (Tick < Next)
		{
			return ESubmitResult::Late;
		}
		if (Tick - Next >= Window)
		{
			return ESubmitResult::TooFar;
		}

		FSlot& Slot = Slots[SlotIndex(Player, Tick)];
		if (Slot.bReceived)
		{
			return Matches(Slot, Player, Tick, Commands, Count) ? ESubmitResult::Duplicate : ESubmitResult::Conflict;
		}
		Slot.Commands.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Slot.Commands.Add(Stamped(Commands[Index], Player, Tick));
		}
		Slot.bReceived = true;
		return ESubmitResult::Accepted;
	}

	bool FLockstepQueue::HasInput(uint16 Player, uint32 Tick) const
	{
		if (Player >= PlayerCount)
		{
			return false;
		}
		if (Tick < Next)
		{
			return true;
		}
		return Tick - Next < Window && Slots[SlotIndex(Player, Tick)].bReceived;
	}

	bool FLockstepQueue::IsReady() const
	{
		for (uint16 Player = 0; Player < PlayerCount; ++Player)
		{
			if (!Slots[SlotIndex(Player, Next)].bReceived)
			{
				return false;
			}
		}
		return true;
	}

	bool FLockstepQueue::PopTick(TArray<FCommand>& OutCommands)
	{
		OutCommands.Reset();
		if (!IsReady())
		{
			return false;
		}
		for (uint16 Player = 0; Player < PlayerCount; ++Player)
		{
			FSlot& Slot = Slots[SlotIndex(Player, Next)];
			for (int32 Index = 0; Index < Slot.Commands.Num(); ++Index)
			{
				OutCommands.Add(Slot.Commands[Index]);
			}
			Slot.Commands.Reset();
			Slot.bReceived = false;
		}
		++Next;
		return true;
	}

	FCommand FLockstepQueue::Stamped(const FCommand& Command, uint16 Player, uint32 Tick)
	{
		FCommand Result = Command;
		Result.Tick = Tick;
		Result.Player = Player;
		return Result;
	}

	bool FLockstepQueue::Matches(const FSlot& Slot, uint16 Player, uint32 Tick, const FCommand* Commands, int32 Count)
	{
		if (Slot.Commands.Num() != Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (!(Slot.Commands[Index] == Stamped(Commands[Index], Player, Tick)))
			{
				return false;
			}
		}
		return true;
	}
} // namespace DFSim
