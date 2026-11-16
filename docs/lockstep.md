# The lockstep layer

The pieces that let several peers run the same simulation tick by tick: the input queue, desync detection, the wire formats and the client that ties them together, with its Unreal subsystem. Back to the [README](../README.md).

## Contents

- [Lockstep queue](#lockstep-queue)
- [Desync detection](#desync-detection)
- [Wire messages](#wire-messages)
- [Lockstep client and Unreal subsystem](#lockstep-client-and-unreal-subsystem)

## Lockstep queue

`Lockstep/LockstepQueue.h` is the tick barrier, a plain data structure with no transport attached.

- **One packet per player per tick.** Every player sends exactly one packet per tick, possibly with no commands, so a missing packet is never mistaken for "did nothing".
- **A tick runs only when all packets are present.** `Submit` stores a packet, rejecting late, too-far-ahead, unknown-player, duplicate and conflicting ones. `PopTick` returns the next tick's commands ordered by player and then by submission order, never by arrival order.
- **Input delay.** A command issued at tick T is scheduled for `T + InputDelay`. The first `InputDelay` ticks start out empty so nobody stalls at the start.
- **Stamping.** The queue stamps the tick and player into the commands it stores, so the transport only reports who sent a packet and for which tick.

Around it:

- `Replay/ReplayRecorder.h` turns the ticks the queue pops into an `FReplay`.
- `Testing/LockstepSession.h` plays a whole game between several clients, each with its own queue, simulation and recorder, over a simulated network where packets overtake each other.
- `ReplayTool lockstep` runs that standalone, so the cross-compiler comparison covers the queue too.

## Desync detection

Every `ChecksumInterval` ticks each peer broadcasts an `FChecksumMessage` (player, tick count, hash; little-endian, `Lockstep/DesyncDetector.h`) and feeds every one it has, its own included, to an `FDesyncDetector`.

- **Judged in order.** Checkpoints are judged in order, so the report always names the earliest disagreement however the messages arrived.
- **The report.** `TickCount` is the first checkpoint that differs and `LastVerifiedTick` the last one that agreed, so the divergence is in between. `VerifiedTick` is how far every peer is known to agree.
- **When it decides.** A checkpoint is decided when all hashes are in, or as soon as two differ. The report is then refined as the remaining hashes arrive.
- **Suspects.** `Suspects` lists the players that differ from a strict majority (empty with two peers or an even split).
- **What it does not do.** The detector does not stop anything: halting, showing the report and saving the replay is up to the caller.
- **Memory.** A fixed window of checkpoints.

`ReplayTool lockstep ... <faultClient> <faultTick>` breaks one client's simulation on purpose and checks that every client finds the same desync, so the comparison covers the detector on every compiler.

## Wire messages

What peers send is fixed byte by byte, little-endian, so every platform and compiler reads what any other wrote. Every message starts with an `FMessageHeader` (`Lockstep/MessageHeader.h`): one byte of protocol version and one of message type. A receiver refuses another version or an unknown type, and the version is bumped whenever a layout changes.

Two messages exist:

- **`FInputMessage`** (`Lockstep/InputMessage.h`): player, tick and command count, then each command's type and four arguments, 18 bytes per command.
  - The player and tick are written once, and the parsed commands are stamped with them, ready for `FLockstepQueue::Submit`.
  - A message may carry at most 256 commands.
  - An empty message is valid and still counts: it says the player did nothing.
- **`FChecksumMessage`** (`Lockstep/DesyncDetector.h`): player, tick count and hash.

`Read` is strict: truncated bytes, trailing bytes, a count that disagrees with the bytes there are, or more commands than allowed are refused, and the count is checked before anything is allocated. The transport has to make sure the player in a message is the player it really came from, because the queue and the detector believe it.

The lockstep session harness sends all its traffic as these bytes and parses them on arrival, and `ReplayTool lockstep` prints how many bytes crossed the wire and their hash, so the formats are covered by the cross-compiler comparison.

## Lockstep client and Unreal subsystem

### The client

`FLockstepClient` (`Lockstep/LockstepClient.h`) is one peer of a game, built from the pieces above and independent of the engine and the network.

Each frame the caller:

1. queues the local player's commands;
2. calls `Advance(ElapsedMicros, Outgoing)` and sends every message in `Outgoing` to every other peer;
3. passes each message that arrives to `Receive(From, Bytes)`.

The client sends one input message per tick and a checksum every `ChecksumInterval` ticks, runs the ticks the inputs of all players allow, and records the replay. When the checksums disagree it stops simulating and keeps the state, the replay and the report. `Receive` takes the sender from the connection, never from the message, and refuses a message that names another player (`WrongSender`), so the caveat of the wire format is enforced there.

**When the input is issued.** The input of a tick is issued just before the tick that needs it runs (`FLockstepClient::Advance`: for each tick that is due, issue what is owed, check the barrier, run), and not as soon as the tick before it has run. A command queued between two ticks is then in the message of `InputDelay` ticks past the next tick to run, a whole tick sooner than when it had to wait for the message after (the message still leaves `InputDelay` ticks before the tick it is for, less the time to the next tick, so a game with a very short delay on a slow network stalls sooner and wants a longer one). Between ticks nothing is issued. `DFSim.Core.Client.Issue` checks the tick a command lands on, for delays of 0, 1 and 3.

### The clock

Real time only decides when a tick runs. `FTickClock` (`Lockstep/TickClock.h`) turns elapsed microseconds into ticks with integers: 60 ticks per second is exactly 60, with no drift for rates that do not divide a second. It keeps at most `MaxCatchUp` ticks pending and drops the rest of the time, so a hitch or a wait for a slow peer never turns into a burst of ticks.

### The Unreal subsystem

`UDFSimSubsystem` (`DFSimRuntime`) is the world subsystem around the client.

- The game calls `StartSession` with the config, its `ISimulation` and an `IDFSimTransport`, then `QueueCommand` for its player.
- The subsystem advances the session every frame (`AdvanceSession` does the same from a custom loop or a test), sends what the client produces through the transport and fires `OnDesync` once with the report.
- The transport must be reliable, may reorder and duplicate, and calls `ReceiveMessage(From, Bytes)` with the player taken from its connection.
- `FDFSimLoopbackNetwork` connects several subsystems inside one process for tests and local experiments.

### Tests

- `DFSim.Core.Client.*`: clock, peers over a reordering network, waiting for a stalled peer, desync, message refusals.
- `DFSim.Runtime.Subsystem.*`: sessions over the loopback network, desync notification.
