# Budgets

The first measurement for the plan in [Requirements and scale](requirements.md): what 1,000,000 structures cost in time and memory on a slow core, from a throwaway synthetic benchmark. It is a first estimate to set targets with, not a proof: see "What this does not tell" before relying on a number.

## How it was measured

`Scripts/BudgetBench.cpp` is a standalone program (no Unreal, one thread, `clang++ -O2`) that builds 1,000,000 records of 44 bytes (position, kind, rotation, owner, support, next, generation and a few words of state, which is about what the planned state holds) and times the kinds of work the simulation would do on them. It is not part of the plugin and is not the real design: the belt step is simplified and there is no definitions table, effects or support check. Build and run:

```
clang++ -O2 -std=c++17 Scripts/BudgetBench.cpp -o BudgetBench.exe
BudgetBench.exe [--entities N] [--noise THREADS] [--runs N]
```

No console dev kit was at hand, so three settings on one PC (Core i5-13600KF) stand in for the targets, each the median of 7 runs:

- **P-core**: pinned to one fast core. The comparison point, not a target.
- **E-core**: pinned to one efficiency core. Its speed per clock is in the range of a PS5 or Xbox core, which is a guess, not a measurement.
- **E-core, busy**: the same on a machine whose other cores stream through memory (6 threads, 32 MiB each), to stand in for a console whose cores and GPU share one memory. Pessimistic on purpose.

Ids are either in building order or shuffled (what a world built over hours, with removals, looks like); shuffled costs about 1.5 to 2 times more and is the number to plan with.

## Results (shuffled ids, 1,000,000 structures)

| | P-core | E-core | E-core, busy |
|---|---|---|---|
| Memory: records + spatial index | 46 MiB (48 bytes per structure) | same | same |
| Tick, 10,000 active structures | 0.10 ms | 0.23 ms | 0.25 ms |
| Tick, 100,000 active | 1.1 ms | 2.4 ms | 5.9 ms |
| Tick, 250,000 active | 4.3 ms | 8.3 ms | 15 ms |
| Tick, all 1,000,000 active | 14 ms | 22 ms | 55 ms |
| Hash of all 1,000,000 from scratch | 5.9 ms | 13 ms | 39 ms |
| Incremental hash, 10,000 changed | 0.14 ms | 0.27 ms | 0.29 ms |
| Incremental hash, 100,000 changed | 1.5 ms | 2.8 ms | 14 ms |
| Snapshot: 38 MiB raw, read and rebuild the chunk index | 6 ms | 13 ms | 48 ms |
| Snapshot: validation of a loaded one | 11 ms | 17 ms | 51 ms |
| Incremental hash, all 1,000,000 changed | 19 ms | 34 ms | 140 ms |
| Placement command (overlap test against its chunk) | 2.2 us | 3.8 us | 7.1 us |
| Removal search using its whole 10,000-piece budget | 0.8 ms | 0.9 ms | 2.6 ms |

The active-set rows read 10 to 17 ns per structure on a fast core and about 25 ns on an E-core, and 60 ns when the memory is busy: the work is memory bound, not compute bound.

The hash rows are with a prefetch of the entity eight steps ahead. Without it, 100,000 changed cost 85 ns each on the E-core (8 ms) and 300 ns each when busy (30 ms): the hash of an entity is long enough that the processor stops overlapping the cache misses of the next ones. The real code has to fetch ahead, or hash in a sorted or chunked order, from the start.

## Proposed targets

The tick rate may be as low as 4 a second (decided: it can be low, but a world of 1,000,000 structures must be handled), so the budget is set by the worst case: every one of the 1,000,000 structures doing work.

