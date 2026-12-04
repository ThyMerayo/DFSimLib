# Determinism, tests and replays

How `DFSimCore` and `DFSimFactory` are kept deterministic, how that is checked, and the replay format everything else builds on. Back to the [README](../README.md).

## Rules for `DFSimCore` and `DFSimFactory`

- Integers and `FFixed` (Q16.16) only. No `float`, `double`, libm or `FMath`.
- No `TMap`/`TSet`, `GetTypeHash`, wall-clock time or engine RNG.
- Fixed-width types only (`int32`, `uint64`), never `long` or `size_t`.
- Hash and serialize field by field, never struct memory.

`python Scripts/CheckSimPurity.py` enforces most of this on both modules and exits 1 with the offences. Any module that holds simulation rules for a game joins its list.

## Hashing a state

A simulation's `Hash()` is a counters hash (`FStateHasher`, FNV-1a over fields added by hand) together with, for a world made of many items, the wrapping sum of a hash of each item. A sum does not depend on the order the items are visited in or on how the work is split, which is what makes the rest possible. `Hash/IncrementalHash.h` has the pieces, from the measurements in [Budgets](budgets.md):

- **`FoldedMultiply`**: a 64 x 64 to 128 bit product folded to 64 bits by xor of its halves, four of which mix a whole record where a byte-wise hash needs a multiply per byte. It uses `unsigned __int128` where there is one, `_umul128` or `__umulh` on MSVC, and a portable fallback; the test compares all of them with the portable one, and the cross-compiler check builds with MSVC, clang-cl and clang++.
- **`FIncrementalHash`**: caches the hash of each item and marks the items that changed in a bitset. A refresh visits the marked items in index order, hashes each once, with a prefetch of the next ones, and moves the sum by the difference from the cached hash. The cost follows the number of distinct items that changed since the last refresh, not the size of the world or how often they changed. `Grow` adds items at the end, marked, for a world whose items are appended (the factory's slots). The caller marks an item whenever it may have changed. A missed mark leaves a stale cached hash, so a desync in that item would go undetected. To catch this, a simulation has a test that its `Hash()` equals one made from scratch (`HashFromScratch`) after every tick.
- **Splitting the refresh.** `RefreshRange(FirstWord, EndWord, ...)` refreshes a range of the bitset and returns the change to the sum without adding it, touching only its own words, so ranges can run on different threads (the simulation module itself starts none) and the deltas be added with `Apply`; the test checks that any split, in any order, gives the same sum. Nothing uses it yet: the budget measurements say it pays above about 100,000 changed items, and the factory has 1,024 tiles.

## Tests

Automation tests live in each module's `Private/Tests`, `DFSimCore` under the `DFSim.Core` filter and `DFSimFactory` under `DFSim.Factory`, and use golden values from the reference implementations, so a platform that diverges fails.

## Replays and cross-platform checks

### Replays

A replay (`Replay/Replay.h`) is the seed, the pack ids of the mods the game was recorded with (none for the base game), the commands of every tick and a state checksum every N ticks, in an explicit little-endian, versioned byte format (version 2: version 1 had no pack list, and is refused).

- `RunReplay` feeds it to any simulation that provides `Step(const FCommand*, int32)` and `Hash()`.
- `Testing/ToySim.h` is a placeholder simulation that exercises the same machinery until the real one exists. Changing its rules changes every golden checksum.

### Cross-compiler comparison

`python Scripts/CompareReplayChecksums.py` builds `Tools/ReplayTool` together with the sources of `DFSimCore` and `DFSimFactory` (their `Private` folders, tests and engine module files left out) outside Unreal with every compiler it finds (MSVC, clang-cl, clang++, g++, at several optimization levels). It records seeded games and plays lockstep games with each, and requires:

- byte-identical output from every build;
- output equal to `Tools/ReplayTool/golden.txt`;
- that each build verifies a replay saved by the first one.

Outside Unreal the simulation sees `Tools/ReplayTool/Stub` in place of Core: a `CoreMinimal.h` with the fixed-width types, `check`, `MoveTemp`, a small `TArray` and views of it, and an `Algo/Sort.h`. It stands in for no more than the simulation uses, so a change that takes something new from Core has to add it there, or the script stops building: run it with any change to either module. `DFSim.Factory.Golden` records the first factory game of `golden.txt` inside the engine and requires the same checksums, which ties the stand-in to Core.

Run it on every platform you ship on. `--update-golden` rewrites the golden file, only for an intentional change to the simulation rules.
