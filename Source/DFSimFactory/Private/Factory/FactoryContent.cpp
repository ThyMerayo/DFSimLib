// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Factory/FactoryContent.h"

namespace DFSim
{
	namespace
	{
		// Whether the ports of a kind are what the simulation can link: few enough, each on the face of the box it points out of, of a type that exists, none twice
		// and at most one that hands on
		bool ArePortsFine(const FStructureDef& Def)
		{
			if (Def.NumPorts > MaxPorts)
			{
				return false;
			}
			int32 Outputs = 0;
			for (int32 Index = 0; Index < Def.NumPorts; ++Index)
			{
				const FPortDef& Port = Def.Ports[Index];
				if (Port.X >= Def.Width || Port.Y >= Def.Depth || Port.Level >= Def.Height || Port.Direction >= static_cast<uint8>(EPortDirection::Count)
					|| Port.Type >= static_cast<uint8>(EPortType::Count))
				{
					return false;
				}
				bool bOnFace = false;
				switch (static_cast<EPortDirection>(Port.Direction))
				{
					case EPortDirection::East:
						bOnFace = Port.X == Def.Width - 1;
						break;
					case EPortDirection::North:
						bOnFace = Port.Y == 0;
						break;
					case EPortDirection::West:
						bOnFace = Port.X == 0;
						break;
					case EPortDirection::South:
						bOnFace = Port.Y == Def.Depth - 1;
						break;
					case EPortDirection::Up:
						bOnFace = Port.Level == Def.Height - 1;
						break;
					default:
						bOnFace = Port.Level == 0;
						break;
				}
				if (!bOnFace)
				{
					return false;
				}
				Outputs += Port.bOutput ? 1 : 0;
				for (int32 Other = 0; Other < Index; ++Other)
				{
					const FPortDef& Before = Def.Ports[Other];
					if (Before.X == Port.X && Before.Y == Port.Y && Before.Level == Port.Level && Before.Direction == Port.Direction)
					{
						return false;
					}
				}
			}
			return Outputs <= 1;
		}

		// Whether a kind that hangs climbs no steeper than 1 rise to 2 run: from every input port to the output, on the horizontal faces, the levels it rises or falls by
		// at most half the cells the box is crossed in (the run counts the cell of each port)
		bool IsSlopeFine(const FStructureDef& Def)
		{
			if (!Def.bHanging)
			{
				return true;
			}
			for (int32 Index = 0; Index < Def.NumPorts; ++Index)
			{
				const FPortDef& In = Def.Ports[Index];
				if (In.bOutput || In.Direction >= 4)
				{
					continue;
				}
				for (int32 Other = 0; Other < Def.NumPorts; ++Other)
				{
					const FPortDef& Out = Def.Ports[Other];
					if (!Out.bOutput || Out.Direction >= 4)
					{
						continue;
					}
					const int32 Rise = Out.Level > In.Level ? Out.Level - In.Level : In.Level - Out.Level;
					const int32 RunX = Out.X > In.X ? Out.X - In.X : In.X - Out.X;
					const int32 RunY = Out.Y > In.Y ? Out.Y - In.Y : In.Y - Out.Y;
					if (Rise * 2 > RunX + RunY + 1)
					{
						return false;
					}
				}
			}
			return true;
		}
	} // namespace

	FPlacedPort PlacePort(const FStructureDef& Def, const FPortDef& Port, int32 CornerX, int32 CornerY, uint8 Facing)
	{
		const int32 Width = Def.Width;
		const int32 Depth = Def.Depth;
		const int32 LocalX = Port.X;
		const int32 LocalY = Port.Y;
		int32 X = LocalX;
		int32 Y = LocalY;
		// Facing is an EDirection: 0 east, 1 north, 2 west, 3 south
		switch (Facing)
		{
			case 0:
				break;
			case 1:
				X = LocalY;
				Y = Width - 1 - LocalX;
				break;
			case 2:
				X = Width - 1 - LocalX;
				Y = Depth - 1 - LocalY;
				break;
			default:
				X = Depth - 1 - LocalY;
				Y = LocalX;
				break;
		}
		FPlacedPort Placed;
		Placed.Cell.X = static_cast<int16>(CornerX + X);
		Placed.Cell.Y = static_cast<int16>(CornerY + Y);
		Placed.Cell.Level = Port.Level;
		Placed.Direction = Port.Direction < 4 ? static_cast<uint8>((Port.Direction + Facing) % 4) : Port.Direction;
		return Placed;
	}

