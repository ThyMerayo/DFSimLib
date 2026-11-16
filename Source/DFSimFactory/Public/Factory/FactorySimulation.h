// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

#include "Factory/FactoryChunks.h"
#include "Factory/FactoryContent.h"
#include "Factory/FactoryTerrain.h"
#include "Factory/FactoryTypes.h"
#include "Hash/IncrementalHash.h"
#include "Hash/StateHasher.h"
#include "Lockstep/Simulation.h"
#include "Random/Pcg32.h"
#include "Replay/ByteStream.h"
#include "Replay/Command.h"

namespace DFSim
{
	// The way a building faces; belts carry items that way
	enum class EDirection : uint8
	{
		East = 0,
		North,
		West,
		South,
		Count
	};

	// The Type of the commands the factory understands. Args are listed per command; anything else is refused.
	enum class EFactoryCommand : uint16
	{
		// X, Y, kind (the runtime index of a row of the content, see EBuilding for the base content), EDirection plus 256 times the level: build a structure whose
		// box has its lowest column and row at X, Y once turned to face that way, on cells that are free (and, for a kind that needs ore, all on ore). Level 0 is the
		// ground; above it the structure stands on the surface of the structure whose top is at that level under its whole footprint (see FStructureDef::bSurface).
		// The level names the surface, it is not a height the structure is given: where the surface is below is what the simulation reads.
		Place = 1,

		// X, Y, level: take down the structure that has the cell X, Y at that level (0 when left out), all of it. One that others stand on is not taken down.
		Remove = 2
	};

	// What became of a command. Everything but Done leaves the world as it was, the same on every peer.
	enum class EFactoryResult : uint8
	{
		Done,
		OutOfBounds,
		BadBuilding,
		BadDirection,
		Occupied,
		NeedsOre,
		Empty,
		UnknownCommand,
		// A structure above the ground with no surface under all of its footprint to stand on (or one that needs ore, which is the ground's)
		Unsupported,
		// A removal of a structure that others stand on
		HasChildren,
		// A structure on the ground over a cell whose ground cannot be built on
		Unbuildable,
		// A structure on the ground over a footprint with a step in it
		NotFlat,
		// A removal of a piece that others hang from, when one of them would be left with no chain of links to a structure that stands
		Holds
	};

	// What is on one square of the world, put together from the terrain and the structure standing there; a copy, for looking at the world. The simulation does
	// not keep tiles: it keeps entities, and the terrain apart.
	struct FTile
	{
		// Terrain: whether there is ore under the tile, which a miner needs
		uint8 Ore = 0;

		// What stands on it, as the runtime index of its kind (0: nothing); Direction and Owner are zero while there is nothing
		KindIndex Building = 0;
		uint8 Direction = 0;

		// The player who built it
		PlayerIndex Owner = 0;

		// On a belt (a machine that hands on what it takes in): the runtime index of the item it holds first, 0 if none
		ItemIndex Item = 0;

		// How many items it holds in all, and how many of those are in its input stacks and in its output stacks (GetStored says how many of one item)
		uint32 Stored = 0;
		uint32 Input = 0;
		uint32 Output = 0;

		// How far along the batch it is working on is (zero: none)
		uint8 Progress = 0;
	};

	// A reference to a placed structure: its slot, and the generation the slot had when the structure was placed. Taking the structure down moves the generation
	// of the slot on, so a reference kept past that is refused (see IsAlive) and cannot reach whatever is built in the slot next.
	struct FEntityId
	{
		EntitySlot Index = -1;
		uint32 Generation = 0;

		[[nodiscard]] bool IsValid() const { return Index >= 0; }
	};

	// What every structure has: where it stands, what it is and who built it. A slot that holds nothing has no kind, is on the list of free slots through NextFree
	// and keeps its generation.
	struct FEntityHeader
	{
		uint32 Generation = 0;
		GridCell Cell = -1;
		EntitySlot NextFree = -1;
		// The runtime index of the kind, 0 for a free slot
		KindIndex Kind = 0;
		PlayerIndex Owner = 0;
		uint8 Direction = 0;
		// The level of the bottom of its box: 0 on the ground, above it on a surface
		uint16 Level = 0;
	};

