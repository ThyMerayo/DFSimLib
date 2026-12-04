// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Lockstep/InputMessage.h"
#include "Lockstep/LockstepQueue.h"
#include "Lockstep/MessageHeader.h"
#include "Replay/ByteStream.h"
#include "Testing/LockstepSession.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_MESSAGE_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests
{
	FInputMessage MakeMessage(uint16 Player, uint32 Tick, int32 CommandCount)
	{
		FInputMessage Message;
		Message.Player = Player;
		Message.Tick = Tick;
		for (int32 Index = 0; Index < CommandCount; ++Index)
		{
			FCommand Command;
			Command.Player = Player;
			Command.Tick = Tick;
			Command.Type = static_cast<uint16>(Index + 1);
			for (int32 Arg = 0; Arg < 4; ++Arg)
			{
				Command.Args[Arg] = Index * 100 + Arg - 50;
			}
			Message.Commands.Add(Command);
		}
		return Message;
	}

	TArray<uint8> Encode(const FInputMessage& Message)
	{
		FByteWriter Writer;
		if (!Message.Write(Writer))
		{
			Writer.Bytes.Reset();
		}
		return Writer.Bytes;
	}

	bool Decode(const TArray<uint8>& Bytes, FInputMessage& Out)
	{
		FByteReader Reader(Bytes);
		return FInputMessage::Read(Reader, Out);
	}
} // namespace DFSim::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimMessageHeaderTest, "DFSim.Core.Message.Header", DFSIM_MESSAGE_TEST_FLAGS)

bool FDFSimMessageHeaderTest::RunTest(const FString& Parameters)
{
	DFSim::FByteWriter Writer;
	DFSim::FMessageHeader::Write(Writer, DFSim::EMessageType::Checksum);
	TestEqual(TEXT("Size"), Writer.Bytes.Num(), DFSim::FMessageHeader::SerializedSize);
	TestEqual(TEXT("Protocol version byte"), int32(Writer.Bytes[0]), 1);
	TestEqual(TEXT("Type byte"), int32(Writer.Bytes[1]), 2);

	DFSim::FByteReader Reader(Writer.Bytes);
	DFSim::EMessageType Type = DFSim::EMessageType::Input;
	TestTrue(TEXT("Reads back"), DFSim::FMessageHeader::Read(Reader, Type));
	TestTrue(TEXT("The type"), Type == DFSim::EMessageType::Checksum);

	// Another protocol version, an unknown type or too few bytes are refused, and leave the type alone
	const uint8 WrongVersion[] = { 2, 1 };
	const uint8 UnknownType[] = { 1, 3 };
	const uint8 ZeroType[] = { 1, 0 };
	const uint8 OneByte[] = { 1 };
	DFSim::EMessageType Untouched = DFSim::EMessageType::Input;
	DFSim::FByteReader A(WrongVersion, 2);
	DFSim::FByteReader B(UnknownType, 2);
	DFSim::FByteReader C(ZeroType, 2);
	DFSim::FByteReader D(OneByte, 1);
	TestFalse(TEXT("Wrong version"), DFSim::FMessageHeader::Read(A, Untouched));
	TestFalse(TEXT("Unknown type"), DFSim::FMessageHeader::Read(B, Untouched));
	TestFalse(TEXT("Type zero"), DFSim::FMessageHeader::Read(C, Untouched));
	TestFalse(TEXT("Too few bytes"), DFSim::FMessageHeader::Read(D, Untouched));
	TestTrue(TEXT("Output untouched"), Untouched == DFSim::EMessageType::Input);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInputMessageBytesTest, "DFSim.Core.Message.InputBytes", DFSIM_MESSAGE_TEST_FLAGS)

