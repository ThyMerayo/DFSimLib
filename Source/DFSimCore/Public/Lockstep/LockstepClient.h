// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Lockstep/DesyncDetector.h"
#include "Lockstep/InputMessage.h"
#include "Lockstep/LockstepQueue.h"
#include "Lockstep/MessageHeader.h"
#include "Lockstep/Simulation.h"
#include "Lockstep/TickClock.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"
#include "Replay/ReplayRecorder.h"

namespace DFSim
{
	struct FLockstepConfig
	{
		uint16 PlayerCount = 1;

		// The player this client is; the others are remote
		uint16 LocalPlayer = 0;

		// Ticks between issuing a command and running it; it must cover the network latency in ticks or the game waits
		uint32 InputDelay = 3;

		// Peers compare their state every this many ticks
		uint32 ChecksumInterval = 30;

		uint32 TickRate = 30;

		// The most ticks the game catches up in one go after a hitch; see FTickClock
		uint32 MaxCatchUp = 8;

		// Recorded in the replay, to tell which simulation it belongs to
		uint32 SimVersion = 0;
		uint64 Seed = 0;
	};

	// Where a player who joins a game in progress starts: the tick of the snapshot the simulation was restored from, and
	// the first tick this player has to send input for, which is the one after the last the host sent for the empty seat
	struct FLateJoin
	{
		uint32 Tick = 0;
		uint32 NextIssue = 0;
	};

	enum class EReceiveResult : uint8
	{
		Accepted,
		// Already known or too old to matter: a resend, or a message for a tick that already ran
		Stale,
		// Not a message of this protocol, or damaged
		Malformed,
		// The message names another player than the one it came from
		WrongSender,
		// Different data than what the same player already sent for the same tick: a bug or a cheater
		Conflict,
		// Unknown player, or too far ahead of this client
		Rejected,
	};

	// One peer of a lockstep game, made of the pieces of this module and independent of the engine and the network:
	// the caller feeds it time, local commands and the bytes that arrive, and sends the bytes it produces. Each
	// frame:
	//   Client.QueueCommand(...)                       // whatever the local player did
	//   Client.Advance(ElapsedMicros, Outgoing)        // runs the ticks that are due and ready
	//   send every message of Outgoing to every other peer
	// and call Receive for every message that arrives.
	//
	// It sends one input message per tick, as the queue requires, and a checksum every ChecksumInterval ticks. When
	// the peers' checksums disagree it stops simulating, since going on from a diverged state is pointless, and keeps
	// the state, the replay and the desync report for diagnosis.
	//
	// A player who joins late starts from a snapshot with the second constructor; such a client has no replay from
	// tick zero (the host's is the record of the game), so GetReplay stays empty.
	class FLockstepClient
	{
	public:
		// The simulation must outlive the client and be at tick zero
		FLockstepClient(const FLockstepConfig& InConfig, ISimulation& InSim)
			: Config(InConfig)
			, Sim(InSim)
			, Queue(InConfig.PlayerCount, InConfig.InputDelay)
			// Wide enough to hold the checkpoints of the ticks this client can run ahead of the slowest peer
			, Detector(InConfig.PlayerCount, InConfig.ChecksumInterval, InConfig.InputDelay / (InConfig.ChecksumInterval > 0 ? InConfig.ChecksumInterval : 1) + 64)
			, Recorder(InConfig.SimVersion, InConfig.Seed, InConfig.ChecksumInterval)
			, Clock(InConfig.TickRate, InConfig.MaxCatchUp)
			, NextIssue(InConfig.InputDelay)
		{
		}