- **Tick rate 4 a second, 250 ms per tick, and all 1,000,000 structures may be active.** A tick with everything active costs 22 ms on the E-core and 55 ms when the memory is busy, so the work fits in a quarter of the tick even on the busy machine, which leaves the rest for commands, the game and the network. (At 30 a second it did not: a tick is 33 ms, and 8 ms would have allowed 100,000 to 330,000 active.) Rendering interpolates, so the frame rate does not depend on this.
- **A target of 100 ms of simulation per tick on the slowest peer** (40% of the tick); a world that is not full has a large margin. The Switch 2, if it stays, could be two to three times slower than the E-core: that would be 66 ms for the full world on the E-core rows and 100 ms or more busy, which is at the line, so it is the platform that decides whether the margin is enough.
- **Mark the structures that change and hash them once per checkpoint, in id order, with a prefetch and a cached hash per structure** (see "Making the hash cheaper"). The cost is bounded by the number of distinct changed structures, not by the world or by how often they change. With all 1,000,000 changed it adds 16 to 21 ms on the E-core and 41 to 70 ms when busy; slicing it over the ticks of the interval is still available if the busy case needs room. Hashing everything from scratch (6 to 13 ms, 33 to 39 busy) is for loading and for a desync report.
- **Memory: about 50 MiB for the state and its index, 8 MiB more for the cached hashes**, so the 64 MiB snapshot limit in the requirements has room, but a capture that copies everything (38 MiB raw) doubles it, which is the reason for chunked, shared captures. This is far below any target's memory.
- **Commands are cheap, the removal search is the one to bound.** A placement costs a few microseconds, so hundreds per tick are no problem. A removal that uses its whole 10,000-piece budget costs up to 2.6 ms busy, so the number of removal searches per tick has to be capped as well (a few, in command order, the rest refused or deferred; to decide).
- **A snapshot of a full world is about 38 MiB before compression.** Reading it back and validating it takes up to 100 ms, once, while loading, so it is not a budget problem; sending it is (2,400 pieces of 16 KiB), which is why compression and sending the chunks near the camera first matter, and neither is measured here.
- **What a slow tick costs the player.** A command executes `input delay` ticks after it is sent, and with 250 ms ticks that is half a second to three quarters before the world shows it. The placement preview (a ghost drawn from the same validation function) and the interpolation of what moves have to carry the feel; the input delay itself can be one tick. Items on belts move in steps of one tick, so they are drawn interpolated, never stepped.

## Making the hash cheaper

The first pass measured the hash as the update of one structure's share at every change, with a prefetch (the "incremental hash" rows above). The benchmark now compares four ways of keeping the hash up to date over a checkpoint interval, on structures that changed once (R=1) or four times (R=4) in it. Each number is the time the hash adds, on top of the tick's own work (the tick touches the structure whatever the hash does, so its cache miss is not charged to the hash); every variant is checked against a hash from scratch afterwards.

- **L0, at every change:** take the structure's old hash off the sum and put the new one on, as the tick changes it: two hashes per change.
- **L1, marks and a cache:** the tick only marks the structure in a bitset. At the checkpoint the marks are collected in id order and each marked structure is hashed once, with a prefetch, against a cached hash (8 more bytes a structure: about 8 MiB for 1,000,000).
- **L2, block rehash:** no cached hash. A block of 1,024 ids with any mark is hashed whole, from scratch, and replaces its share of the sum.
- **L3, L1 with a cheaper mix:** the hash of a structure with four wide multiplies (a 64 x 64 to 128 bit product folded to 64 bits) instead of eighteen.