	// One stack of a machine: the runtime index of the item (0 when the stack is empty) and how many there are, up to the limit of the stack. An empty stack has
	// no item.
	struct FStack
	{
		ItemIndex Item = 0;
		ItemCount Count = 0;
	};

	// The factory on a tile grid, made of entities. Everything is integers: structures are addressed by column and row when a player acts on them, never by
	// position, so there is nothing to round. This holds the world, the rules of building and how items move; what the machines make out of them comes on top.
	//
	// A structure fills a box of whole cells (its kind's box, turned a quarter turn at a time by its facing) and the box is its place: Header.Cell is the box's
	// lowest column and row. Boxes never overlap. Which structure is on a cell is asked of the chunk index (FChunkIndex), which is derived from the headers.
	//
	// The terrain (the ore) is one value per cell and never changes. Every structure is an entity: a slot in dense arrays, with a header (kind, facing, owner
	// and cell) and, in arrays of their own indexed by the same slot, its state: the stacks of items it holds and how far along its batch is. A slot is found
	// again by its slot and generation (FEntityId); a slot freed by taking a structure down goes on a list of free
	// slots, the next building to be placed takes the slot most recently freed, and the list is part of the saved state, so every peer gives the same slot
	// to the same building. Two things are derived and neither saved nor hashed: the chunk index, which says which slot stands on each cell, and for each structure
	// the slot it faces (its link), worked out when a structure is placed or taken down, so a tick follows links and looks nothing up on the map. A structure hands
	// on through its output port if its kind has one, and to the cell just past the front edge of its box, in the row or column of its lowest cell, if not;
	// the structure there takes it unless its kind has input ports and none is on that cell facing back.
	//
	// Items are rows of the table of items of the content, and the state holds their runtime index (0: no item); saves name them by their permanent id.
	//
	// What a kind of structure is and does comes from the content (FContent): a table of kinds, each of which is a machine (see FMachineParams): stacks that take
	// items in, a recipe that turns them into others, and items handed on. A belt, a miner, a furnace and a chest are all machines with different numbers, and
	// the simulation never asks which kind a structure is. A tick goes through two systems, each through the slots in order:
	//  - Every HandOnInterval ticks a machine hands one item to the structure it faces, if that takes it. A machine that hands on what it takes in (a relay, such
	//    as a belt) is judged on how it stood when the move began, so a full line does not shift as one: only the item at its head leaves and the gap travels back,
	//    and when several machines face the same free relay the one with the lowest slot wins and the others wait. Any other machine takes at once.
	//  - A machine with a recipe starts a batch when every input stack holds its amount and every output stack has room for its amount, takes the inputs, and
	//    Ticks ticks later puts the outputs in.
	// A machine with a recipe takes an item into the stack that is for it, if it has room. Any other takes it into the first of its input stacks that holds that
	// item and has room, or else the first empty one.
	//
	// The ore is laid out from the seed when the world is made. Change the layout, the rules or the saved format and
	// Version goes up, since replays and snapshots from before no longer mean the same. Change the content and its hash changes, so a save made with other
	// content is refused.
	class DFSIMFACTORY_API FFactorySimulation : public ISimulation
	{
	public:
		static constexpr uint32 Version = 15;
		static constexpr int32 Width = 32;
		static constexpr int32 Height = 32;
		static constexpr int32 TileCount = Width * Height;

		// Ore comes in deposits of a diamond of this radius around a few random tiles
		static constexpr int32 DepositCount = 8;
		static constexpr int32 DepositRadius = 2;

		// The content must be valid (FContent::Validate): the simulation relies on it and does not check it again
		explicit FFactorySimulation(uint64 Seed, const FContent& InContent = FContent::MakeBase());

		// A world on baked terrain (see FTerrain), which must be valid and as big as the grid. The seed is for the generator of the simulation's own state; the terrain is
		// not made from it.
		FFactorySimulation(uint64 Seed, const FContent& InContent, const FTerrain& InTerrain);

		// The terrain, which never changes
		[[nodiscard]] const FTerrain& GetTerrain() const { return Terrain; }

