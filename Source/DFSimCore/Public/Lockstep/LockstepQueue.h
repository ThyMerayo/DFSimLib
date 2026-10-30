// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/Command.h"

namespace DFSim
{
	enum class ESubmitResult : uint8
	{
		Accepted,
		// The same input was already stored for that player and tick; nothing changed (a harmless resend)
		Duplicate,
		// Different input was already stored for that player and tick; the first one is kept
		Conflict,
		// The tick already ran
		Late,
		// The tick is further ahead than the queue holds
		TooFar,
		UnknownPlayer,
	};

	// The tick barrier of a lockstep game. Every player sends exactly one input packet per tick, possibly with no
	// commands; a tick runs only when the packets of all players are present, so a missing packet can never be
	// mistaken for "did nothing". Packets may arrive in any order and more than once.
	//
	// A command issued while the simulation is at tick T is scheduled for ScheduledTick(T) = T + InputDelay, which
	// gives the network InputDelay ticks to deliver it. The first InputDelay ticks have no input from anyone, so
	// they start out as complete, empty ticks.
	//
	// The commands of a tick come out ordered by player and, within a player, in the order they were submitted, never
	// by arrival order, so every peer feeds its simulation the same sequence. The queue stamps the tick and the
	// player into the commands it stores; the transport only has to say who sent the packet and for which tick.
	class FLockstepQueue
	{
	public:
		// Window is how many ticks ahead of the next one the queue accepts input for, which bounds its memory.
		// InitialTick is the tick the simulation is at when the queue starts: zero for a new game, the tick of the
		// snapshot for a player who joins late, who gets the packets from that tick on from the host.
		FLockstepQueue(uint16 InPlayerCount, uint32 InInputDelay, uint32 InWindow = 128, uint32 InitialTick = 0)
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

		// The tick the simulation runs next
		[[nodiscard]] uint32 NextTick() const { return Next; }

		[[nodiscard]] uint32 GetInputDelay() const { return InputDelay; }

		// The tick a command issued while the simulation is at CurrentTick executes on
		[[nodiscard]] uint32 ScheduledTick(uint32 CurrentTick) const { return CurrentTick + InputDelay; }

		// Stores the packet of one player for one tick; Commands may be null when Count is zero
		[[nodiscard]] ESubmitResult Submit(uint16 Player, uint32 Tick, const FCommand* Commands, int32 Count)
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

		// Whether the packet is stored or its tick already ran; false means it is still missing
		[[nodiscard]] bool HasInput(uint16 Player, uint32 Tick) const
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

		// Whether the packets of every player for the next tick are present
		[[nodiscard]] bool IsReady() const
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

		// When the next tick is ready, replaces OutCommands with its commands in execution order and moves on to the
		// following tick. Returns false, leaving OutCommands empty, when a packet is still missing.
		[[nodiscard]] bool PopTick(TArray<FCommand>& OutCommands)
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

	private:
		struct FSlot
		{
			bool bReceived = false;
			TArray<FCommand> Commands;
		};

		[[nodiscard]] static FCommand Stamped(const FCommand& Command, uint16 Player, uint32 Tick)
		{
			FCommand Result = Command;
			Result.Tick = Tick;
			Result.Player = Player;
			return Result;
		}

		[[nodiscard]] static bool Matches(const FSlot& Slot, uint16 Player, uint32 Tick, const FCommand* Commands, int32 Count)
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

		// The ring slot of a tick inside the window; two accepted ticks never share one
		[[nodiscard]] int32 SlotIndex(uint16 Player, uint32 Tick) const { return static_cast<int32>((Tick % Window) * PlayerCount + Player); }

		uint16 PlayerCount;
		uint32 InputDelay;
		uint32 Window;
		uint32 Next = 0;
		TArray<FSlot> Slots;
	};
} // namespace DFSim