Milliseconds added per checkpoint, E-core / E-core with the memory busy (ns per dirty structure in the benchmark's output):

| Dirty structures, how changed | L0 at every change | L1 marks and cache | L2 block rehash | L3 L1 + cheaper mix |
|---|---|---|---|---|
| 1,000,000 scattered, R=1 | 18 / 102 | 17 / 46 | 16 / 42 | 16 / 41 |
| 1,000,000 scattered, R=4 | 69 / 416 | 20 / 70 | 16 / 62 | 21 / 68 |
| 1,000,000 in runs of 64 ids, R=1 | 19 / 25 | 16 / 41 | 14 / 41 | 9 / 36 |
| 1,000,000 in runs of 64 ids, R=4 | 80 / 96 | 16 / 47 | 12 / 39 | 8 / 42 |
| 100,000 scattered, R=4 | 7.1 / 41 | 2.2 / 13 | 14 / 41 | 1.9 / 12 |
| 100,000 in runs of 64 ids, R=4 | 9.8 / 9.7 | 1.6 / 5.1 | 11 / 32 | 0.9 / 4.3 |
| 10,000 scattered, R=4 | 0.95 / 1.1 | 0.25 / 0.27 | 14 / 40 | 0.19 / 0.78 |

Hashing all 1,000,000 from scratch: 12.6 / 38.6 ms with the eighteen-multiply mix, 5.8 / 33.4 ms with the wide one.

What the numbers say:

- **Hashing once per checkpoint is the big win when a structure changes more than once in the interval.** At R=4 with 1,000,000 dirty, L1 is 3.4 times faster than L0 on the E-core (20 against 69 ms) and 5.9 times faster when busy (70 against 416 ms), and the cost no longer grows with the number of changes, only with the number of distinct structures. That is the case that mattered: 416 ms was past the whole tick.
- **It is not a win when each structure changes once.** At R=1, L1 is level with L0 on the E-core (17 against 18 ms for scattered) and slower in two cases (runs of 64 when busy: 41 against 25 ms; 100,000 in runs, busy: 4.3 against 2.2 ms), because the checkpoint reads the structure a second time, cold. L0 is measured with the structure freshly in cache from the tick, which flatters it a little. So the interval length and how often a structure changes in it decide: with staggered updates, long intervals favor L1.
- **The cheaper mix helps when the hash is the limit, not the memory.** From scratch on the E-core it halves the time (12.6 to 5.8 ms) and for clustered dirty structures it halves L1 (16 to 8 ms at 1,000,000 in runs, R=4). Scattered or busy, it changes nothing (20 against 21 ms; 70 against 68 ms), because the time is in the memory, where roughly 40 ms for 1,000,000 structures is a floor on this machine under load. The wide multiply needs a 128-bit product: `unsigned __int128` in clang and gcc, `_umul128` or `UnsignedMultiplyHigh` on MSVC, `umulh` on ARM64; every platform computes the same value, which the cross-compiler check would confirm.
- **Block rehash is for dense dirty sets only.** It matches or beats L1 when most blocks are dirty (12 to 16 ms against 16 to 20 ms at 1,000,000) and saves the 8 MiB cache, but costs 14 to 40 ms for 10,000 scattered changes (55 times L1 on the E-core, 150 times when busy) and about 7 times L1 for 100,000, because every block is touched. Use it per block when a block is mostly dirty and L1 otherwise, if the memory matters.
- **Left over:** this section is single threaded; the next one splits the work over threads.

The targets hold with a margin now: a checkpoint with every one of the 1,000,000 structures changed adds 8 to 21 ms on the E-core and 36 to 70 ms when busy, in one tick, at R=4, against 69 to 80 and 96 to 416 ms before.

## Hashing on several threads

The hash is a sum of independent per-structure hashes with wrapping addition, which is commutative, so the total does not depend on how many threads computed it or how the work was split. The benchmark splits two jobs by id range over 1 to 16 threads of a pool: the workers are created once and sleep between jobs, as an engine's task system has them, so a job only pays for waking them, never for starting threads (a pool that spins would wake a little faster).

- **From scratch:** each thread hashes its range of the 1,000,000 structures.
- **The L1 checkpoint:** each thread collects the marks of its own range of the dirty bitset, hashes those structures with a prefetch against their cached hashes, and the partial sums are added. Only the checkpoint is timed; the tick's touching and marking of each change happens before it, on the tick's thread, and is reported apart.

Every run is checked against the single-threaded hash from scratch (no mismatch in any setting). Milliseconds, 18-multiply mix, median of 7 runs:

| | Threads | 1 | 2 | 4 | 8 | 16 |
|---|---|---|---|---|---|---|
| **All cores** | From scratch | 6.5 | 3.6 | 1.9 | 1.3 | 1.0 |
| | Checkpoint, 1,000,000 scattered, R=4 | 10.3 | 6.1 | 3.7 | 3.3 | 3.1 |
| | Checkpoint, 1,000,000 in runs, R=4 | 10.3 | 6.1 | 3.5 | 2.8 | 3.0 |
| | Checkpoint, 100,000 scattered, R=4 | 1.8 | 1.0 | 0.6 | 0.6 | 0.4 |
| **E-cores, memory busy** | From scratch | 30.4 | 16.0 | 7.2 | | |
| (8 E-cores, 4 memory-streaming threads) | Checkpoint, 1,000,000 scattered, R=4 | 34.5 | 18.3 | 8.8 | | |
| | Checkpoint, 1,000,000 in runs, R=4 | 32.5 | 17.9 | 8.6 | | |
| | Checkpoint, 100,000 scattered, R=4 | 8.9 | 4.5 | 2.4 | | |
| **8 E-cores alone** | From scratch | 12.9 | 10.2 | 3.5 | 3.3 | |
| | Checkpoint, 1,000,000 scattered, R=4 | 19.5 | 11.3 | 12.3 | 13.3 | |
| | Checkpoint, 1,000,000 in runs, R=4 | 18.8 | 18.7 | 11.2 | 13.3 | |
| | Checkpoint, 100,000 scattered, R=4 | 2.6 | 2.4 | 2.6 | 1.0 | |

The tick's own work on the same changes (1,000,000 structures, 4 changes each, 4,000,000 touches) takes 36 ms on all cores, 59 ms on the E-cores and 116 ms when busy; the mark of each change adds 5.0, 5.4 and 21 ms to that (in runs of ids 1.8, 2.0 and 5.1 ms).

What the numbers say:

- **It scales to about 4 threads on all cores and when busy.** From scratch: 3.5 times at 4 threads on all cores, 4.2 times busy; the checkpoint with 1,000,000 changed: 2.8 times on all cores (10.3 to 3.7 ms), 3.9 times busy (34.5 to 8.8 ms). Beyond 4 threads little is gained on all cores (3.1 to 3.3 ms at 8 and 16), because the pass reads and writes the same memory.
- **With a pool, 100,000 dirty structures are worth threading too:** 1.8 to 0.6 ms on all cores, 8.9 to 2.4 ms busy. Below that the pass is under a millisecond and the wake-up of the workers starts to matter.
- **The E-cores alone scale erratically** (the checkpoint with 1,000,000 changed goes 19.5, 11.3, 12.3, 13.3 ms; 2 threads in the from-scratch hash gain only 1.3 times, then 3.7 at 4). The E-cores share cache in clusters and the scheduler's placement of the workers was not controlled, so this setting is not reliable for scaling; the busy setting, which has the same cores, scaled well. What a console does is to be measured on the console.
- **The serial part is as large as the parallel one.** Marking adds 5 ms (all cores) to 21 ms (busy) for 4,000,000 changes, against 3.7 and 8.8 ms for the 4-thread checkpoint. The tick's own touching of the memory (36 to 116 ms) dominates everything: making the records smaller or splitting hot from cold fields reduces that, which more hash threads cannot.
- **Consoles have fewer free cores** than this PC, since the game, the renderer and audio use them, so plan on 2 to 4 hash threads, and measure on the dev kit.

Where it leaves the budget: with a pool, the hash from scratch (loading, desync reports, late join) takes 7 to 30 ms on one thread and 1.9 to 7.2 ms on four, and the checkpoint takes 10 to 35 ms on one thread and 3.7 to 8.8 ms on four with every structure changed four times (12 ms on the erratic E-cores alone). The single-threaded checkpoint already fits the budget; threads are a margin worth taking when a pool exists anyway, and they matter more the busier the machine.

## What the simulation does with it

The factory simulation (`FFactorySimulation`) now hashes this way:

- the sum of a wide-multiply hash of each entity slot, kept with a cached hash per slot and marks for the slots that changed, refreshed once per `Hash()` call;
- `HashFromScratch()` beside it for the tests;
- the counters, the terrain and the head of the free list stay in the FNV-1a hash.

The pieces are in `Hash/IncrementalHash.h`, so a simulation with a world of many structures reuses them. The parallel split is there as `RefreshRange` and is tested, but is not used: at most 1,024 slots are far below the 100,000 changed structures where threads pay, so the factory refreshes on one thread.

### Version history

Each change to what is hashed or saved raised `FFactorySimulation::Version` and made the factory part of `Tools/ReplayTool/golden.txt` new. All six builds of the cross-compiler check agree on every one.

| Version | Change |
|---|---|
| 4 | The changed hash |
| 5 | The move to entities, which kept the hash scheme and changed what is hashed |
| 6 | The definitions table: the content in the hash, the kind in 16 bits, a fifth word per slot |
| 7 | The table of items: items in 16 bits, a chest of stacks, saves naming items by id. 32 more bytes a slot until the component arrays are packed |
| 8 | One machine component for every structure: the stacks and a batch counter in place of the belt item and the furnace state, a miner that holds an ore and hands it on. About 57 bytes a slot |
| 9 | The table of recipes: a machine works a recipe of several inputs and outputs with amounts, and the content hash covers it. The state and the slot are as they were |
| 10 | Choosing a recipe: a recipe per slot in the state, the `SetRecipe` command, recipes with permanent ids that saves name. Two more bytes a slot |

## What this does not tell

- **No console was measured.** An efficiency core on a desktop is not a PS5, an Xbox Series S or a Switch 2, and the memory behavior of a shared-memory console is only imitated. The Switch 2 (ARM, with far less memory bandwidth) may be two to three times slower than the E-core rows; if it stays in scope, the same program has to be built for it and run on a dev kit before the targets are final.
- **The compiler and flags differ.** `clang -O2` here, against Unreal's own build settings and each console's compiler.
- **The simulation is a stand-in.** The real tick has the definitions table, component dispatch, effects, the support rule and conduits; a cost of 25 ns per active structure is a floor for a behavior that reads one neighbor, not for all of them.
- **The snapshot writer is naive** (small appends to a vector), which is why the E-core write took 160 ms; the real writer is chunked. The read, the validation and the 38 MiB are the numbers to use. Compression was not measured at all.
- **The structures are laid out in runs of 64 belts**, spread evenly over the world. A world with dense clusters would have bigger chunks and a slower placement test; the biggest chunk here has 360 structures.
- **One machine, 7 runs**; the busy case in particular varies with whatever else the PC is doing.

Next, a check inside the engine on the real data layout once there is one (step 11 of the order of work), and a run on a dev kit.