		// The most pieces the search that decides whether a removal leaves one hanging may visit (see Requirements, Stacking): far more than any line of belts between
		// two pieces that stand. It is part of the rules and the same on every peer; only a test changes it, to try what a removal does when the search runs out.
		static constexpr int32 DefaultSupportSearchBudget = 10000;
		void SetSupportSearchBudget(int32 Budget) { SupportSearchBudget = Budget; }
		[[nodiscard]] int32 GetSupportSearchBudget() const { return SupportSearchBudget; }

		[[nodiscard]] static bool InBounds(int32 X, int32 Y) { return X >= 0 && X < Width && Y >= 0 && Y < Height; }

		[[nodiscard]] static GridCell IndexOf(int32 X, int32 Y) { return Y * Width + X; }

		[[nodiscard]] const FContent& GetContent() const { return Content; }

		// What is on a cell: the terrain and the structure that stands there, if any
		[[nodiscard]] FTile GetTile(int32 X, int32 Y, int32 Level = 0) const;

		// How many of an item (a runtime index) the stacks of the structure on a cell hold: zero off the map and where nothing stands
		[[nodiscard]] uint32 GetStored(int32 X, int32 Y, uint32 Item, int32 Level = 0) const;

		// The structure standing on a cell: an invalid id off the map and where nothing stands
		[[nodiscard]] FEntityId FindAt(int32 X, int32 Y, int32 Level = 0) const;

		// The box a structure of this kind fills when placed with its lowest column and row at X, Y and facing Direction: the kind's box with width and depth
		// swapped for a quarter turn (north and south), at level 0 since the world is one level so far. The kind and the direction must be valid.
		[[nodiscard]] FCellBox BoxFor(int32 X, int32 Y, int32 Kind, int32 Direction, int32 Level = 0) const;

		// The box a structure stands on: the slot must be taken
		[[nodiscard]] FCellBox GetBox(EntitySlot Slot) const;

		// What a Place command with these arguments would come to now, without placing anything: Done when it would build. Place is this check and then the
		// building, so a preview that asks here shows what the command will be allowed to do (until another command in the queue changes the answer)
		[[nodiscard]] EFactoryResult CheckPlace(int32 X, int32 Y, int32 Kind, int32 Direction, int32 Level = 0) const;

		// How many structures stand on the one in a slot, which must be taken: it is not taken down while there are any
		[[nodiscard]] int32 GetChildCount(EntitySlot Slot) const { return Entities.Children[Slot]; }

		// The slot of the structure the one in a slot stands on, or -1 for one on the ground; the slot must be taken
		[[nodiscard]] EntitySlot GetParent(EntitySlot Slot) const { return Entities.Parents[Slot]; }

		// Whether the structure the id was made for still stands: not taken down since, and its slot not given to another
		[[nodiscard]] bool IsAlive(FEntityId Id) const
		{
			return Id.Index >= 0 && Id.Index < Entities.Num() && Entities.Headers[Id.Index].Kind != 0 && Entities.Headers[Id.Index].Generation == Id.Generation;
		}

		// Whether a slot holds a structure (is not free), which the slot and box getters need it to
		[[nodiscard]] bool IsTaken(EntitySlot Slot) const { return Slot >= 0 && Slot < Entities.Num() && Entities.Headers[Slot].Kind != 0; }

		// How many slots there are, free or taken: slots are never given back, only reused
		[[nodiscard]] int32 GetSlotCount() const { return Entities.Num(); }

		// How many commands were carried out and how many refused so far
		[[nodiscard]] uint32 GetPlaced() const { return Placed; }
		[[nodiscard]] uint32 GetRemoved() const { return Removed; }
		[[nodiscard]] uint32 GetRefused() const { return Refused; }

		// How many items the machines with no input (the miners) have made and how many the machines that only keep what they take (the chests) have taken in
		// so far
		[[nodiscard]] uint32 GetMined() const { return Mined; }
		[[nodiscard]] uint32 GetDelivered() const { return Delivered; }

		// How many items the machines that work on an input (the furnaces) have made so far, all the kinds of output of a batch counted
		[[nodiscard]] uint32 GetProduced() const { return Produced; }

		// How many items are in machines that hand on what they take in (the belts) now
		[[nodiscard]] int32 CountItemsOnBelts() const;

