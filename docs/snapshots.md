# Snapshots

Saving and restoring a simulation's whole state, which late join and replays from the middle of a game rely on. Back to the [README](../README.md).

## Saving and loading state

A simulation can write its whole state and read it back: `ISimulation::Save`, `Load`, `GetTick` and `Hash` (`Lockstep/Simulation.h`).

- The state includes the random number generators, so a simulation restored from a snapshot goes on exactly as the original would.
- `Load` never trusts its bytes: truncated or impossible state is refused and leaves the simulation as it was.

## The snapshot format

`FSnapshot` (`Snapshot/Snapshot.h`) wraps those bytes with the simulation version, the tick, the hash the simulation had and the pack ids of the mods its content comes from (`ISimulation::GetContentPacks`; none for a simulation with no mods), which a loader needs to find before it can make a simulation to load the state into, and which `Restore` checks against the simulation, and the id of its world (`ISimulation::GetWorldId`: the terrain's hash, 0 for the seed's), checked the same way. The format is explicit little-endian like the [replay's](determinism.md#replays-and-cross-platform-checks): `DFSN`, versioned, with a strict `Read` that checks the state size against the bytes left and a limit before anything is allocated.

- `Capture(Sim, SimVersion)` takes one.
- `Restore(FreshSim, SimVersion)` loads it into a fresh simulation and checks that it is the captured state, the same tick and the same hash, so a state that loads but differs, on whatever platform, is caught.
- A simulation that failed to restore must be discarded.

## Replaying from a snapshot

`RunReplay` takes a start and an end tick, so a replay can be played from a snapshot: its first checksum is `Replay.Checksums[StartTick / ChecksumInterval]`.

`ReplayTool snapshot` records a game, snapshots the simulation partway, restores the bytes into another simulation and checks that the rest of the game gives the checksums of the full run. Its output, snapshot bytes and hash included, is in `golden.txt` and compared across compilers.

## Coverage

The toy simulation and the factory simulation implement all of it, and both have the same tests: a snapshot taken anywhere must restore to the same hash and play on identically.