		// The simulation must already be restored to Start.Tick
		FLockstepClient(const FLockstepConfig& InConfig, ISimulation& InSim, const FLateJoin& Start)
			: Config(InConfig)
			, Sim(InSim)
			, Queue(InConfig.PlayerCount, InConfig.InputDelay, 128, Start.Tick)
			, Detector(InConfig.PlayerCount, InConfig.ChecksumInterval, InConfig.InputDelay / (InConfig.ChecksumInterval > 0 ? InConfig.ChecksumInterval : 1) + 64, Start.Tick)
			, Recorder(InConfig.SimVersion, InConfig.Seed, InConfig.ChecksumInterval)
			, Clock(InConfig.TickRate, InConfig.MaxCatchUp)
			, NextIssue(Start.NextIssue)
			, bRecording(false)
		{
		}

		// A command the local player issued; it is sent with the next input message and runs InputDelay ticks later.
		// Tick and player are filled in. Returns false, dropping the command, when too many are waiting to be sent.
		[[nodiscard]] bool QueueCommand(const FCommand& Command)
		{
			if (Pending.Num() - PendingHead >= MaxPendingCommands)
			{
				return false;
			}
			Pending.Add(Command);
			return true;
		}

		// Counts the elapsed time and runs as many due ticks as the inputs of all players allow. Appends the messages
		// to send to the other peers to Outgoing and returns how many ticks ran.
		uint32 Advance(uint64 ElapsedMicros, TArray<TArray<uint8>>& Outgoing)
		{
			if (IsHalted())
			{
				return 0;
			}
			Clock.Advance(ElapsedMicros);
			IssueInputs(Outgoing);

			uint32 Ran = 0;
			while (!IsHalted() && Clock.GetPending() > 0 && Queue.IsReady())
			{
				const bool bTaken = Clock.Take();
				(void)bTaken;
				RunTick(Outgoing);
				IssueInputs(Outgoing);
				++Ran;
			}
			return Ran;
		}

		// Processes one message that arrived from a peer. From is who the transport says sent it and must come from
		// the connection itself, never from the message: the queue and the detector believe the player in a message,
		// so a message naming someone else than its sender is refused here.
		[[nodiscard]] EReceiveResult Receive(uint16 From, const uint8* Data, int32 Size)
		{
			FByteReader Reader(Data, Size);
			EMessageType Type = EMessageType::Input;
			if (!FMessageHeader::Read(Reader, Type))
			{
				return EReceiveResult::Malformed;
			}

			if (Type == EMessageType::Checksum)
			{
				FChecksumMessage Message;
				if (!FChecksumMessage::Read(Reader, Message))
				{
					return EReceiveResult::Malformed;
				}
				if (Message.Player != From)
				{
					return EReceiveResult::WrongSender;
				}
				switch (Detector.Submit(Message.Player, Message.TickCount, Message.Hash))
				{
					case EChecksumResult::Accepted:
						return EReceiveResult::Accepted;
					case EChecksumResult::Duplicate:
					case EChecksumResult::Late:
						return EReceiveResult::Stale;
					case EChecksumResult::Conflict:
						return EReceiveResult::Conflict;
					default:
						return EReceiveResult::Rejected;
				}
			}

			FInputMessage Message;
			if (!FInputMessage::Read(Reader, Message))
			{
				return EReceiveResult::Malformed;
			}
			if (Message.Player != From)
			{
				return EReceiveResult::WrongSender;
			}
			switch (Queue.Submit(Message.Player, Message.Tick, Message.Commands.GetData(), Message.Commands.Num()))
			{
				case ESubmitResult::Accepted:
					return EReceiveResult::Accepted;
				case ESubmitResult::Duplicate:
				case ESubmitResult::Late:
					return EReceiveResult::Stale;
				case ESubmitResult::Conflict:
					return EReceiveResult::Conflict;
				default:
					return EReceiveResult::Rejected;
			}
		}

		// The peers' checksums disagreed: no more ticks run
		[[nodiscard]] bool IsHalted() const { return Detector.HasDesync(); }

		// Ticks are due but a peer's input for the next one has not arrived
		[[nodiscard]] bool IsWaitingForInput() const { return Clock.GetPending() > 0 && !Queue.IsReady(); }

