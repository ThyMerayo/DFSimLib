# The factory simulation

The game itself: the world, the rules of building and the flow of items. It is an ordinary `ISimulation`, so it runs on the [lockstep layer](lockstep.md) and is covered by [snapshots](snapshots.md) and the [cross-compiler checks](determinism.md). Back to the [README](../README.md).

## Contents

- [Overview](#overview)
- [The world and its commands](#the-world-and-its-commands)
- [How a tick runs](#how-a-tick-runs)
- [Content](#content)
- [Units and cells](#units-and-cells)
- [The chunk index](#the-chunk-index)
- [Boxes and ports](#boxes-and-ports)
- [Levels and surfaces](#levels-and-surfaces)
- [Terrain](#terrain)
- [Entities](#entities)
- [Hash, save and load](#hash-save-and-load)
- [Running it](#running-it)
- [Tests](#tests)

## Overview

`FFactorySimulation` (`Factory/FactorySimulation.h`) is built up in steps. So far it is the world, the rules of building and the flow of items from miners along belts into chests and furnaces, the furnace that turns ore into plates and the assembler that turns ore and plates into gears. More machines and recipes come next.

What a structure is and does comes from data, not code: a table of items, a table of recipes and a table of kinds, each kind being a *machine* (stacks that take items in, a recipe it works, items handed on). The simulation never asks which kind a structure is.

## The world and its commands

- **Grid.** `Width` by `Height` cells, addressed by column and row, all integers, so there is nothing to round.
- **Terrain.** Baked data, `FTerrain` (see [Terrain](#terrain)): a height for every lattice point, the kind of ground of every cell and its resource (ore). A world made from a seed takes the generated terrain the prototype always had (flat, buildable, a few diamond-shaped deposits); a world can also be made on a given terrain.
- **Structures.** Everything that stands on the grid is an entity (see [Entities](#entities)): a belt, miner, furnace, assembler or chest, with the way it faces and the player who built it. Each fills a box of whole cells (see [Boxes](#boxes-and-ports)), one cell for every kind of the base content.
- **Commands.** `EFactoryCommand` has two: `Place` (X, Y, kind, direction; X and Y are the lowest column and row of the structure's box) and `Remove` (X, Y; any cell of the structure takes all of it down). They run in the order the lockstep layer agreed on, and every tick advances the clock, with commands or without.

A command is refused, leaving the world as it was, when it:

- is off the map, the box of the structure included (not only its corner);
- names a kind the content does not have, or a direction that does not exist;
- lands on a cell that is taken (any cell of its box);
- puts a structure that needs ore where there is not ore under every cell of its box;
- takes down an empty tile;
- is unknown.

The result is an `EFactoryResult`, and `Step` counts the refusals in the state, so a peer that refuses differently diverges at the next checkpoint.

## How a tick runs

A tick carries out the commands, then runs two systems, each going through the slots in order and doing what the machine of a structure's kind says: **hand on**, then **work**.

**Handing on.** Every `HandOnInterval` ticks a machine hands one item to the structure it faces, if that takes it. In the base content the belt does so every 4 ticks, the furnace (its plates) and the assembler (its gears) every 4, and the miner as soon as it has an ore.

- A *relay* is a machine that hands on what it takes in, such as the belt. It is judged as the move begins, so a full line does not shift as one: only the head leaves and the gap travels back.
- Where several machines face one free relay, the one in the lowest slot goes first. That is the one built first unless slots were reused (see [Entities](#entities)), not the one that stands furthest up or left.
- Any other machine takes an item at once.

**Taking items in.** A machine only takes an item it is meant to take.

- A machine with a recipe has a stack for each input of the recipe and puts the item into its own, if that has room. The furnace takes ore only, up to 4; the assembler takes ore into its first stack and plates into its second, up to 4 of each.
- Any other machine puts an item into the first of its input stacks that holds that item and has room, or else the first empty one. The belt takes any item, one at a time; the chest takes anything.

**Working.** A machine with a recipe starts a batch when every input stack holds the amount the recipe takes and every output stack has room for the amount it makes. The batch takes its inputs at once, and the outputs appear `Ticks` ticks later, all together.

- The furnace makes one plate from one ore in 32 ticks and holds up to 4 plates. With nowhere to send them it fills up and stops, and the belts behind it back up.
- The assembler makes one gear from one ore and two plates in 48 ticks and holds up to 4 gears. It waits until both stacks have what the recipe takes, so a line of ore alone, or of plates alone, makes nothing; it takes from any belt that faces it, so ore and plates come on two belts from two sides.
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

What a kind of structure is comes from the content, `FContent` in `Factory/FactoryContent.h`. The simulation is given it when it is made (`FFactorySimulation(Seed, Content)`; the default is `FContent::MakeBase()`, the built-in base content, which the game itself gets from its [Data Assets](https://github.com/ThyMerayo/DFSim/blob/main/docs/content-assets.md) instead and which is its oracle in tests). It follows the design in [Structure definitions](https://github.com/ThyMerayo/DFSim/blob/main/docs/structure-definitions.md).

### Items and kinds

- **Table of items.** Each row has a permanent id (a pack id and a number in the pack) and a stack size, the most of that item one stack of a machine holds. The base content gives every item the same (100); the field is per item so that it can differ.
- **Table of kinds.** Each row has a permanent id (a pack id and a number in the pack; never reused or renumbered), whether it can only be placed on ore, the row of the table of machines it is, its box: how many cells wide, deep and tall it is facing east, and its ports (see [Boxes and ports](#boxes-and-ports)).
- **Runtime indices.** An item or kind is held at runtime by its position in the table counting from 1 (0 is none), in 16 bits. The table is sorted by (pack, number), so the base game (pack 0) comes first. That is what the state, the parameters and a `Place` command hold; saves name items and kinds by id.
- **Names for the base content.** `EItem` and `EBuilding` only name the base content's indices for the view, the bot and the tests. The simulation never refers to them.

### Recipes

A recipe says what a batch of work turns into what (`FRecipe`, a row of the table of recipes):

| Field | Meaning |
|---|---|
| `Ticks` | How long a batch takes, at least 2 |
| `Inputs`, `NumInputs` | Up to 4 lines of an item and an amount (`FRecipeItem`) that a batch takes out of the machine. None: it makes its outputs out of nothing |
| `Outputs`, `NumOutputs` | One to 4 lines of an item and an amount that a batch puts into it |

The items within `Inputs`, and within `Outputs`, are all different and every amount is at least 1. A recipe is found by its row: nothing but a machine refers to it, and saves do not name it, so it has no id yet. A kind works one recipe for good: its look and its number of inputs and outputs go with it, so nothing in the game changes it.

The base content has three: mining (nothing into an ore, 16 ticks), smelting (an ore into a plate, 32 ticks) and assembling (an ore and two plates into a gear, 48 ticks).

### Machines

One component describes what every structure does (`FMachineParams`): it takes items in, may work a recipe, and hands items on. It has stacks, the input ones first and then the output ones, each holding one kind of item at a time up to a limit (0 means the stack size of the item; any limit is capped by it).

| Field | Meaning |
|---|---|
| `InputSlots`, `InputLimit` | Input stacks that take items in, and the limit of each |
| `OutputSlots`, `OutputLimit` | Output stacks that hold what it makes, and the limit of each |
| `Recipe` | The row of the recipe it works, or -1 for none |
| `HandOnInterval` | Every this many ticks (0: never) it hands one item on, from its output stacks, or from its input stacks when it has no output ones |

Without a recipe a machine has input stacks only, and any item goes into any of them. With one, its stacks are the lines of the recipe: input stack *i* holds only the *i*-th input and output stack *j* only the *j*-th output, so `InputSlots` and `OutputSlots` equal the number of lines, and each limit is at least the amount of every line on its side.

The base content is six rows of that table:

| Kind | As a machine |
|---|---|
| Belt | One input stack of one, any item, hands on |
| Miner | One output stack of one, works the mining recipe, hands on |
| Furnace | An input stack of ore and an output stack of plates, works the smelting recipe |
| Assembler | An input stack of ore, one of plates and an output stack of gears, works the assembling recipe |
| Chest | Eight input stacks, nothing else |
| Floor | One input stack of one, hands nothing on: it is there for its surface, a box of 3 by 3 cells and a level that others are built on |

There is no other component and no rule about which kinds go together: new structures are new numbers. The placement rule (needs ore) is a flag of the kind, not of the machine.

### Validation

`Validate` is what a loader of a table runs, and what the tests run on made-up tables. It checks that:

- ids of items and kinds are not zero and ascend, and no stack size is zero;
- every kind has a machine that exists, and every machine holds something and only has limits for stacks that exist;
- a recipe takes at least two ticks, makes something, has at most 4 lines on each side, and each line names an item that exists, once, with an amount of at least 1;
- the recipe of a machine exists, and the machine has exactly as many input and output stacks as the recipe has lines, each able to hold the amount of its line, so that a batch can always start and finish;
- a machine with no recipe has no output stacks;
- the box of a kind is at least a cell on each axis and at most `CellsPerChunk` wide and deep and `MaxBoxHeight` tall (`BadSize`);
- every port of a kind is in the box, on the face of it that it points out of, of a type that exists, not a repeat of another, and at most one hands on (`BadPort`).

A table that passes cannot make the simulation read outside an array or wait for ever. The simulation trusts it and does not check again.

### Immutable, passed in, hashed

- The content has no writer once made, is copied into the simulation and not kept in a global, and no pointer into it is stored in state.
- Its hash goes into the hash of the simulation and into its saves. Two peers with different content disagree at the first checkpoint, and a save made with other content is refused.
- A save lists the mods it was made with (see [Saves and replays](https://github.com/ThyMerayo/DFSim/blob/main/docs/content-assets.md#saves-and-replays)) and names each kind and each item by its permanent id and not by its index: the position of its pack among the packs of the content (`FContent::Packs`, one byte) and its number (two bytes). `Load` maps it back, refusing a pack position or an id the content does not have.

### Types

The integers the state and the tables are made of are named for what they hold in `Factory/FactoryTypes.h`:

| Alias | Holds |
|---|---|
| `PackId` | the id of a pack of content: 0 for the base game, a random 64-bit number for a mod |
| `ItemId`, `KindId` | permanent ids: the number in a pack |
| `ItemIndex`, `KindIndex` | runtime indices, from 1 |
| `ItemCount` | how many in a stack |
| `ParamRow` | a row of a component's parameters |
| `EntitySlot`, `GridCell`, `PlayerIndex` | a slot, a cell, a player |

They are plain aliases, so the compiler does not tell them apart, but the code says what a number is and the width of one thing is changed in one place.

### Not built yet

- the bake (the editor assets, the pack ids, compiling several packs, a [sample mod](https://github.com/ThyMerayo/DFSim/blob/main/docs/content-assets.md#the-sample-mod) and [loading mods in a session](https://github.com/ThyMerayo/DFSim/blob/main/docs/content-assets.md#mods-in-a-session) are built);
- sockets, ports of other types than items, and more than one output port;
- vertical conveyors and tubes, which need up and down ports to meet something (see [Hanging conduits and inclines](#hanging-conduits-and-inclines));
- a stack size that differs between items in the base content;
- tombstones and migrations;
- exchanging the hash of the content when a session connects.

## Units and cells

`FactoryUnits.h` is how the simulation measures space for the world it is growing into ([Requirements](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#units-and-coordinates)): a grid of 1 m cells in all three axes, a height being a level of 1 m, and every position and size a whole number of cells. The simulation uses the boxes of this and the [chunk index](#the-chunk-index); it still has its fixed 32 x 32 grid of `GridCell`s, at level 0.

- **Constants.** `WorldSide` (4096 cells, the proposed side), `MaxLevels` (1000, the build height) and `CellsPerChunk` (16, proposed), with `ChunksPerSide` from them. They are the proposals of the requirements, kept in one place until the open questions are settled.
- **Types.** `FCell` is a column, a row and a level, each held in 16 bits; `FCellBox` is a corner (the lowest cell of each axis) and a width, a depth and a height in cells, each at least 1; `FChunkRange` is the inclusive range of chunks a box touches.
- **Rounding down.** `FloorDiv` and `FloorMod` round down for a positive divisor, where C++ rounds toward zero and would put cell -1 in chunk 0. `ChunkOf` and `CellInChunk` are made from them, and every place that needs a floor uses these.
- **Boxes.** `IsInWorld` (every size at least 1, the corner at or above zero, the far side within the world and the build height), `Contains`, `Overlaps` (an overlap is a shared cell; boxes touching face to face do not overlap) and `ChunksTouched` (at most four for a box up to a chunk wide and deep). They compare integer ranges, so nothing is rounded.
- **64 bits.** `Footprint`, `Volume` and `DistanceSquared` are worked out in 64 bits.
- **Tests.** `DFSim.Factory.Units.Floor` (around zero, at the chunk borders, the lowest `int32`, quotient and remainder putting the value back together) and `DFSim.Factory.Units.Box` (the world's edges on every axis, cells in a box, overlaps including touching and standing on top, the chunks touched at the borders, and the 64-bit sizes at their largest).

## The chunk index

`FChunkIndex` (`FactoryChunks.h`) is where the structures of the larger world are found by place ([Requirements](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#the-world)). The simulation keeps one, and what stands on a cell, whether a box is free and which structure a click lands on are asked of it (see [Boxes](#boxes-and-ports)).

- **Dense chunks.** A dense array of `ChunksPerSide` x `ChunksPerSide` chunks (256 x 256, each `CellsPerChunk` = 16 cells on a side), each a list of entries: a slot and its whole box (16 bytes), so a query reads the box without looking the structure up. A dense array is simpler and more predictable than a hash table, and 65,536 empty lists are affordable.
- **Listed once for each chunk it touches.** A box is at most one chunk wide and deep and at most `MaxBoxHeight` (32, proposed) tall, so it touches at most four chunks and is listed in each; `Add` refuses anything bigger, a box not wholly in the world, a negative slot and a slot already listed at that height, and changes nothing when it does.
- **Sorted by height.** A chunk is kept in order of the height of each box's bottom and then by slot, so a query narrows to a range of heights by binary search: a box starting more than `MaxBoxHeight` - 1 levels below the query cannot reach it, and one starting at or above its top cannot either. A tower or a dense stack does not slow down the queries for the rest of the chunk.
- **Queries.** `IsFree` (what a placement asks), `Find` (the slots of the structures overlapping a box, ascending and each once, though a structure in several chunks is found in each) and `At` (the structure on a cell, or -1).
- **Remove** takes a structure out of every chunk it was in, and wants the box it was added with: another box means the caller's idea of where the structure is has gone stale, so it is refused and nothing changes.
- **Derived.** It is neither saved nor hashed: a loaded world indexes its structures again by adding them. What it holds and answers does not depend on the order they were added in, since a chunk's order is by height and slot and a result is by slot.
- **Tests.** `DFSim.Factory.Chunks.Basic` (the entries of a box across four chunks, placement and lookup at the borders and face to face, each query result once and ascending, everything it refuses, removal) and `DFSim.Factory.Chunks.Random` (3,000 random placements and removals of boxes of every size and height against a plain search of every box for `IsFree`, `Find` and `At`; the same structures added in reverse give the same chunks entry for entry, each chunk in order).

## Boxes and ports

A structure fills a box of whole cells, and the box is its place ([Structures](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#structures)).

- **The kind has the size.** `FStructureDef` has a `Width`, `Depth` and `Height` in cells for a structure facing east (all 1 by default, and in the base content). The box is part of the hash of the content, and `Validate` refuses a box under one cell or over a chunk wide or deep or `MaxBoxHeight` tall.
- **Rotation is the facing.** A quarter turn (facing north or south) swaps width and depth; the height does not turn. `BoxFor(X, Y, Kind, Direction)` is the box a structure would fill, with its lowest column and row at X, Y, at level 0 (the world is one level so far); `GetBox(Slot)` is the box of a structure that stands.
- **One box, one place.** The header keeps the corner (`Cell`); the box is worked out from the corner, the kind and the facing. Boxes never overlap: `CheckPlace` asks the chunk index whether the box is free (`Occupied` if not), whether the box lies on the map (`OutOfBounds`, so a box that hangs over the edge is refused though its corner is on the map) and, for a kind that needs ore, whether every cell of it is on ore (`NeedsOre`).
- **Looking up and taking down.** `FindAt`, `GetTile`, `GetStored`, `Inject` and `Remove` find the structure by any cell of its box. A view draws a larger structure once, over its whole box (see [Viewing and building](https://github.com/ThyMerayo/DFSim/blob/main/docs/factory-view.md)).
- **Ports.** A kind has up to `MaxPorts` (8) ports. A port is a cell of the box counted from its lowest column, row and level (for a structure facing east), the direction it faces out of the box (the four horizontal ones, as for facing, and up and down) and a type (items for now: a port meets only a port of its type). It lies on the face of the box it points out of, which `Validate` checks. At most one port of a kind is an output, which hands on; the others take in. `PlacePort` is where a port is on the map: its cell turned a quarter turn at a time with the box, and its direction with it (up and down do not turn).
- **Links.** A structure hands on through its output port, to the cell outside that port's face; a kind with no output port hands on to the cell just past the front edge of its box, in the row or column of its lowest cell, as before ports. The structure on that cell takes the items unless its kind has input ports and none is on that cell facing back at the giver (`AcceptsFrom`): a kind with no input port takes items from any side, so the base content and a mod's structures behave as before, and a kind that has some takes them only there. Up and down ports meet nothing yet, as the world is one level. When a structure is placed or taken down the structures on the ring of cells around its box are linked again, since any of them may have given to it, and the tick follows the stored link and looks nothing up.
- **Save and load.** A slot holds the corner, the kind, the facing and the level (see [Levels and surfaces](#levels-and-surfaces)). A load refuses a box that overlaps another one, one that leaves the map, and one that needs ore where there is none under part of it; the index is built again from the headers. The simulation version went up (10 to 11, then 12 for ports, 13 for levels and 15 for pieces that hang), since the hash of the content changed.
- **Levels.** See [Levels and surfaces](#levels-and-surfaces).
- **Tests.** `DFSim.Factory.Ports.Content` (every face, every way a port is refused, one output at most), `.Place` (a port turned the four ways, always in the box and on its face), `.Link` (a chest that takes in only at one end, from one side: the belts that are not at its port keep their items, also turned; a belt that hands on through a port and not past its front; a target taken away and built again) and `.Save` (a load links by ports as before). `DFSim.Factory.Boxes.Content` (the size is hashed, and a size of 0 or over a chunk or the height limit is refused, the largest accepted), `.Place` (the box turning, every cell of it standing for the structure and none around, every overlap refused from every side by every kind, face to face allowed, the edges of the map for a box and a turned box, removal from a far cell, ore under every cell), `.Link` (a belt that delivers into any cell of a box, one that waits when the box is taken down and is linked again when another is built) and `.Save` (a world with boxes round-trips, and overlapping or overhanging boxes are refused).

## Levels and surfaces

A structure stands on the ground or on the surface of another one ([Stacking](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#stacking)).

- **The level.** A header keeps the level of the bottom of the box (`Level`; 0 is the ground), and the box is worked out from the corner, the level, the kind and the facing. The chunk index already sorts by level, so overlap, lookup and removal need nothing new. The build height is `MaxLevels`: a box that reaches above it is `OutOfBounds`.
- **A surface.** A kind with `bSurface` (a Data Asset field, compiled and sent in the mod bundle, since bundle version 4; the base game's floor has it, and nothing else in the base game) has the top of its box as a surface that other structures stand on; the stand-in for sockets, which will say where and for what. A structure above the ground stands on the surface under the corner of its box when that structure's top is at the level of the box's bottom and its footprint holds the whole footprint of the box (`FindSupport`). Otherwise the placement is `Unsupported`. A kind that needs ore is the ground's: it is `Unsupported` above it.
- **The command names the surface.** `Place` takes the level in the number of the facing (the facing is the low byte, 256 times the level the rest), so no peer is told a height: where the surface is below is what the simulation reads at the execution tick. A negative number is a facing that is none, as ever. `Remove` takes a level too, as a third number (0 when left out). `FindAt`, `GetTile`, `GetStored`, `Inject`, `BoxFor` and `CheckPlace` take a level, 0 by default, so everything that did not know of levels asks about the ground.
- **No structure is ever unsupported.** Every placed structure has its parent (`GetParent`; -1 on the ground) and every parent counts the structures on it (`GetChildCount`). A structure that others stand on is not taken down (`HasChildren`): the interface can chain the commands, top first. Both are derived, not saved or hashed.
- **Links stay on a level, the port's.** A structure hands on to the cell ahead of its box, or of its output port, at the level of its box or of the port, and the structure there takes the items by the ports of that level. A belt on the ground facing a floor hands on to the floor, not to what stands on it. A port at another level than the one the items came in at is how an incline climbs (see [Hanging conduits and inclines](#hanging-conduits-and-inclines)).
- **Save and load.** A slot holds the level (2 bytes after the owner) and it is part of the hash of the slot. A load works out each structure's parent from the index once every box is in it, and refuses one that stands on nothing, on a structure with no surface, or half off it; with a floor at a level that is taken it is refused as any overlap is. A kind that needs ore above the ground is refused.
- **Not built.** What a real session does of levels (the view draws, picks and builds on surfaces and the bot builds at the ground level, see [Structures on surfaces](https://github.com/ThyMerayo/DFSim/blob/main/docs/factory-view.md#the-terrain-in-the-view), with the base game's floor to build on; belts and inclines are held by links instead, see below), vertical conveyors and tubes, surfaces with tags and positions (sockets), and fills.
- **Tests.** `DFSim.Factory.Stacking.Content` (a surface is hashed, the floor is the one kind of the base with one), `.Place` (on the floor wherever the footprint is over it, past its edge, over nothing, a level too high, on a kind with no surface, on the same cell, on the ground where a floor is, ore kinds, half on half off, the build height, a facing that is none, a platform two levels tall that what stands on it stands on the top of, and the check agreeing with the command), `.Remove` (a structure with others on it is kept, from below and from the far cell, and comes down once they are, the slots reused clean), `.Link` (a belt on the floor delivers to a chest on the floor and not to the one above or below, one on the ground delivers to the floor, the chest taken down and built again) and `.Save` (a world with stacks round-trips and plays on the same, and a chest above nothing or inside the floor is refused).

## Hanging conduits and inclines

A belt does not need a floor to go on above the ground: it is held by its links ([Stacking](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#stacking)).

- **A kind that hangs.** A kind with `bHanging` (a Data Asset field, compiled and sent in the mod bundle, since bundle version 5; the base game's belt has it, and nothing else in the base game) may be placed above the ground with no surface under it when it is linked to a structure that is there. One that stands on the ground or on a surface is a link in the chains like any other. A kind that hangs is not a surface (`BadStacking`), and when it has an input port and the output on horizontal faces at different levels it must not climb more than one level in two cells (`BadSlope`: the rise at most half the run, counting the cell of each port).
- **Held by a link.** A structure stands (`Stands`) when it is on the ground, at the level of the flat ground under its footprint, or on a surface (it has a parent). A piece that may hang over a surface stands on it for as long as the surface is there, however it was built (belts first and the floor under them later, or the other way round), and has no parent and is not counted among what stands on the surface (`GetChildCount`), so the surface can be taken down when each piece over it has another way to a structure that stands (`Holds` when not: `Stands` then leaves the surface out, and the search runs without it). Any other is held, and is supported for as long as a chain of links leads from it to one that stands, in either direction of the links: a piece is linked with another when it hands on to it or the other hands on to it (`IsLinkedWith`, which is `Relink`'s rule: the cell outside the output port at the level of the port, taken by the ports there). Every structure that is placed is supported, so a link to any structure that is there is a way to one that stands.
- **Placement.** For a kind that hangs, above the ground and on no surface, `CheckPlace` asks that its box is not in the ground (its level is at least the highest point of the ground under its footprint) and that a structure on the ring of cells around the box is linked with it, for the kind it is and the way it faces (`IsHeldAt`); otherwise it is `Unsupported`, as before. The command carries the level as ever and nothing new: the simulation finds the link.
- **Removal.** What others hang from stays unless each of them has another way to a structure that stands: for the structure the one to take down hands on to, and every one that hands on to it, that does not stand, a search along the links (`ReachesStanding`, which does not pass through the one being taken down) must find one that stands, or the removal is refused as `Holds`. The search is bounded as [Stacking](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#stacking) says: it visits at most `DefaultSupportSearchBudget` (10,000) pieces, in a fixed order (last in, first out), and when that runs out the answer is no, so what a removal costs does not depend on how long the belt is, and every peer reaches the same answer. It marks the pieces it has been to with the number of the search in a scratch array (not state or hashed), so it clears nothing as big as the world. Only a test changes the budget (`SetSupportSearchBudget`). Nothing is moved or taken down for the player: the interface can offer to take a chain down from its far end by chaining commands. It means that a belt held at both ends can be cut anywhere in it, and one held at one end only from the far end.
- **Save and load.** Which structure holds which is derived, like the parent: not saved or hashed. A load works the links out in the world it will be, and refuses one with a piece that hangs from nothing (a group of pieces joined by links with none that stands), or a kind that does not hang with nothing under it. The simulation version went up to 15.
- **An incline** is a kind that hangs and has its input port at one level and its output at another: two cells long, one wide and two levels tall for the steepest, the input on the west face at the bottom and the output on the east face a level up (the sample mod's *Incline*; its *Decline* is the same going down). The box is the whole box, so nothing is built in the triangle under it. It stands on the ground like any structure, and what it hands on to is at the level of its output port: a belt that hangs there, held by it, or a belt on a hill that is that high. A belt of the base game carries on from the top of one, and a kind that cannot hang is refused there. The speed of an incline is its machine's, the belt's here: a piece hands on one item every `HandOnInterval` ticks whatever its length.
- **Over a surface.** A belt on a floor or a platform is held by it, and by its links if it carries on to the ground: the surface can come down while the belts keep an anchor, and the belts in the middle of a line over it can be cut since the pieces beside them are held by the surface (`DFSim.Factory.Inclines.Surface`: belts over a floor that go on to a decline, with no other end, and belts built first with the floor built under them later).
- **Tests.** `DFSim.Factory.Inclines.Content` (the slope rule: a level in two cells, down, gentler and steeper, only for a kind that hangs, a kind that hangs and is a surface refused, hanging is hashed), `.Place` (belts that hang where the incline lands and along from there, none beside or before it or on another level, a kind that cannot hang, and the check agreeing with the command), `.Flow` (items up the incline, along a level up and down a decline to a chest, and stopped by taking the chest down), `.Remove` (held at both ends, at one, and the order of taking down), `.Budget` (a removal that is refused when the search runs out and done with just enough, and searches in a row agreeing), `.Surface` (belts over a floor that carry on to a decline, with no other end, and belts built first with the floor under them later), `.Terrain` (an incline to higher ground: a belt over the step, in the ground refused, one held by what stands) and `.Save` (a world with belts that hang round-trips and plays on the same, and pieces over nothing are refused).

## Terrain

The ground under the world is data, as [Terrain](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md#terrain) says, and not something the simulation makes or edits.

- **Three layers** (`FactoryTerrain.h`) over a map of `Width` by `Depth` cells: a height in levels for every point of the lattice the cells sit on, `(Width + 1) x (Depth + 1)` points; the kind of ground of every cell (`EGroundKind`: buildable or blocked); and the resource of every cell (0 or 1, ore). `IsValid` checks the sizes, heights from 0 to under `MaxLevels`, kinds and resources.
- **`FTerrain::MakeGenerated(Seed, ...)`** is what the world was before terrain was data: flat, buildable, and the same diamonds of ore for the same seed. The constructor with no terrain makes it, so the shipped game and every test that does not care behave as they did. A real map is baked, not made; a constructor takes one: `FFactorySimulation(Seed, Content, Terrain)`.
- **Bytes.** `Save` and `Load` write and read a terrain (a magic number, a version, the size, each layer), and `Load` refuses bytes that are cut short, have bytes after the end, are another file, give a size that is not 1 to `MaxSide` (4096) or whose size is not the bytes there are, or hold a height, kind or resource that is none. It leaves nothing when it refuses.
- **The ground rule.** A structure is on the ground when the level of its box is the level of the ground under its footprint, and that is a level only if the footprint is flat: every lattice point of every cell it covers has the same height (`FlatHeight`). Then every cell must be ground that can be built on (`Unbuildable` if not) and a kind that needs ore needs it under every cell (`NeedsOre`). A footprint with a step in it is `NotFlat` at the level of its lowest point and otherwise `Unsupported`, as is any level that is not the ground's and has no surface under the footprint: on a hill the command names the level of the ground it means, as it names the level of a surface, so level 0 is under the ground of a plateau at level 2.
- **Save.** The resources are in a save as they stand (a deposit's remains are state, and a load puts them back), and the heights and kinds as a hash of the ground (`HashGround`): a world loads only onto the ground it was made on. The hash of the world has the hash of the whole terrain, computed when the world is made or loaded. The simulation version went up to 14.
- **The bake.** `UDFSimTerrainAsset` holds the bytes of a terrain, and the `DFSimBakeTerrain` commandlet makes one from a map's Landscape (see [Baking terrain](https://github.com/ThyMerayo/DFSim/blob/main/docs/content-assets.md#baking-terrain)). `DFSimTerrain::Bake` is the part that needs no Landscape: it takes samples of heights, blocked weights and ore weights and gives a terrain or the first thing wrong.
- **Not built.** Using a terrain asset in a game (the simulation is given a terrain by whoever makes it; the session and the host screen still make the generated one) and the exchange of its hash when a session connects, interpolating on the Landscape's triangles, fills (terraforming as a structure), structures on surfaces in the view (it draws the ground and what stands on it at the ground's height) and a size other than the 32 by 32 of the prototype.
- **Tests.** `DFSim.Factory.Terrain.Data` (flat and flat-on-a-hill footprints, the generated terrain is the world's, every layer hashed and the resources not part of the ground's hash, a round trip of the bytes and every way they are refused), `.Place` (blocked ground under a cell and under one cell of a box, a plateau at level 2 with the level named, under it refused, a box over its edge is not flat, a floor on it and a chest on that, ore) and `.Save` (a world on a hill loads onto the same hill, and not onto flat ground or ground with another kind in it, and other resources take the saved ones). `DFSim.FactoryRuntime.Terrain.Bake` and `.Asset` test the bake and the asset.

## Entities

Every structure is an entity, in the layout the [requirements](https://github.com/ThyMerayo/DFSim/blob/main/docs/requirements.md) describe, on the grid for now.

- **Slots.** The entities live in dense arrays indexed by slot. A header per slot holds the generation, the cell, the next free slot, the kind (16 bits), the owner, the facing and the level (24 bytes). The state of its machine is in arrays of its own, indexed by the same slot: its stacks and how far along its batch is.
- **Size.** About 57 bytes a slot with the links, and 8 more for the hash cache. 32 of them are stacks: every slot reserves as many as the machine with most has (8, the chest's, in the base content), 4 bytes each, whether it is a chest or not. That is what fixed arrays cost once a machine has many stacks, and it is the case for packing them so that only the structures that have many pay for them. That change is still to do.
- **Ids.** `FEntityId` is a slot and the generation the slot had when the structure was placed. Taking a structure down moves the generation on, so an id kept past that is refused by `IsAlive` and cannot reach what is built in the slot next. `FindAt(X, Y)` gives the id of what stands on a cell. Commands still name a cell, as the view sends them; commands that name an id come with the interact commands.
- **Free slots.** Taking a structure down puts its slot at the head of a list of free slots, threaded through the headers, and the next `Place` takes the head, so a slot is reused most recently freed first; with none free it appends one. Slots are never given back, so there are never more than there are cells. The head and the links are saved and hashed, so every peer, and a peer that loaded a snapshot, gives the same slot to the same building.
- **Links.** What a structure faces, the slot ahead of it, is worked out when a structure is placed or taken down (for it and for the structures around its box), not each tick. A tick follows the links and looks nothing up on the map. Links and the chunk index that says which slot stands on each cell are derived from the headers: neither is saved or hashed, and both are rebuilt when a save is loaded.
- **Order.** Every system goes through the slots in order, which is what decides ties, so `FindAt` and the grid never decide anything.
- **Reading it.** `GetTile(X, Y)` puts the terrain and what stands there together into an `FTile`, a copy made for the view and for tests; the simulation does not keep tiles.

## Hash, save and load

### Hash

The hash of the world is the counters, the hash of the content, the hash of the terrain, the head of the free list and the sum of a hash of each slot. Free slots count too, since their generation and place on the free list are state.

- It is kept up to date as slots change: every write to a slot marks it, and `Hash()` hashes the marked slots only, growing the cache when a slot is appended (see [Hashing a state](determinism.md#hashing-a-state)).
- The terrain is hashed once, when the world is made or loaded (see [Terrain](#terrain)).
- `HashFromScratch()` computes the same value over every slot. The test `DFSim.Factory.Hash` checks the two after every tick of random games, of a line that smelts and delivers, of a loaded save and of an injected item. A new write to a slot that does not mark it fails that test.
- The hash cache lives in a mutable member, so two calls to `Hash()` must not overlap on different threads.

### Save and load

Everything is saved, hashed and snapshotted: the counters, the hash of the content, the free list head, the resources of the terrain and the hash of its ground, and every slot, each kind and item by its permanent id (pack position and number). One state has one byte sequence. When the layout, the rules or the format change, `FFactorySimulation::Version` goes up.

`Load` rejects a state that could not have been saved:

- **Content:** made with other content, kinds or items the content does not have.
- **Terrain:** ore that is not 0 or 1, and ground (heights and kinds) that is not the world's.
- **Slots:** a miner on bare ground, a structure on ground that cannot be built on or whose box has a step under it, an unknown direction, a free slot with an owner, a facing or anything in it, two structures on a cell, a cell off the map, more slots than cells.
- **Stacks:** a stack over its limit, a stack of no item with some in it or of an item with none, an input stack of an item the machine does not take, an output stack of an item it does not make, a stack a machine does not have.
- **Work:** a batch in a machine that does no work, or past its length.
- **Free list:** one that loops, runs off the slots, holds a taken slot or leaves a free one out.

## Running it

- **`ReplayTool factory`** records a random game of building and removing, aimed past the edges and at taken tiles on purpose so that refusals are part of it. It snapshots the world partway, restores the bytes into another simulation and checks the rest of the game against the full run. Its output is in `golden.txt` and compared across the six builds.
- **On the lockstep layer.** The factory runs like any `ISimulation`: build `FFactorySimulation` from the session seed in the factory function and queue `FCommand`s of type `EFactoryCommand`. The lockstep layer stamps who sent each command, so a building's owner is the player who asked.
- **Smoke test.** `Scripts/RunListenServerSmoke.py --factory`, in [DFSim](https://github.com/ThyMerayo/DFSim), plays it over two real processes. Both players keep building a miner, belt, furnace, belt and chest line; whoever's command comes first in the agreed order wins and the other's is refused, alike on both. Both must end with the same checksums, five buildings and ore mined, produced and stored. With `--late` the client joins the running factory through a snapshot.

## Tests

- `DFSim.FactoryRuntime.Game`: three players build the line in turns through the loopback network, one duplicate is refused alike by all, the hashes agree and the owners are the players who asked.
- `DFSim.Factory.World`: the seeded terrain.
- `Rules`: every result of building and removing.
- `Flow`: a line from miner to chest tick by tick, a backed-up line, a full line, two belts into one, a full chest.
- `Furnace`: ore to plate to chest tick by tick, plates refused, a furnace that fills up, a miner feeding one directly.
- `Assembler`: an ore and two plates from two belts to a gear in the chest, tick by tick, plates alone making nothing, a gear refused, and a save restored partway.
- `Content`: the base content, every way a table or a machine is refused, and the hash of a table.
- `ContentRun`: content other than the base running, with items that stack to different sizes: a belt that moves every tick, chests of one and two stacks, a stack that holds one kind only, a belt that holds several items, a miner on another interval, a machine of plates into ore, kinds that are not there refused, and saves that name kinds and items by id and are refused by other content.
- `Units`: see [Units and cells](#units-and-cells). `Chunks`: see [The chunk index](#the-chunk-index).
- `Boxes`: see [Boxes and ports](#boxes-and-ports).
- `Entities`: slots given out in order, ids that die with their structure, the freed slot reused last freed first and the free list surviving a save, links found whichever of two structures was built first and after a target is taken down and put back.
- `Save`: play in two halves through a snapshot, and every way `Load` refuses, the slots and the free list included.
