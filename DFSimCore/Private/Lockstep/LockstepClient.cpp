// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Lockstep/LockstepClient.h"

namespace DFSim
{
	bool FLockstepClient::QueueCommand(const FCommand& Command)
	{
		if (Pending.Num() - PendingHead >= MaxPendingCommands)
		{
			return false;
		}
		Pending.Add(Command);
		return true;
	}

	uint32 FLockstepClient::Advance(uint64 ElapsedMicros, TArray<TArray<uint8>>& Outgoing)
	{
		if (IsHalted())
		{
			return 0;
		}
		Clock.Advance(ElapsedMicros);

		// The input for a tick is issued as late as the tick that needs it allows: just before a tick that is due runs, and not as soon as the one before it has run. A
		// command queued in between is then in the message of that tick instead of the one after, a whole tick sooner, and the message still leaves InputDelay ticks
		// before the tick it is for.
		uint32 Ran = 0;
		while (!IsHalted() && Clock.GetPending() > 0)
		{
			IssueInputs(Outgoing);
			if (!Queue.IsReady())
			{
				break;
			}
			(void)Clock.Take();
			RunTick(Outgoing);
			++Ran;
		}
		return Ran;
	}

	EReceiveResult FLockstepClient::Receive(uint16 From, const uint8* Data, int32 Size)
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

	void FLockstepClient::IssueInputs(TArray<TArray<uint8>>& Outgoing)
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
			(void)Message.Write(Wire);
			Outgoing.Add(Wire.Bytes);
			++NextIssue;
		}
	}

	void FLockstepClient::RunTick(TArray<TArray<uint8>>& Outgoing)
	{
		TArray<FCommand> Commands;
		(void)Queue.PopTick(Commands);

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
} // namespace DFSim