		// The number of ticks run so far
		[[nodiscard]] uint32 GetTick() const { return Queue.NextTick(); }

		// The first tick this client has not sent its input for yet
		[[nodiscard]] uint32 GetNextIssue() const { return NextIssue; }

		// Whether nobody plays that player at the moment, so the checksums wait for the others only; see FDesyncDetector
		void SetPlayerActive(uint16 Player, bool bActive, uint32 FromTick = 0) { Detector.SetActive(Player, bActive, FromTick); }

		[[nodiscard]] const FLockstepConfig& GetConfig() const { return Config; }
		[[nodiscard]] const FTickClock& GetClock() const { return Clock; }
		[[nodiscard]] const FDesyncDetector& GetDesyncDetector() const { return Detector; }
		[[nodiscard]] const FReplay& GetReplay() const { return Recorder.GetReplay(); }

	private:
		static constexpr int32 MaxPendingCommands = 4096;

		// Sends the input message of every tick the client has reached and not sent yet: normally one, the very first
		// time the one for tick InputDelay. It takes the commands queued since the last message, as many as fit.
		void IssueInputs(TArray<TArray<uint8>>& Outgoing)
		{
			while (NextIssue <= Queue.ScheduledTick(Queue.NextTick()))
			{
				FInputMessage Message;
				Message.Player = Config.LocalPlayer;
				Message.Tick = NextIssue;
				while (PendingHead < Pending.Num() && Message.Commands.Num() < FInputMessage::MaxCommands)
				{
					Message.Commands.Add(Pending[PendingHead++]);
				}
				if (PendingHead == Pending.Num())
				{
					Pending.Reset();
					PendingHead = 0;
				}

				// The local packet goes straight to the queue; only the other peers need it sent
				(void)Queue.Submit(Message.Player, Message.Tick, Message.Commands.GetData(), Message.Commands.Num());

				FByteWriter Wire;
				FMessageHeader::Write(Wire, EMessageType::Input);
				// Cannot fail: the message was filled up to MaxCommands at most
				const bool bWritten = Message.Write(Wire);
				(void)bWritten;
				Outgoing.Add(Wire.Bytes);
				++NextIssue;
			}
		}

		// Runs the next tick, which must be ready, and when it ends a checksum interval records and sends the checksum
		void RunTick(TArray<TArray<uint8>>& Outgoing)
		{
			TArray<FCommand> Commands;
			const bool bPopped = Queue.PopTick(Commands);
			(void)bPopped;

			Sim.Step(Commands.GetData(), Commands.Num());
			if (bRecording)
			{
				Recorder.RecordTick(Commands.GetData(), Commands.Num());
			}
			const uint32 TickCount = Queue.NextTick();
			if (TickCount % (Config.ChecksumInterval > 0 ? Config.ChecksumInterval : 1) != 0)
			{
				return;
			}

			const uint64 Hash = Sim.Hash();
			if (bRecording)
			{
				Recorder.RecordChecksum(Hash);
			}

			FChecksumMessage Message;
			Message.Player = Config.LocalPlayer;
			Message.TickCount = TickCount;
			Message.Hash = Hash;
			(void)Detector.Submit(Message.Player, Message.TickCount, Message.Hash);

			FByteWriter Wire;
			FMessageHeader::Write(Wire, EMessageType::Checksum);
			Message.Write(Wire);
			Outgoing.Add(Wire.Bytes);
		}

		FLockstepConfig Config;
		ISimulation& Sim;
		FLockstepQueue Queue;
		FDesyncDetector Detector;
		FReplayRecorder Recorder;
		FTickClock Clock;

		// The next tick this client still has to send its own input for
		uint32 NextIssue;

		// Late joiners do not record: they lack the game before their snapshot
		bool bRecording = true;

		// Local commands not sent yet, from PendingHead on
		TArray<FCommand> Pending;
		int32 PendingHead = 0;
	};
} // namespace DFSim