	FContent FContent::MakeBase()
	{
		FContent Content;
		FItemDef Ore;
		Ore.Id = static_cast<ItemId>(EItem::Ore);
		Ore.StackSize = 100;
		(void)Content.AddItem(Ore);
		FItemDef Plate;
		Plate.Id = static_cast<ItemId>(EItem::Plate);
		Plate.StackSize = 100;
		(void)Content.AddItem(Plate);
		FItemDef Gear;
		Gear.Id = static_cast<ItemId>(EItem::Gear);
		Gear.StackSize = 100;
		(void)Content.AddItem(Gear);

		// A miner makes an ore in 16 ticks out of nothing; a furnace makes a plate out of an ore in 32; an assembler makes a gear out of an ore and two plates
		// in 48
		FRecipe MineOre;
		MineOre.Ticks = 16;
		MineOre.NumOutputs = 1;
		MineOre.Outputs[0].Item = static_cast<ItemIndex>(EItem::Ore);
		MineOre.Outputs[0].Amount = 1;
		const int32 MineOreRow = Content.AddRecipe(MineOre);
		FRecipe SmeltPlate;
		SmeltPlate.Ticks = 32;
		SmeltPlate.NumInputs = 1;
		SmeltPlate.Inputs[0].Item = static_cast<ItemIndex>(EItem::Ore);
		SmeltPlate.Inputs[0].Amount = 1;
		SmeltPlate.NumOutputs = 1;
		SmeltPlate.Outputs[0].Item = static_cast<ItemIndex>(EItem::Plate);
		SmeltPlate.Outputs[0].Amount = 1;
		const int32 SmeltPlateRow = Content.AddRecipe(SmeltPlate);
		FRecipe AssembleGear;
		AssembleGear.Ticks = 48;
		AssembleGear.NumInputs = 2;
		AssembleGear.Inputs[0].Item = static_cast<ItemIndex>(EItem::Ore);
		AssembleGear.Inputs[0].Amount = 1;
		AssembleGear.Inputs[1].Item = static_cast<ItemIndex>(EItem::Plate);
		AssembleGear.Inputs[1].Amount = 2;
		AssembleGear.NumOutputs = 1;
		AssembleGear.Outputs[0].Item = static_cast<ItemIndex>(EItem::Gear);
		AssembleGear.Outputs[0].Amount = 1;
		const int32 AssembleGearRow = Content.AddRecipe(AssembleGear);

		// A belt holds one item of any kind and hands it on every 4 ticks
		FMachineParams BeltMachine;
		BeltMachine.InputSlots = 1;
		BeltMachine.InputLimit = 1;
		BeltMachine.HandOnInterval = 4;
		const int32 BeltRow = Content.AddMachine(BeltMachine);

		// A miner works the first recipe, holds one ore and hands it on at once when it can
		FMachineParams MinerMachine;
		MinerMachine.OutputSlots = 1;
		MinerMachine.OutputLimit = 1;
		MinerMachine.Recipe = static_cast<ParamRow>(MineOreRow);
		MinerMachine.HandOnInterval = 1;
		const int32 MinerRow = Content.AddMachine(MinerMachine);

		// A furnace works the second recipe, takes up to 4 ore and holds up to 4 plates, which it hands on every 4 ticks
		FMachineParams FurnaceMachine;
		FurnaceMachine.InputSlots = 1;
		FurnaceMachine.InputLimit = 4;
		FurnaceMachine.OutputSlots = 1;
		FurnaceMachine.OutputLimit = 4;
		FurnaceMachine.Recipe = static_cast<ParamRow>(SmeltPlateRow);
		FurnaceMachine.HandOnInterval = 4;
		const int32 FurnaceRow = Content.AddMachine(FurnaceMachine);

		// A chest takes any item into 8 stacks and keeps it
		FMachineParams ChestMachine;
		ChestMachine.InputSlots = 8;
		const int32 ChestRow = Content.AddMachine(ChestMachine);

		// An assembler works the third recipe, takes up to 4 ore and up to 4 plates, which is two batches, and holds up to 4 gears, which it hands on every 4
		// ticks
		FMachineParams AssemblerMachine;
		AssemblerMachine.InputSlots = 2;
		AssemblerMachine.InputLimit = 4;
		AssemblerMachine.OutputSlots = 1;
		AssemblerMachine.OutputLimit = 4;
		AssemblerMachine.Recipe = static_cast<ParamRow>(AssembleGearRow);
		AssemblerMachine.HandOnInterval = 4;
		const int32 AssemblerRow = Content.AddMachine(AssemblerMachine);

		FStructureDef Belt;
		Belt.Id = static_cast<KindId>(EBuilding::Belt);
		Belt.Machine = static_cast<ParamRow>(BeltRow);
		// A belt is a conduit: it is held by its links where nothing stands under it
		Belt.bHanging = true;
		(void)Content.AddKind(Belt);
		FStructureDef Miner;
		Miner.Id = static_cast<KindId>(EBuilding::Miner);
		Miner.bRequiresOre = true;
		Miner.Machine = static_cast<ParamRow>(MinerRow);
		(void)Content.AddKind(Miner);
		FStructureDef Furnace;
		Furnace.Id = static_cast<KindId>(EBuilding::Furnace);
		Furnace.Machine = static_cast<ParamRow>(FurnaceRow);
		(void)Content.AddKind(Furnace);
		FStructureDef Chest;
		Chest.Id = static_cast<KindId>(EBuilding::Chest);
		Chest.Machine = static_cast<ParamRow>(ChestRow);
		(void)Content.AddKind(Chest);
		FStructureDef Assembler;
		Assembler.Id = static_cast<KindId>(EBuilding::Assembler);
		Assembler.Machine = static_cast<ParamRow>(AssemblerRow);
		(void)Content.AddKind(Assembler);

		// A floor does nothing: its machine holds one item and hands none on. What it is for is its surface, three cells by three and a level tall.
		FMachineParams FloorMachine;
		FloorMachine.InputSlots = 1;
		FloorMachine.InputLimit = 1;
		const int32 FloorRow = Content.AddMachine(FloorMachine);
		FStructureDef Floor;
		Floor.Id = static_cast<KindId>(EBuilding::Floor);
		Floor.Machine = static_cast<ParamRow>(FloorRow);
		Floor.Width = 3;
		Floor.Depth = 3;
		Floor.Height = 1;
		Floor.bSurface = true;
		(void)Content.AddKind(Floor);
		return Content;
	}