		[[nodiscard]] int32 CountBuildings() const;

		// Puts an item (a runtime index) on a belt, a machine that hands on what it takes in, without any rule or command, for tests and tools that need a world
		// in a given state. It is not something a player can do: the game itself never calls it. False when there is no such machine, it has no room for the
		// item, or there is no such item.
		[[nodiscard]] bool Inject(int32 X, int32 Y, uint32 Item, int32 Level = 0);

		// Carries out one command. The result is what Step counts; it is public so that a front end can ask first.
		EFactoryResult Apply(const FCommand& Command);

		void Step(const FCommand* Commands, int32 Count) override;

		// The hash of the state: the counters, the terrain, the head of the free list and the sum of a hash of each slot. The slots that changed since the last
		// call are marked as they change, and only those are hashed (see FIncrementalHash), so the cost follows what happened and not the size of the world. The
		// cache lives in a mutable member: the result is the same as HashFromScratch, but two calls must not overlap on different threads.
		[[nodiscard]] uint64 Hash() const override
		{
			const uint64 SlotSum = EntityHash.Refresh([this](EntitySlot Slot) { return HashSlot(Slot); }, [this](EntitySlot Slot) { PrefetchSlot(Slot); });
			return Combine(SlotSum);
		}

		// The same hash computed over every slot, ignoring and leaving alone the marks: for tests and tools that check the incremental one
		[[nodiscard]] uint64 HashFromScratch() const;

		[[nodiscard]] uint32 GetTick() const override { return Tick; }

		void Save(FByteWriter& Out) const override;

		[[nodiscard]] bool Load(FByteReader& In) override;

		// The packs of the mods the content comes from, ascending: every pack the content has but the base game's
		void GetContentPacks(TArray<uint64>& Out) const override;

		// The hash of the terrain when the world was given one, 0 for the terrain the seed makes (see ISimulation::GetWorldId)
		[[nodiscard]] uint64 GetWorldId() const override { return WorldId; }

	private:
		// All the slots: the header of each, and for each part of the state the array of what a machine keeps in it, all indexed by slot (a slot with no machine
		// keeps it zero), except Stacks, which has Stride entries per slot: the input stacks of a machine and then its output stacks. Targets is derived: the
		// slot each structure faces, or -1.
		struct DFSIMFACTORY_API FEntities
		{
			TArray<FEntityHeader> Headers;
			TArray<FStack> Stacks;
			TArray<uint8> Progress;
			TArray<EntitySlot> Targets;

			// Derived like Targets: the slot a structure stands on (-1 on the ground) and how many structures stand on it. Neither is saved or hashed; a load works
			// both out, and refuses a world where a structure stands on nothing.
			TArray<EntitySlot> Parents;
			TArray<uint16> Children;

			// The head of the list of free slots, or -1
			EntitySlot FreeHead = -1;

			[[nodiscard]] int32 Num() const { return Headers.Num(); }

			// Appends an empty slot with room for Stride stacks, which is not on the free list, and returns it
			EntitySlot AddSlot(int32 Stride);
		};

		// The hash of the counters together with the content, the terrain, the free list and the sum of the slots' hashes
		[[nodiscard]] uint64 Combine(uint64 SlotSum) const;

		// The permanent id of an item, 0 for none
		[[nodiscard]] ItemId IdOfItem(ItemIndex Item) const { return Item == 0 ? 0 : Content.GetItem(Item).Id; }

		// The hash of the stacks of a slot, two to a word
		[[nodiscard]] uint64 HashStacks(EntitySlot Slot) const;

		// The hash of one slot and which it is: every field, free slots too (their generation and the free list are state), packed into four words and mixed
		// with three wide multiplies
		[[nodiscard]] uint64 HashSlot(EntitySlot Slot) const;

		// Starts the read of what HashSlot will read of a slot
		void PrefetchSlot(EntitySlot Slot) const;

