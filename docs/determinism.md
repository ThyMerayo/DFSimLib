# Determinism, tests and replays

How `DFSimCore` is kept deterministic, how that is checked, and the replay format everything else builds on. Back to the [README](../README.md).

## Rules for `DFSimCore`

- Integers and `FFixed` (Q16.16) only. No `float`, `double`, libm or `FMath`.
- No `TMap`/`TSet`, `GetTypeHash`, wall-clock time or engine RNG.
- Fixed-width types only (`int32`, `uint64`), never `long` or `size_t`.
- Hash and serialize field by field, never struct memory.

`python Scripts/CheckSimPurity.py` enforces most of this and exits 1 with the offences.

## Tests

Automation tests live in `Source/DFSimCore/Private/Tests` under the `DFSim.Core` filter and use golden values from the reference implementations, so a platform that diverges fails.

## Replays and cross-platform checks

A replay (`Replay/Replay.h`) is the seed, the commands of every tick and a state checksum every N ticks, in an explicit little-endian, versioned byte format. `RunReplay` feeds it to any simulation that provides `Step(const FCommand*, int32)` and `Hash()`. `Testing/ToySim.h` is a placeholder simulation that exercises the same machinery until the real one exists; changing its rules changes every golden checksum.

`python Scripts/CompareReplayChecksums.py` builds `Tools/ReplayTool` outside Unreal with every compiler it finds (MSVC, clang-cl, clang++, g++, at several optimization levels), records seeded games and plays lockstep games with each and requires byte-identical output, equal to `Tools/ReplayTool/golden.txt`. It also has each build verify a replay saved by the first one. Run it on every platform you ship on; `--update-golden` rewrites the golden file, only for an intentional change to the simulation rules.
