// Copyright Diego Merayo Merayo. All Rights Reserved

#pragma once

#include "CoreMinimal.h"

namespace DFSim
{
	// The integer types the factory's state and tables are made of, named for what they hold. They are plain aliases: the compiler does not tell them apart,
	// but the code says what a number is, and the width of one thing can be changed in one place.

	// The permanent id of an item or of a kind, as the content tables and the saves name them: the pack it comes from and its number in that pack. Never
	// reused, never renumbered, and the number is never 0. The base game is pack 0, and a mod has a random 64-bit pack id made when the mod is created.
	using PackId = uint64;
	using ItemId = uint16;
	using KindId = uint16;

	// The runtime index of an item or of a kind: its position in the table of the content, counting from 1, so 0 means none. What the state, the commands and
	// the parameters hold.
	using ItemIndex = uint16;
	using KindIndex = uint16;

	// How many items there are in one stack
	using ItemCount = uint16;

	// A row of a table of component parameters, or -1 for none
	using ParamRow = int16;

	// A slot of the arrays of entities, or -1 for none
	using EntitySlot = int32;

	// A cell of the grid, row by row, or -1 for none
	using GridCell = int32;

	// The player a structure belongs to, as the lockstep layer numbers them
	using PlayerIndex = uint16;
} // namespace DFSim
