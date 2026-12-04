// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Snapshot/LateJoinBundle.h"

namespace DFSim
{
	void FLateJoinBundle::Write(FByteWriter& Out) const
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

	bool FLateJoinBundle::Read(FByteReader& In, FLateJoinBundle& Out)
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

	bool FLateJoinBundle::Prime(FLockstepClient& Client) const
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
} // namespace DFSim
