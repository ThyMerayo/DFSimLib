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
	struct FLateJoinBundle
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

		void Write(FByteWriter& Out) const
		{
			Out.WriteU32(Magic);
			Out.WriteU32(FormatVersion);
			Out.WriteU16(Player);
			Out.WriteU32(NextIssue);

			Out.WriteU32(static_cast<uint32>(Active.Num()));
			for (int32 Index = 0; Index < Active.Num(); ++Index)
			{
				Out.WriteU8(Active[Index]);
			}

			FByteWriter SnapshotBytes;
			Snapshot.Write(SnapshotBytes);
			Out.WriteU32(static_cast<uint32>(SnapshotBytes.Bytes.Num()));
			for (int32 Index = 0; Index < SnapshotBytes.Bytes.Num(); ++Index)
			{
				Out.WriteU8(SnapshotBytes.Bytes[Index]);
			}

			Out.WriteU32(static_cast<uint32>(Messages.Num()));
			for (int32 Index = 0; Index < Messages.Num(); ++Index)
			{
				Out.WriteU16(Messages[Index].From);
				Out.WriteU32(static_cast<uint32>(Messages[Index].Bytes.Num()));
				for (int32 Byte = 0; Byte < Messages[Index].Bytes.Num(); ++Byte)
				{
					Out.WriteU8(Messages[Index].Bytes[Byte]);
				}
			}
		}

		// Returns false, leaving Out untouched, when the bytes are truncated, have trailing data or contradict themselves
		[[nodiscard]] static bool Read(FByteReader& In, FLateJoinBundle& Out)
		{
			FLateJoinBundle Result;
			if (In.ReadU32() != Magic || In.ReadU32() != FormatVersion)
			{
				return false;
			}
			Result.Player = In.ReadU16();
			Result.NextIssue = In.ReadU32();

			const uint32 PlayerCount = In.ReadU32();
			if (In.bFailed || PlayerCount == 0 || PlayerCount > MaxPlayers || PlayerCount > static_cast<uint32>(In.Remaining()) || Result.Player >= PlayerCount)
			{
				return false;
			}
			for (uint32 Index = 0; Index < PlayerCount; ++Index)
			{
				const uint8 Flag = In.ReadU8();
				if (Flag > 1)
				{
					return false;
				}
				Result.Active.Add(Flag);
			}

			const uint32 SnapshotSize = In.ReadU32();
			if (In.bFailed || SnapshotSize > static_cast<uint32>(In.Remaining()))
			{
				return false;
			}
			FByteReader SnapshotReader(In.Data + In.Pos, static_cast<int32>(SnapshotSize));
			if (!FSnapshot::Read(SnapshotReader, Result.Snapshot))
			{
				return false;
			}
			In.Pos += static_cast<int32>(SnapshotSize);

			const uint32 MessageCount = In.ReadU32();
			// Each message takes at least its sender and length
			if (In.bFailed || MessageCount > MaxMessages || static_cast<uint64>(MessageCount) * 6 > static_cast<uint64>(In.Remaining()))
			{
				return false;
			}
			for (uint32 Index = 0; Index < MessageCount; ++Index)
			{
				FMessage Message;
				Message.From = In.ReadU16();
				const uint32 Size = In.ReadU32();
				if (In.bFailed || Size > MaxMessageSize || Size > static_cast<uint32>(In.Remaining()))
				{
					return false;
				}
				Message.Bytes.Reserve(static_cast<int32>(Size));
				for (uint32 Byte = 0; Byte < Size; ++Byte)
				{
					Message.Bytes.Add(In.ReadU8());
				}
				Result.Messages.Add(Message);
			}

			if (In.bFailed || In.Remaining() != 0)
			{
				return false;
			}
			Out = Result;
			return true;
		}

		// Brings a client that was started from this bundle level with the others: who is playing, then the relayed
		// messages as if they had just arrived. Returns false when one of them is refused as damaged, spoofed,
		// contradictory or out of range; repeats and ticks the snapshot already covers are harmless.
		[[nodiscard]] bool Prime(FLockstepClient& Client) const
		{
			for (int32 Index = 0; Index < Active.Num(); ++Index)
			{
				Client.SetPlayerActive(static_cast<uint16>(Index), Active[Index] != 0);
			}
			for (int32 Index = 0; Index < Messages.Num(); ++Index)
			{
				const EReceiveResult Result = Client.Receive(Messages[Index].From, Messages[Index].Bytes.GetData(), Messages[Index].Bytes.Num());
				if (Result != EReceiveResult::Accepted && Result != EReceiveResult::Stale)
				{
					return false;
				}
			}
			return true;
		}
	};
} // namespace DFSim
