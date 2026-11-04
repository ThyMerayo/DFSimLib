# The factory simulation

The game itself: the world, the rules of building and the flow of items. It is an ordinary `ISimulation`, so it runs on the [lockstep layer](lockstep.md) and is covered by [snapshots](snapshots.md) and the [cross-compiler checks](determinism.md). Back to the [README](../README.md).

## Contents

- [Overview](#overview)
- [The world and its commands](#the-world-and-its-commands)
- [How a tick runs](#how-a-tick-runs)
- [Content](#content)
- [Entities](#entities)
- [Hash, save and load](#hash-save-and-load)
- [Running it](#running-it)
- [Tests](#tests)

## Overview

`FFactorySimulation` (`Factory/FactorySimulation.h`) is built up in steps. So far it is the world, the rules of building and the flow of items from miners along belts into chests and furnaces, and the furnace that turns ore into plates. More machines and recipes come next.

What a structure is and does comes from data, not code: a table of items, a table of recipes and a table of kinds, each kind being a *machine* (stacks that take items in, recipes it can work, items handed on). The simulation never asks which kind a structure is.

## The world and its commands

- **Grid.** `Width` by `Height` cells, addressed by column and row, all integers, so there is nothing to round.
- **Terrain.** One value per cell: whether there is ore under it. It is laid out from the seed as a few diamond-shaped deposits and never changes.
- **Structures.** Everything that stands on the grid is an entity (see [Entities](#entities)): a belt, miner, furnace or chest, with the way it faces and the player who built it.
- **Commands.** `EFactoryCommand` has three: `Place` (X, Y, kind, direction), `Remove` (X, Y) and `SetRecipe` (X, Y, recipe). They run in the order the lockstep layer agreed on, and every tick advances the clock, with commands or without.

A command is refused, leaving the world as it was, when it:

- is off the map;
- names a kind the content does not have, or a direction that does not exist;
- lands on a taken tile;
- puts a structure that needs ore where there is none;
- takes down, or sets the recipe of, an empty tile;
- names a recipe the machine on the tile cannot work;
- is unknown.

The result is an `EFactoryResult`, and `Step` counts the refusals in the state, so a peer that refuses differently diverges at the next checkpoint.

## How a tick runs

A tick carries out the commands, then runs two systems, each going through the slots in order and doing what the machine of a structure's kind says: **hand on**, then **work**.

**Handing on.** Every `HandOnInterval` ticks a machine hands one item to the structure it faces, if that takes it. In the base content the belt does so every 4 ticks, the furnace (its plates) every 4, and the miner as soon as it has an ore.

- A *relay* is a machine that hands on what it takes in, such as the belt. It is judged as the move begins, so a full line does not shift as one: only the head leaves and the gap travels back.
- Where several machines face one free relay, the one in the lowest slot goes first. That is the one built first unless slots were reused (see [Entities](#entities)), not the one that stands furthest up or left.
- Any other machine takes an item at once.

**Taking items in.** A machine only takes an item it is meant to take.

- A machine with a recipe has a stack for each input of the recipe and puts the item into its own, if that has room. The furnace takes ore only, up to 4.
- Any other machine puts an item into the first of its input stacks that holds that item and has room, or else the first empty one. The belt takes any item, one at a time; the chest takes anything.

**Working.** A machine with a recipe starts a batch when every input stack holds the amount the recipe takes and every output stack has room for the amount it makes. The batch takes its inputs at once, and the outputs appear `Ticks` ticks later, all together.

- The furnace makes one plate from one ore in 32 ticks and holds up to 4 plates. With nowhere to send them it fills up and stops, and the belts behind it back up.
- The miner makes an ore out of nothing in 16 ticks and holds one.
- A chest has 8 stacks, each of one item and holding up to the stack size of that item (100 in the base content). It is full when none can take the item.

Every number above is a parameter of the content, not of the code.

**Counting.** The simulation counts, by role and not by kind:

- `GetMined`: what machines with no input made;
- `GetDelivered`: what machines that only keep what they take took in;
- `GetProduced`: what machines that work on an input made.

A batch counts every item it makes, so one that makes two plates and an ore adds three.

Nothing is created or lost on the way except by taking a structure down. `Inject` puts an item on a belt without a command, for tests and tools only.

## Content

What a kind of structure is comes from the content, `FContent` in `Factory/FactoryContent.h`. The simulation is given it when it is made (`FFactorySimulation(Seed, Content)`; the default is `FContent::MakeBase()`, the four kinds above). It follows the design in [Structure definitions](structure-definitions.md).

### Items and kinds

- **Table of items.** Each row has a permanent id and a stack size, the most of that item one stack of a machine holds. The base content gives every item the same (100); the field is per item so that it can differ.
- **Table of kinds.** Each row has a permanent id (never reused or renumbered), whether it can only be placed on ore, and the row of the table of machines it is.
- **Runtime indices.** An item, a kind or a recipe is held at runtime by its position in the table counting from 1 (0 is none), in 16 bits. That is what the state, the parameters and the `Place` and `SetRecipe` commands hold; saves name items, kinds and recipes by id.
- **Names for the base content.** `EItem` and `EBuilding` only name the base content's indices for the view, the bot and the tests. The simulation never refers to them.

### Recipes

A recipe says what a batch of work turns into what (`FRecipe`, a row of the table of recipes):

| Field | Meaning |
|---|---|
| `Ticks` | How long a batch takes, at least 2 |
| `Inputs`, `NumInputs` | Up to 4 lines of an item and an amount (`FRecipeItem`) that a batch takes out of the machine. None: it makes its outputs out of nothing |
| `Outputs`, `NumOutputs` | One to 4 lines of an item and an amount that a batch puts into it |

The items within `Inputs`, and within `Outputs`, are all different and every amount is at least 1. A recipe has a permanent id, never reused or renumbered and not zero, and a runtime index, its position in the table counting from 1 (0 is none); saves name it by id and the state and the `SetRecipe` command hold the index.

The base content has two: mining (nothing into an ore, 16 ticks) and smelting (an ore into a plate, 32 ticks).

### Machines

One component describes what every structure does (`FMachineParams`): it takes items in, may work a recipe, and hands items on. It has stacks, the input ones first and then the output ones, each holding one kind of item at a time up to a limit (0 means the stack size of the item; any limit is capped by it).

| Field | Meaning |
|---|---|
| `InputSlots`, `InputLimit` | Input stacks that take items in, and the limit of each |
| `OutputSlots`, `OutputLimit` | Output stacks that hold what it makes, and the limit of each |
| `FirstRecipe`, `NumRecipes` | The recipes it can work: that many rows of the table of recipes from that one on, the first being the one a new structure works. None: -1 and 0 |
| `HandOnInterval` | Every this many ticks (0: never) it hands one item on, from its output stacks, or from its input stacks when it has no output ones |

Without a recipe a machine has input stacks only, and any item goes into any of them. With recipes, its stacks are the lines of the one it works: input stack *i* holds only the *i*-th input and output stack *j* only the *j*-th output. It has as many stacks of each side as the recipe with the most lines has (`InputSlots` and `OutputSlots`), a recipe with fewer lines leaves the last ones empty and unused, and each limit is at least the amount of every line on its side, in every recipe.

**Choosing the recipe.** Which of its recipes a structure works is part of its state (a recipe index per slot, saved by id and hashed). A new structure works the first of its machine's. The `SetRecipe` command changes it to another the machine can work: what the machine held and the batch it was on are lost, since its stacks are the lines of the recipe it had, and the items are not counted anywhere. Telling it the recipe it already works does nothing. Taking the structure down clears the recipe with the rest of the slot. The base content has no machine with a choice yet; the tests run a foundry that has two.

The base content is four rows of that table:

| Kind | As a machine |
|---|---|
| Belt | One input stack of one, any item, hands on |
| Miner | One output stack of one, works the mining recipe, hands on |
| Furnace | An input stack of ore and an output stack of plates, works the smelting recipe |
| Chest | Eight input stacks, nothing else |

There is no other component and no rule about which kinds go together: new structures are new numbers. The placement rule (needs ore) is a flag of the kind, not of the machine.

### Validation

`Validate` is what a loader of a table runs, and what the tests run on made-up tables. It checks that:

- ids of items, kinds and recipes are not zero and ascend, and no stack size is zero;
- every kind has a machine that exists, and every machine holds something and only has limits for stacks that exist;
- a recipe takes at least two ticks, makes something, has at most 4 lines on each side, and each line names an item that exists, once, with an amount of at least 1;
- the recipes of a machine exist, and the machine has exactly as many input and output stacks as the recipe with the most lines has on that side, each able to hold the amount of every line of every recipe, so that a batch can always start and finish;
- a machine with no recipe has no output stacks.

A table that passes cannot make the simulation read outside an array or wait for ever. The simulation trusts it and does not check again.

### Immutable, passed in, hashed

- The content has no writer once made, is copied into the simulation and not kept in a global, and no pointer into it is stored in state.
- Its hash goes into the hash of the simulation and into its saves. Two peers with different content disagree at the first checkpoint, and a save made with other content is refused.
- A save names each kind and each item by its permanent id and not by its index. `Load` maps it back, refusing an id the content does not have.

### Types

The integers the state and the tables are made of are named for what they hold in `Factory/FactoryTypes.h`:

| Alias | Holds |
|---|---|
| `ItemId`, `KindId` | permanent ids |
| `ItemIndex`, `KindIndex` | runtime indices, from 1 |
| `ItemCount` | how many in a stack |
| `ParamRow` | a row of a component's parameters |
| `EntitySlot`, `GridCell`, `PlayerIndex` | a slot, a cell, a player |

They are plain aliases, so the compiler does not tell them apart, but the code says what a number is and the width of one thing is changed in one place.

### Not built yet

- packs and mods, the editor asset and the bake;
- boxes, ports and sockets;
- a way to choose a recipe in the view, recipe sets that are a table of their own (a machine takes a run of rows of the table of recipes now, so one recipe in two sets is two rows), and giving back what a machine held when its recipe changes;
- a stack size that differs between items in the base content;
- tombstones and migrations;
- exchanging the hash of the content when a session connects.

## Entities

Every structure is an entity, in the layout the [requirements](requirements.md) describe, on the grid for now.

- **Slots.** The entities live in dense arrays indexed by slot. A header per slot holds the generation, the cell, the next free slot, the kind (16 bits), the owner and the facing (20 bytes). The state of its machine is in arrays of its own, indexed by the same slot: its stacks and how far along its batch is.
- **Size.** About 57 bytes a slot with the links, and 8 more for the hash cache. 32 of them are stacks: every slot reserves as many as the machine with most has (8, the chest's, in the base content), 4 bytes each, whether it is a chest or not. That is what fixed arrays cost once a machine has many stacks, and it is the case for packing them so that only the structures that have many pay for them. That change is still to do.
- **Ids.** `FEntityId` is a slot and the generation the slot had when the structure was placed. Taking a structure down moves the generation on, so an id kept past that is refused by `IsAlive` and cannot reach what is built in the slot next. `FindAt(X, Y)` gives the id of what stands on a cell. Commands still name a cell, as the view sends them; commands that name an id come with the interact commands.
- **Free slots.** Taking a structure down puts its slot at the head of a list of free slots, threaded through the headers, and the next `Place` takes the head, so a slot is reused most recently freed first; with none free it appends one. Slots are never given back, so there are never more than there are cells. The head and the links are saved and hashed, so every peer, and a peer that loaded a snapshot, gives the same slot to the same building.
- **Links.** What a structure faces, the slot ahead of it, is worked out when a structure is placed or taken down (for it and for the four cells around), not each tick. A tick follows the links and looks nothing up on the grid. Links and the grid that says which slot stands on each cell are derived from the headers: neither is saved or hashed, and both are rebuilt when a save is loaded.
- **Order.** Every system goes through the slots in order, which is what decides ties, so `FindAt` and the grid never decide anything.
- **Reading it.** `GetTile(X, Y)` puts the terrain and what stands there together into an `FTile`, a copy made for the view and for tests; the simulation does not keep tiles.

## Hash, save and load

### Hash

The hash of the world is the counters, the hash of the content, the terrain, the head of the free list and the sum of a hash of each slot. Free slots count too, since their generation and place on the free list are state.

- It is kept up to date as slots change: every write to a slot marks it, and `Hash()` hashes the marked slots only, growing the cache when a slot is appended (see [Hashing a state](determinism.md#hashing-a-state)).
- The terrain is hashed once, when the world is made or loaded.
- `HashFromScratch()` computes the same value over every slot. The test `DFSim.Core.Factory.Hash` checks the two after every tick of random games, of a line that smelts and delivers, of a loaded save and of an injected item. A new write to a slot that does not mark it fails that test.
- The hash cache lives in a mutable member, so two calls to `Hash()` must not overlap on different threads.

### Save and load

Everything is saved, hashed and snapshotted: the counters, the hash of the content, the free list head, the terrain and every slot, each kind, item and recipe by its permanent id. One state has one byte sequence. When the layout, the rules or the format change, `FFactorySimulation::Version` goes up.

`Load` rejects a state that could not have been saved:

- **Content:** made with other content, kinds, items or recipes the content does not have.
- **Slots:** a miner on bare ground, an unknown direction, a free slot with an owner, a facing or anything in it, two structures on a cell, a cell off the map, more slots than cells.
- **Stacks:** a stack over its limit, a stack of no item with some in it or of an item with none, an input stack of an item the recipe does not take, an output stack of an item it does not make, a stack beyond the lines of the recipe or that a machine does not have.
- **Work:** a batch in a machine that does no work, or past its length; a recipe on a machine that has none, none on one that has, or one the machine cannot work.
- **Free list:** one that loops, runs off the slots, holds a taken slot or leaves a free one out.

## Running it

- **`ReplayTool factory`** records a random game of building and removing, aimed past the edges and at taken tiles on purpose so that refusals are part of it. It snapshots the world partway, restores the bytes into another simulation and checks the rest of the game against the full run. Its output is in `golden.txt` and compared across the six builds.
- **On the lockstep layer.** The factory runs like any `ISimulation`: build `FFactorySimulation` from the session seed in the factory function and queue `FCommand`s of type `EFactoryCommand`. The lockstep layer stamps who sent each command, so a building's owner is the player who asked.
- **Smoke test.** `Scripts/RunListenServerSmoke.py --factory` plays it over two real processes. Both players keep building a miner, belt, furnace, belt and chest line; whoever's command comes first in the agreed order wins and the other's is refused, alike on both. Both must end with the same checksums, five buildings and ore mined, produced and stored. With `--late` the client joins the running factory through a snapshot.

## Tests

- `DFSim.Runtime.Factory.Game`: three players build the line in turns through the loopback network, one duplicate is refused alike by all, the hashes agree and the owners are the players who asked.
- `DFSim.Core.Factory.World`: the seeded terrain.
- `Rules`: every result of building and removing.
- `Flow`: a line from miner to chest tick by tick, a backed-up line, a full line, two belts into one, a full chest.
- `Furnace`: ore to plate to chest tick by tick, plates refused, a furnace that fills up, a miner feeding one directly.
- `Content`: the base content, every way a table or a machine is refused, and the hash of a table.
- `ContentRun`: content other than the base running, with items that stack to different sizes: a belt that moves every tick, chests of one and two stacks, a stack that holds one kind only, a belt that holds several items, a miner on another interval, a machine of plates into ore, a mill of several inputs and outputs, a foundry that is told which of two recipes to work (what it takes, what it drops, what is refused), kinds that are not there refused, and saves that name kinds, items and recipes by id and are refused by other content.
- `Entities`: slots given out in order, ids that die with their structure, the freed slot reused last freed first and the free list surviving a save, links found whichever of two structures was built first and after a target is taken down and put back.
- `Save`: play in two halves through a snapshot, and every way `Load` refuses, the slots and the free list included.