bool FDFSimInputMessageBytesTest::RunTest(const FString& Parameters)
{
	DFSim::FInputMessage Message;
	Message.Player = 0x0102;
	Message.Tick = 0x03040506;
	DFSim::FCommand First;
	First.Type = 0x0708;
	First.Args[0] = 1;
	First.Args[1] = -1;
	First.Args[2] = 0x7fffffff;
	First.Args[3] = static_cast<int32>(0x80000000u);
	Message.Commands.Add(First);

	const TArray<uint8> Bytes = DFSim::Tests::Encode(Message);

	// Little endian, field by field; the player and tick are written once, not for every command
	const uint8 Expected[] = {
		0x02, 0x01,				// player
		0x06, 0x05, 0x04, 0x03, // tick
		0x01, 0x00,				// command count
		0x08, 0x07,				// type
		0x01, 0x00, 0x00, 0x00, // args[0] = 1
		0xff, 0xff, 0xff, 0xff, // args[1] = -1
		0xff, 0xff, 0xff, 0x7f, // args[2] = INT32_MAX
		0x00, 0x00, 0x00, 0x80, // args[3] = INT32_MIN
	};
	TestEqual(TEXT("Size"), Bytes.Num(), int32(UE_ARRAY_COUNT(Expected)));
	TestEqual(TEXT("Size from the constants"), Bytes.Num(), DFSim::FInputMessage::HeaderSize + DFSim::FInputMessage::CommandSize);
	for (int32 Index = 0; Index < Bytes.Num() && Index < int32(UE_ARRAY_COUNT(Expected)); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Byte %d"), Index), int32(Bytes[Index]), int32(Expected[Index]));
	}

	// The commands come back stamped with the player and tick of the message, ready for the queue
	DFSim::FInputMessage Loaded;
	TestTrue(TEXT("Reads back"), DFSim::Tests::Decode(Bytes, Loaded));
	TestEqual(TEXT("Player"), int32(Loaded.Player), 0x0102);
	TestEqual(TEXT("Tick"), Loaded.Tick, 0x03040506u);
	TestEqual(TEXT("Command count"), Loaded.Commands.Num(), 1);
	if (Loaded.Commands.Num() == 1)
	{
		const DFSim::FCommand& Command = Loaded.Commands[0];
		TestEqual(TEXT("Command player"), int32(Command.Player), 0x0102);
		TestEqual(TEXT("Command tick"), Command.Tick, 0x03040506u);
		TestEqual(TEXT("Command type"), int32(Command.Type), 0x0708);
		TestEqual(TEXT("Arg 0"), Command.Args[0], 1);
		TestEqual(TEXT("Arg 1"), Command.Args[1], -1);
		TestEqual(TEXT("Arg 2"), Command.Args[2], 0x7fffffff);
		TestEqual(TEXT("Arg 3"), Command.Args[3], static_cast<int32>(0x80000000u));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInputMessageRoundTripTest, "DFSim.Core.Message.InputRoundTrip", DFSIM_MESSAGE_TEST_FLAGS)

bool FDFSimInputMessageRoundTripTest::RunTest(const FString& Parameters)
{
	// From an empty message, which still says "this player did nothing", up to the most a message may carry
	const int32 Counts[] = { 0, 1, 2, 17, DFSim::FInputMessage::MaxCommands };
	for (const int32 Count : Counts)
	{
		const DFSim::FInputMessage Original = DFSim::Tests::MakeMessage(5, 1234, Count);
		const TArray<uint8> Bytes = DFSim::Tests::Encode(Original);
		TestEqual(*FString::Printf(TEXT("Size with %d commands"), Count), Bytes.Num(), DFSim::FInputMessage::HeaderSize + Count * DFSim::FInputMessage::CommandSize);

		DFSim::FInputMessage Loaded;
		TestTrue(*FString::Printf(TEXT("Reads back with %d commands"), Count), DFSim::Tests::Decode(Bytes, Loaded));
		TestEqual(*FString::Printf(TEXT("Command count with %d commands"), Count), Loaded.Commands.Num(), Count);
		bool bSame = Loaded.Player == Original.Player && Loaded.Tick == Original.Tick && Loaded.Commands.Num() == Original.Commands.Num();
		for (int32 Index = 0; bSame && Index < Count; ++Index)
		{
			bSame = Loaded.Commands[Index] == Original.Commands[Index];
		}
		TestTrue(*FString::Printf(TEXT("Same message with %d commands"), Count), bSame);
	}

	// One command too many is refused when writing, and nothing is written
	DFSim::FByteWriter Writer;
	TestFalse(TEXT("Too many commands"), DFSim::Tests::MakeMessage(0, 0, DFSim::FInputMessage::MaxCommands + 1).Write(Writer));
	TestEqual(TEXT("Nothing written"), Writer.Bytes.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInputMessageRejectsTest, "DFSim.Core.Message.InputRejects", DFSIM_MESSAGE_TEST_FLAGS)

bool FDFSimInputMessageRejectsTest::RunTest(const FString& Parameters)
{
	const TArray<uint8> Good = DFSim::Tests::Encode(DFSim::Tests::MakeMessage(1, 50, 3));
	DFSim::FInputMessage Untouched = DFSim::Tests::MakeMessage(9, 9, 0);
	const DFSim::FInputMessage Reference = Untouched;

	// Every truncation, including the empty buffer
	int32 Accepted = 0;
	for (int32 Length = 0; Length < Good.Num(); ++Length)
	{
		DFSim::FByteReader Reader(Good.GetData(), Length);
		Accepted += DFSim::FInputMessage::Read(Reader, Untouched) ? 1 : 0;
	}
	TestEqual(TEXT("No truncated message is accepted"), Accepted, 0);

	// A byte too many
	TArray<uint8> Padded = Good;
	Padded.Add(0);
	TestFalse(TEXT("Trailing byte"), DFSim::Tests::Decode(Padded, Untouched));

	// A count that disagrees with the bytes: more or fewer commands than announced
	TArray<uint8> Announces4 = Good;
	Announces4[6] = 4;
	TestFalse(TEXT("Announces one command more than present"), DFSim::Tests::Decode(Announces4, Untouched));
	TArray<uint8> Announces2 = Good;
	Announces2[6] = 2;
	TestFalse(TEXT("Announces one command fewer than present"), DFSim::Tests::Decode(Announces2, Untouched));

	// A count far beyond what any message may carry, and beyond the bytes there are
	TArray<uint8> Huge = Good;
	Huge[6] = 0xff;
	Huge[7] = 0xff;
	TestFalse(TEXT("Announces 65535 commands"), DFSim::Tests::Decode(Huge, Untouched));

	// More than MaxCommands, even with the bytes to back it up
	TArray<uint8> TooMany;
	DFSim::FByteWriter Writer;
	Writer.WriteU16(0);
	Writer.WriteU32(0);
	Writer.WriteU16(static_cast<uint16>(DFSim::FInputMessage::MaxCommands + 1));
	for (int32 Index = 0; Index < (DFSim::FInputMessage::MaxCommands + 1) * DFSim::FInputMessage::CommandSize; ++Index)
	{
		Writer.WriteU8(0);
	}
	TestFalse(TEXT("More commands than a message may carry"), DFSim::Tests::Decode(Writer.Bytes, Untouched));

	TestTrue(TEXT("Rejected messages leave the output alone"), Untouched.Player == Reference.Player && Untouched.Tick == Reference.Tick && Untouched.Commands.Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimInputMessageQueueTest, "DFSim.Core.Message.InputToQueue", DFSIM_MESSAGE_TEST_FLAGS)

bool FDFSimInputMessageQueueTest::RunTest(const FString& Parameters)
{
	// What a receiver does: parse the bytes, hand the message to the queue, run the tick
	DFSim::FLockstepQueue Queue(2, 0);
	const DFSim::FInputMessage Sent = DFSim::Tests::MakeMessage(1, 0, 2);
	const DFSim::FInputMessage Empty = DFSim::Tests::MakeMessage(0, 0, 0);

	for (const DFSim::FInputMessage& Message : { Sent, Empty })
	{
		DFSim::FInputMessage Received;
		TestTrue(TEXT("Parsed"), DFSim::Tests::Decode(DFSim::Tests::Encode(Message), Received));
		TestTrue(TEXT("Accepted"), Queue.Submit(Received.Player, Received.Tick, Received.Commands.GetData(), Received.Commands.Num()) == DFSim::ESubmitResult::Accepted);
	}

	TArray<DFSim::FCommand> Commands;
	TestTrue(TEXT("Tick runs"), Queue.PopTick(Commands));
	TestEqual(TEXT("The commands that were sent"), Commands.Num(), 2);
	for (int32 Index = 0; Index < Commands.Num() && Index < 2; ++Index)
	{
		TestTrue(*FString::Printf(TEXT("Command %d survived the wire"), Index), Commands[Index] == Sent.Commands[Index]);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