		// What a saved slot may hold. A free slot holds nothing but its generation and its place on the free list. A taken one is on a cell of the map and not on
		// the free list, and holds known values only: stacks that are empty or hold an item up to their limit, the stacks of a recipe's lines only of the item of
		// their line, none beyond the machine's own, a batch only in a machine that works and within its length, and a kind that
		// needs ore only on ore, so that one state has exactly one set of bytes.
		[[nodiscard]] bool IsConsistent(const FEntities& Loaded, EntitySlot Slot, const TArray<uint8>& Resources) const;

		// The level of the ground under a box's footprint, or -1 when it has a step in it (see FTerrain::FlatHeight). A structure whose box is at that level stands on the
		// ground, and any other above the ground on a surface.
		[[nodiscard]] int32 GroundLevelOf(const FCellBox& Box) const { return Terrain.FlatHeight(Box.Corner.X, Box.Corner.Y, Box.Width, Box.Depth); }

		EFactoryResult Place(const FCommand& Command);

		EFactoryResult Remove(const FCommand& Command);

		// A slot for a new structure: the most recently freed one, or a new one at the end
		EntitySlot Allocate();

		// The cell a structure with this box faces, or -1 off the map: past the front edge, in the row or column of the box's lowest cell
		[[nodiscard]] static GridCell Ahead(const FCellBox& Box, uint8 Direction);

		// The box of a header's structure, taken or being loaded: the kind must be valid and the cell on the map
		[[nodiscard]] FCellBox BoxOfHeader(const FEntityHeader& Header) const;

		// The slot of the structure that has a cell at X, Y, or -1 off the map and where nothing stands
		[[nodiscard]] EntitySlot SlotAt(int32 X, int32 Y, int32 Level = 0) const;

		// Whether a structure stands: on the ground, or on a surface, rather than hanging on its links. A piece that may hang and is over a surface stands on it
		// whenever it is there, however it was built (the surface may have been built under it); it is not counted among the structures on the surface, so the surface
		// can be taken down while the piece has another way to a structure that stands. Without is a structure that is taken to be gone, which does not hold anything
		// up. The slot must be taken.
		[[nodiscard]] bool Stands(EntitySlot Slot, EntitySlot Without = -1) const;

		// Where a structure of a kind, with its box and facing, hands on: the cell outside its output port, or past the front edge of its box when it has none, at the
		// level of the port, with the direction the item goes through and the type of the port. False when that is off the map or the port is up or down.
		[[nodiscard]] static bool FindOutlet(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, int32& OutX, int32& OutY, int32& OutLevel, uint8& OutThrough, uint8& OutType);

		// AcceptsFrom for a structure that may not be placed yet: its kind, its box and its facing
		[[nodiscard]] bool AcceptsFromDef(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, int32 X, int32 Y, int32 Level, uint8 FromDirection, uint8 Type) const;

		// Whether a structure of a kind, with its box and facing, would be linked with the structure in Other: it would hand on to it, or Other hands on to it
		[[nodiscard]] bool IsLinkedWith(const FStructureDef& Def, const FCellBox& Box, uint8 Facing, EntitySlot Other) const;

		// Whether a structure of a kind that hangs, put in a box with that facing, would be linked with any structure on the cells around the box: every structure that
		// is placed is supported, so a link to one is a way to a structure that stands
		[[nodiscard]] bool IsHeldAt(const FStructureDef& Def, const FCellBox& Box, uint8 Facing) const;

		// Whether Start reaches a structure that stands along links (in either direction), never passing through the structure Without. The search visits at most
		// SupportSearchBudget pieces, in a fixed order, and says no when that runs out, so what a removal costs is bounded and every peer reaches the same answer.
		[[nodiscard]] bool ReachesStanding(EntitySlot Start, EntitySlot Without) const;

		// Whether every structure of a world that was loaded reaches one that stands along its links, which are worked out by now
		[[nodiscard]] bool AreAllHeld() const;

		// The structure whose surface a box above the ground stands on, looked up in an index and the slots it lists: the one with the cell under the box's corner,
		// whose kind has a surface, whose top is at the box's bottom and whose footprint holds the whole footprint of the box. -1 when there is none, and for a box
		// on the ground.
		[[nodiscard]] EntitySlot FindSupport(const FChunkIndex& Index, const FEntities& Slots, const FCellBox& Box) const;