	namespace
	{
		// Whether an id comes after another: by pack, and then by the number in the pack
		bool IsAfter(PackId Pack, uint32 Id, PackId Previous, uint32 PreviousId)
		{
			return Pack > Previous || (Pack == Previous && Id > PreviousId);
		}
	} // namespace

	uint32 FContent::FindItemById(PackId Pack, uint32 Id) const
	{
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			if (Items[Index].Pack == Pack && Items[Index].Id == Id)
			{
				return static_cast<uint32>(Index) + 1;
			}
		}
		return 0;
	}

	int32 FContent::MaxStacks() const
	{
		int32 Most = 0;
		for (int32 Index = 0; Index < Machines.Num(); ++Index)
		{
			Most = Machines[Index].Stacks() > Most ? Machines[Index].Stacks() : Most;
		}
		return Most;
	}

	ItemIndex FContent::BoundItem(const FMachineParams& Machine, int32 Index) const
	{
		const FRecipe* Recipe = GetRecipe(Machine);
		if (Recipe == nullptr)
		{
			return 0;
		}
		return Index < Machine.InputSlots ? Recipe->Inputs[Index].Item : Recipe->Outputs[Index - Machine.InputSlots].Item;
	}

	uint32 FContent::FindById(PackId Pack, uint32 Id) const
	{
		for (int32 Index = 0; Index < Defs.Num(); ++Index)
		{
			if (Defs[Index].Pack == Pack && Defs[Index].Id == Id)
			{
				return static_cast<uint32>(Index) + 1;
			}
		}
		return 0;
	}

	TArray<PackId> FContent::Packs() const
	{
		// Written with the plainest of the array's functions, since the simulation also builds outside the engine
		TArray<PackId> Out;
		const auto Include = [&Out](PackId Pack) {
			for (int32 Index = 0; Index < Out.Num(); ++Index)
			{
				if (Out[Index] == Pack)
				{
					return;
				}
			}
			(void)Out.Add(Pack);
			for (int32 Index = Out.Num() - 1; Index > 0 && Out[Index] < Out[Index - 1]; --Index)
			{
				const PackId Moved = Out[Index];
				Out[Index] = Out[Index - 1];
				Out[Index - 1] = Moved;
			}
		};
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			Include(Items[Index].Pack);
		}
		for (int32 Index = 0; Index < Defs.Num(); ++Index)
		{
			Include(Defs[Index].Pack);
		}
		return Out;
	}

	EContentError FContent::Validate() const
	{
		if (Defs.Num() == 0 || Defs.Num() > 255)
		{
			return EContentError::NoKinds;
		}
		// Items are held in 16 bits, and a stack of none could never hold the item it was made for
		if (Items.Num() > 65535)
		{
			return EContentError::BadItem;
		}
		// A save names a pack by one byte
		if (Packs().Num() > 255)
		{
			return EContentError::TooManyPacks;
		}
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			if (Items[Index].Id == 0 || Items[Index].StackSize == 0)
			{
				return EContentError::BadItem;
			}
			if (Index > 0 && !IsAfter(Items[Index].Pack, Items[Index].Id, Items[Index - 1].Pack, Items[Index - 1].Id))
			{
				return EContentError::BadItem;
			}
		}
		for (int32 Index = 0; Index < Defs.Num(); ++Index)
		{
			const FStructureDef& Def = Defs[Index];
			if (Def.Id == 0)
			{
				return EContentError::BadId;
			}
			if (Index > 0 && !IsAfter(Def.Pack, Def.Id, Defs[Index - 1].Pack, Defs[Index - 1].Id))
			{
				return EContentError::IdsNotAscending;
			}
			if (Def.Machine < -1 || Def.Machine >= Machines.Num())
			{
				return EContentError::BadReference;
			}
			if (Def.Machine < 0)
			{
				return EContentError::NoMachine;
			}
			if (Def.Width < 1 || Def.Width > CellsPerChunk || Def.Depth < 1 || Def.Depth > CellsPerChunk || Def.Height < 1 || Def.Height > MaxBoxHeight)
			{
				return EContentError::BadSize;
			}
			if (!ArePortsFine(Def))
			{
				return EContentError::BadPort;
			}
			if (Def.bHanging && Def.bSurface)
			{
				return EContentError::BadStacking;
			}
			if (!IsSlopeFine(Def))
			{
				return EContentError::BadSlope;
			}
		}
		for (int32 Index = 0; Index < Recipes.Num(); ++Index)
		{
			if (!IsRecipeFine(Recipes[Index]))
			{
				return EContentError::BadRecipe;
			}
		}
		for (int32 Index = 0; Index < Machines.Num(); ++Index)
		{
			const FMachineParams& Machine = Machines[Index];
			if (Machine.Stacks() == 0 || (Machine.InputSlots == 0 && Machine.InputLimit != 0) || (Machine.OutputSlots == 0 && Machine.OutputLimit != 0))
			{
				return EContentError::BadParameter;
			}
			if (Machine.Recipe < -1 || Machine.Recipe >= Recipes.Num())
			{
				return EContentError::BadReference;
			}
			if (Machine.Recipe < 0)
			{
				// Nothing is made, so there is no output to hold
				if (Machine.OutputSlots != 0)
				{
					return EContentError::BadParameter;
				}
				continue;
			}
			const FRecipe& Recipe = Recipes[Machine.Recipe];
			if (Machine.InputSlots != Recipe.NumInputs || Machine.OutputSlots != Recipe.NumOutputs)
			{
				return EContentError::BadParameter;
			}
			// A stack that cannot hold the amount of its line is a batch that can never start, or never finish
			for (int32 Line = 0; Line < Recipe.NumInputs; ++Line)
			{
				if (Recipe.Inputs[Line].Amount > StackLimit(Recipe.Inputs[Line].Item, Machine.InputLimit))
				{
					return EContentError::BadParameter;
				}
			}
			for (int32 Line = 0; Line < Recipe.NumOutputs; ++Line)
			{
				if (Recipe.Outputs[Line].Amount > StackLimit(Recipe.Outputs[Line].Item, Machine.OutputLimit))
				{
					return EContentError::BadParameter;
				}
			}
		}
		return EContentError::None;
	}

	uint64 FContent::Hash() const
	{
		FStateHasher Hasher;
		Hasher.AddU32(static_cast<uint32>(Items.Num()));
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			Hasher.AddU64(Items[Index].Pack);
			Hasher.AddU16(Items[Index].Id);
			Hasher.AddU16(Items[Index].StackSize);
		}
		Hasher.AddU32(static_cast<uint32>(Defs.Num()));
		for (int32 Index = 0; Index < Defs.Num(); ++Index)
		{
			const FStructureDef& Def = Defs[Index];
			Hasher.AddU64(Def.Pack);
			Hasher.AddU16(Def.Id);
			Hasher.AddU8(Def.bRequiresOre ? 1 : 0);
			Hasher.AddU8(Def.bSurface ? 1 : 0);
			Hasher.AddU8(Def.bHanging ? 1 : 0);
			Hasher.AddI32(Def.Machine);
			Hasher.AddU8(Def.Width);
			Hasher.AddU8(Def.Depth);
			Hasher.AddU8(Def.Height);
			Hasher.AddU8(Def.NumPorts);
			for (int32 Port = 0; Port < MaxPorts; ++Port)
			{
				const FPortDef& Def2 = Def.Ports[Port];
				Hasher.AddU8(Def2.X);
				Hasher.AddU8(Def2.Y);
				Hasher.AddU8(Def2.Level);
				Hasher.AddU8(Def2.Direction);
				Hasher.AddU8(Def2.Type);
				Hasher.AddU8(Def2.bOutput ? 1 : 0);
			}
		}
		Hasher.AddU32(static_cast<uint32>(Recipes.Num()));
		for (int32 Index = 0; Index < Recipes.Num(); ++Index)
		{
			const FRecipe& Recipe = Recipes[Index];
			Hasher.AddU8(Recipe.Ticks);
			Hasher.AddU8(Recipe.NumInputs);
			Hasher.AddU8(Recipe.NumOutputs);
			for (int32 Line = 0; Line < MaxRecipeItems; ++Line)
			{
				Hasher.AddU16(Recipe.Inputs[Line].Item);
				Hasher.AddU8(Recipe.Inputs[Line].Amount);
			}
			for (int32 Line = 0; Line < MaxRecipeItems; ++Line)
			{
				Hasher.AddU16(Recipe.Outputs[Line].Item);
				Hasher.AddU8(Recipe.Outputs[Line].Amount);
			}
		}
		Hasher.AddU32(static_cast<uint32>(Machines.Num()));
		for (int32 Index = 0; Index < Machines.Num(); ++Index)
		{
			const FMachineParams& Machine = Machines[Index];
			Hasher.AddU8(Machine.InputSlots);
			Hasher.AddU8(Machine.InputLimit);
			Hasher.AddU8(Machine.OutputSlots);
			Hasher.AddU8(Machine.OutputLimit);
			Hasher.AddI32(Machine.Recipe);
			Hasher.AddU8(Machine.HandOnInterval);
		}
		return Hasher.Finish();
	}

	bool FContent::IsRecipeFine(const FRecipe& Recipe) const
	{
		if (Recipe.Ticks < 2 || Recipe.NumInputs > MaxRecipeItems || Recipe.NumOutputs == 0 || Recipe.NumOutputs > MaxRecipeItems)
		{
			return false;
		}
		return AreLinesFine(Recipe.Inputs, Recipe.NumInputs) && AreLinesFine(Recipe.Outputs, Recipe.NumOutputs);
	}

	bool FContent::AreLinesFine(const FRecipeItem* Lines, int32 Count) const
	{
		for (int32 Line = 0; Line < Count; ++Line)
		{
			if (!IsItem(Lines[Line].Item) || Lines[Line].Amount == 0)
			{
				return false;
			}
			for (int32 Other = 0; Other < Line; ++Other)
			{
				if (Lines[Other].Item == Lines[Line].Item)
				{
					return false;
				}
			}
		}
		return true;
	}
} // namespace DFSim
