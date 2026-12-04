// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Replay/ByteStream.h"

namespace DFSim
{
	// The kinds of lockstep message a transport carries
	enum class EMessageType : uint8
	{
		Input = 1,
		Checksum = 2,
	};

	// The two bytes in front of every lockstep message: the protocol version and the kind of message, so a receiver
	// knows what follows and refuses what it does not speak. Bump ProtocolVersion whenever a message layout changes.
	struct FMessageHeader
	{
		static constexpr uint8 ProtocolVersion = 1;
		static constexpr int32 SerializedSize = 2;

		static void Write(FByteWriter& Out, EMessageType Type)
		{
			Out.WriteU8(ProtocolVersion);
			Out.WriteU8(static_cast<uint8>(Type));
		}

		// Returns false for another protocol version, an unknown message type or too few bytes
		[[nodiscard]] static bool Read(FByteReader& In, EMessageType& OutType)
		{
			const uint8 Version = In.ReadU8();
			const uint8 Type = In.ReadU8();
			if (In.bFailed || Version != ProtocolVersion || (Type != static_cast<uint8>(EMessageType::Input) && Type != static_cast<uint8>(EMessageType::Checksum)))
			{
				return false;
			}
			OutType = static_cast<EMessageType>(Type);
			return true;
		}
	};
} // namespace DFSim