		// Whether the structure in Target takes items handed over from the cell next to it, X, Y (a cell of its box) by a port facing FromDirection (an EDirection) of
		// this type: yes when it has no input port, and otherwise only when one of its input ports is on that cell and faces back
		[[nodiscard]] bool AcceptsFrom(EntitySlot Target, int32 X, int32 Y, int32 Level, uint8 FromDirection, uint8 Type) const;

		// Works out which slot a structure hands on to: through its output port, or past the front of its box when it has none, to the structure on that cell if
		// it takes items from there
		void Relink(EntitySlot Slot);

		// Works out again what the structures around a box face, after a structure was placed or taken down on it: any of them may have faced it
		void RelinkAround(const FCellBox& Box);

		// The row of a structure's kind and its machine: the slot must be taken
		[[nodiscard]] const FStructureDef& DefOf(EntitySlot Slot) const { return Content.GetDef(Entities.Headers[Slot].Kind); }

		[[nodiscard]] const FMachineParams& MachineOf(EntitySlot Slot) const { return Content.GetMachine(DefOf(Slot)); }

		// The index in Stacks of the stack among Count stacks from First of a slot that an item would go into: the first of its kind with room under Limit, or else
		// the first empty one; -1 when there is none
		[[nodiscard]] int32 FindStack(EntitySlot Slot, int32 First, int32 Count, ItemIndex Item, uint8 Limit) const;

		// The stack of a taken slot that an item taken in from outside would go into, or -1: none when the machine does not take that item or it has no room
		[[nodiscard]] int32 InputStackFor(EntitySlot Slot, ItemIndex Item) const;

		// Whether every output stack of a machine that works has room for the amount its recipe makes
		[[nodiscard]] bool HasRoomForOutputs(EntitySlot Slot, const FMachineParams& Machine, const FRecipe& Recipe) const;

		// Whether every input stack of a machine that works holds the amount its recipe takes
		[[nodiscard]] bool HasInputs(EntitySlot Slot, const FRecipe& Recipe) const;

		// Puts one item on a stack found by one of the above, which is of that item or empty
		void Put(EntitySlot Slot, int32 Stack, ItemIndex Item);

		// The first stack of a machine that holds something it would hand on: the output stacks, or the input stacks when it has no output ones. -1 when empty.
		[[nodiscard]] int32 HandOnStack(EntitySlot Slot) const;

		// Whether the machine in Target takes this item now. A relay is judged apart from this, as the moves are collected.
		[[nodiscard]] bool TakesNow(EntitySlot Target, ItemIndex Item) const { return InputStackFor(Target, Item) >= 0; }

		// Hands the item to the machine in Target, which must take it
		void Give(EntitySlot Target, ItemIndex Item);

		void HandOn();

		void Work();

		// What the kinds are and do; immutable, with its hash taken once. Part of the hash and of the saves through that hash.
		FContent Content;
		uint64 ContentHash = 0;
		// How many stacks each slot keeps room for: the most any machine of the content has
		int32 Stride = 0;
		// The terrain: heights, the kind of ground and the resource of every cell; baked, immutable, and what TerrainHash is the hash of
		FTerrain Terrain;
		// Which slot stands on each cell: derived from the headers, so neither saved nor hashed
		FChunkIndex Chunks;
		FEntities Entities;
		uint64 TerrainHash = 0;

		// 0 when the terrain is the generated one, else its hash
		uint64 WorldId = 0;
		int32 SupportSearchBudget = DefaultSupportSearchBudget;
		// Scratch of the search for a structure that stands: which slots the current search has been to (a slot is marked with the number of the search), so a search
		// does not clear an array as big as the world. Neither state nor hashed.
		mutable TArray<uint32> SearchMarks;
		mutable uint32 SearchNumber = 0;
		// The sum of the slots' hashes with its cache and marks; mutable because Hash() is const and only refreshes a cache. Every write to a slot marks it.
		mutable FIncrementalHash EntityHash;
		FPcg32 Rng;
		uint32 Tick = 0;
		uint32 Placed = 0;
		uint32 Removed = 0;
		uint32 Refused = 0;
		uint32 Mined = 0;
		uint32 Delivered = 0;
		uint32 Produced = 0;
	};
} // namespace DFSim
