# DFSimLib

The deterministic simulation of [DFSim](https://github.com/ThyMerayo/DFSim), a lockstep factory game for Unreal Engine: the lockstep layer and the factory rules, with integers only and nothing from the engine framework.

It is used as a git submodule of DFSim, at `Source/DFSimLib`, where Unreal builds its two modules with the rest of the plugin. Outside Unreal it builds with the stand-in for Core in `Tools/ReplayTool/Stub`.

| Folder | Contents |
|---|---|
| `DFSimCore` | Lockstep, replays, snapshots, hashing, random numbers and fixed-point numbers. Automation tests in `Private/Tests` (`DFSim.Core`) |
| `DFSimFactory` | The factory game's simulation. Automation tests in `Private/Tests` (`DFSim.Factory`) |
| `Tools/ReplayTool` | The standalone program that records and replays games, and `golden.txt` |
| `Scripts` | The checks, and a synthetic benchmark |

## Checks

Run both before committing:

```
python Scripts/CheckSimPurity.py
python Scripts/CompareReplayChecksums.py
```

The first rejects what can diverge between platforms. The second builds the simulation outside Unreal with every compiler it finds and compares what they compute. The automation tests run in Unreal, from a project that has DFSim.

## Documents

| Document | About |
|---|---|
| [Determinism](docs/determinism.md) | The rules, the toolkit, replays and the cross-compiler comparison |
| [Lockstep](docs/lockstep.md) | The tick barrier, the client, messages and desync detection |
| [Snapshots](docs/snapshots.md) | Saved state and late join |
| [Factory simulation](docs/factory-simulation.md) | The game's rules |
| [Budgets](docs/budgets.md) | What 1,000,000 structures cost, from the synthetic benchmark |

Requirements, the roadmap and everything about Unreal are in [DFSim](https://github.com/ThyMerayo/DFSim/tree/main/docs).
