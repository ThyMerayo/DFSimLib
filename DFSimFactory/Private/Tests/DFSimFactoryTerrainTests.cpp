// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactorySimulation.h"
#include "Factory/FactoryTerrain.h"
#include "Replay/ByteStream.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_TERRAIN_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimTerrainDataTest, "DFSim.Factory.Terrain.Data", DFSIM_TERRAIN_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimTerrainPlaceTest, "DFSim.Factory.Terrain.Place", DFSIM_TERRAIN_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimTerrainSaveTest, "DFSim.Factory.Terrain.Save", DFSIM_TERRAIN_TEST_FLAGS)

namespace
{
	using namespace DFSim;

	// The kinds the content of these tests adds to the base game's: a chest 2 by 2 and a floor of one cell with a surface
	constexpr int32 TerrWideKind = 7;
	constexpr int32 TerrFloorKind = 8;

	FContent MakeTerrainContent()
	{
		FContent Content = FContent::MakeBase();
		FStructureDef Wide;
		Wide.Id = 7;
		Wide.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Wide.Width = 2;
		Wide.Depth = 2;
		Content.AddKind(Wide);
		FStructureDef Floor;
		Floor.Id = 8;
		Floor.Machine = Content.GetDef(static_cast<uint32>(EBuilding::Chest)).Machine;
		Floor.bSurface = true;
		Content.AddKind(Floor);
		return Content;
	}

	// Flat at 0 except a plateau at level 2 whose lattice points are 8 to 12 on both axes (so its cells are columns and rows 8 to 11), a cell at 5, 5 that is blocked
	// and ore at 20, 20
	FTerrain MakeHillTerrain()
	{
		FTerrain Terrain(FFactorySimulation::Width, FFactorySimulation::Height);
		for (int32 Y = 8; Y <= 12; ++Y)
		{
			for (int32 X = 8; X <= 12; ++X)
			{
				Terrain.Heights[Y * (Terrain.Width + 1) + X] = 2;
			}
		}
		Terrain.Kinds[5 * Terrain.Width + 5] = static_cast<uint8>(EGroundKind::Blocked);
		Terrain.Resources[20 * Terrain.Width + 20] = 1;
		return Terrain;
	}

	FCommand TerrPlace(int32 X, int32 Y, int32 Kind, int32 Level)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = 256 * Level;
		return Command;
	}

	constexpr int32 TerrChest = static_cast<int32>(EBuilding::Chest);
	constexpr int32 TerrMiner = static_cast<int32>(EBuilding::Miner);
} // namespace

bool FDFSimTerrainDataTest::RunTest(const FString& Parameters)
{
	// A flat world has no step, and a hill has
	const FTerrain Flat(8, 6);
	TestTrue(TEXT("Flat terrain is valid"), Flat.IsValid());
	TestEqual(TEXT("It is flat at level 0"), Flat.FlatHeight(0, 0, 8, 6), 0);
	TestEqual(TEXT("A hill is flat on its top"), MakeHillTerrain().FlatHeight(8, 8, 4, 4), 2);
	TestEqual(TEXT("But not over its edge"), MakeHillTerrain().FlatHeight(7, 8, 2, 1), -1);
	TestEqual(TEXT("The lowest point over its edge is the ground's"), MakeHillTerrain().LowestHeight(7, 8, 2, 1), 0);

	// What the prototype's world was: the same deposits for the same seed, and the world takes them
	const FTerrain Made = FTerrain::MakeGenerated(5, FFactorySimulation::Width, FFactorySimulation::Height, FFactorySimulation::DepositCount, FFactorySimulation::DepositRadius);
	TestTrue(TEXT("Generated terrain is valid"), Made.IsValid());
	int32 Ore = 0;
	for (const uint8 Resource : Made.Resources)
	{
		Ore += Resource;
	}
	TestTrue(TEXT("It has ore"), Ore > 0);
	FFactorySimulation Sim(5);
	bool bSame = true;
	for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
	{
		for (int32 X = 0; X < FFactorySimulation::Width; ++X)
		{
			bSame &= Sim.GetTile(X, Y).Ore == Made.ResourceAt(X, Y);
		}
	}
	TestTrue(TEXT("The world made from a seed has the generated ore"), bSame);
	TestEqual(TEXT("The same seed makes the same terrain"), FTerrain::MakeGenerated(5, 32, 32, 8, 2).Hash(), Made.Hash());
	TestNotEqual(TEXT("Another seed another"), FTerrain::MakeGenerated(6, 32, 32, 8, 2).Hash(), Made.Hash());

	// Every layer is in the hash, and the resources are not in the hash of the ground
	FTerrain Changed = Flat;
	const uint64 Base = Changed.Hash();
	Changed.Heights[3] = 1;
	TestNotEqual(TEXT("A height is hashed"), Changed.Hash(), Base);
	TestNotEqual(TEXT("And is the ground's"), Changed.HashGround(), Flat.HashGround());
	Changed = Flat;
	Changed.Kinds[2] = static_cast<uint8>(EGroundKind::Blocked);
	TestNotEqual(TEXT("A kind of ground is hashed"), Changed.Hash(), Base);
	Changed = Flat;
	Changed.Resources[2] = 1;
	TestNotEqual(TEXT("A resource is hashed"), Changed.Hash(), Base);
	TestEqual(TEXT("But it is not the ground's"), Changed.HashGround(), Flat.HashGround());

	// Bytes: a round trip, and everything that is not terrain refused
	const FTerrain Hill = MakeHillTerrain();
	FByteWriter Written;
	Hill.Save(Written);
	{
		FTerrain Back;
		FByteReader Reader(Written.Bytes.GetData(), Written.Bytes.Num());
		TestTrue(TEXT("The bytes load"), FTerrain::Load(Reader, Back));
		TestEqual(TEXT("To the same terrain"), Back.Hash(), Hill.Hash());
	}
	const auto Refused = [&](const TCHAR* What, const TArray<uint8>& Bytes) {
		FTerrain Out;
		FByteReader Reader(Bytes.GetData(), Bytes.Num());
		TestFalse(What, FTerrain::Load(Reader, Out));
		TestEqual(TEXT("And leaves nothing"), Out.Width, 0);
	};
	TArray<uint8> Bad = Written.Bytes;
	Bad.SetNum(Bad.Num() - 1);
	Refused(TEXT("Cut short"), Bad);
	Bad = Written.Bytes;
	Bad.Add(0);
	Refused(TEXT("With a byte after its end"), Bad);
	Bad = Written.Bytes;
	Bad[0] ^= 1;
	Refused(TEXT("Not terrain"), Bad);
	Bad = Written.Bytes;
	Bad[8] = 0xff; // the width, bytes 5 to 8: a size that is a lie
	Bad[7] = 0xff;
	Refused(TEXT("A size that is a lie"), Bad);
	Bad = Written.Bytes;
	Bad[13 + 1] = 0x80; // the high byte of the first height
	Refused(TEXT("A height under 0"), Bad);
	Bad = Written.Bytes;
	Bad[Bad.Num() - 2 * 32 * 32] = 2; // the first kind
	Refused(TEXT("A kind of ground that is none"), Bad);
	Bad = Written.Bytes;
	Bad[Bad.Num() - 1] = 2; // the last resource
	Refused(TEXT("A resource that is none"), Bad);

	FTerrain Wrong = Flat;
	Wrong.Heights.Pop();
	TestFalse(TEXT("Layers of the wrong size are not valid"), Wrong.IsValid());
	Wrong = Flat;
	Wrong.Heights[0] = MaxLevels;
	TestFalse(TEXT("Nor a height at the build height"), Wrong.IsValid());
	return true;
}

bool FDFSimTerrainPlaceTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeTerrainContent();
	FFactorySimulation Sim(1, Content, MakeHillTerrain());
	TestEqual(TEXT("The world has that terrain"), Sim.GetTerrain().Hash(), MakeHillTerrain().Hash());

	// Ground that cannot be built on
	TestTrue(TEXT("Not on blocked ground"), Sim.Apply(TerrPlace(5, 5, TerrChest, 0)) == EFactoryResult::Unbuildable);
	TestTrue(TEXT("Nor with one cell of the box on it"), Sim.Apply(TerrPlace(4, 4, TerrWideKind, 0)) == EFactoryResult::Unbuildable);
	TestTrue(TEXT("Beside it is fine"), Sim.Apply(TerrPlace(6, 5, TerrChest, 0)) == EFactoryResult::Done);

	// A plateau: the ground is at level 2, a structure on it is at level 2, and level 0 is below the ground
	TestTrue(TEXT("A chest on the plateau, at its level"), Sim.Apply(TerrPlace(9, 9, TerrChest, 2)) == EFactoryResult::Done);
	TestEqual(TEXT("It is at level 2"), static_cast<int32>(Sim.GetBox(Sim.FindAt(9, 9, 2).Index).Corner.Level), 2);
	TestEqual(TEXT("Found there and not at level 0"), Sim.FindAt(9, 9, 0).Index, static_cast<EntitySlot>(-1));
	TestEqual(TEXT("On the ground, so it stands on nothing"), Sim.GetParent(Sim.FindAt(9, 9, 2).Index), static_cast<EntitySlot>(-1));
	TestTrue(TEXT("Level 0 on the plateau is under the ground"), Sim.Apply(TerrPlace(10, 10, TerrChest, 0)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("And level 1 too"), Sim.Apply(TerrPlace(10, 10, TerrChest, 1)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("A box wholly on the plateau"), Sim.Apply(TerrPlace(10, 10, TerrWideKind, 2)) == EFactoryResult::Done);
	TestTrue(TEXT("The flat ground is still level 0 where the plateau is not"), Sim.Apply(TerrPlace(15, 15, TerrChest, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("And level 2 there has nothing to stand on"), Sim.Apply(TerrPlace(16, 16, TerrChest, 2)) == EFactoryResult::Unsupported);

	// A footprint with a step in it is not flat
	TestTrue(TEXT("A box over the edge of the plateau"), Sim.Apply(TerrPlace(7, 8, TerrWideKind, 0)) == EFactoryResult::NotFlat);
	TestTrue(TEXT("A cell at the edge of it, at the lowest level"), Sim.Apply(TerrPlace(7, 8, TerrChest, 0)) == EFactoryResult::NotFlat);
	TestTrue(TEXT("The edge cell at the level of the top is not flat ground either"), Sim.Apply(TerrPlace(7, 8, TerrChest, 2)) == EFactoryResult::Unsupported);
	TestTrue(TEXT("Nothing was built by any of them"), Sim.CountBuildings() == 4);

	// A surface on the plateau is a surface at level 2 and what stands on it at level 3
	TestTrue(TEXT("A floor on the plateau"), Sim.Apply(TerrPlace(8, 8, TerrFloorKind, 2)) == EFactoryResult::Done);
	TestTrue(TEXT("A chest on it"), Sim.Apply(TerrPlace(8, 8, TerrChest, 3)) == EFactoryResult::Done);
	TestEqual(TEXT("It stands on the floor"), Sim.GetParent(Sim.FindAt(8, 8, 3).Index), Sim.FindAt(8, 8, 2).Index);

	// Ore is where the resource layer says, as it was
	TestTrue(TEXT("A miner on ore"), Sim.Apply(TerrPlace(20, 20, TerrMiner, 0)) == EFactoryResult::Done);
	TestTrue(TEXT("A miner off it"), Sim.Apply(TerrPlace(21, 20, TerrMiner, 0)) == EFactoryResult::NeedsOre);
	TestTrue(TEXT("A miner on a plateau has no ore under it either"), Sim.Apply(TerrPlace(11, 9, TerrMiner, 2)) == EFactoryResult::NeedsOre);
	TestEqual(TEXT("The incremental hash matches"), Sim.Hash(), Sim.HashFromScratch());
	return true;
}

bool FDFSimTerrainSaveTest::RunTest(const FString& Parameters)
{
	const FContent Content = MakeTerrainContent();
	FFactorySimulation Sim(1, Content, MakeHillTerrain());
	const FCommand Builds[] = { TerrPlace(6, 5, TerrChest, 0), TerrPlace(9, 9, TerrChest, 2), TerrPlace(8, 8, TerrFloorKind, 2), TerrPlace(8, 8, TerrChest, 3),
		TerrPlace(20, 20, TerrMiner, 0) };
	Sim.Step(Builds, UE_ARRAY_COUNT(Builds));
	TestEqual(TEXT("Five structures stand"), Sim.CountBuildings(), 5);

	FByteWriter Saved;
	Sim.Save(Saved);
	FFactorySimulation Same(9, Content, MakeHillTerrain());
	FByteReader Reader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	TestTrue(TEXT("A world on a hill loads onto the same hill"), Same.Load(Reader));
	TestEqual(TEXT("With the same hash"), Same.Hash(), Sim.Hash());
	TestEqual(TEXT("The chest on the plateau is at its level"), static_cast<int32>(Same.GetBox(Same.FindAt(9, 9, 2).Index).Corner.Level), 2);
	TestEqual(TEXT("And the one on the floor stands on it"), Same.GetParent(Same.FindAt(8, 8, 3).Index), Same.FindAt(8, 8, 2).Index);

	// Not onto other ground: flat, or with another cell blocked
	FFactorySimulation Flat(9, Content, FTerrain(FFactorySimulation::Width, FFactorySimulation::Height));
	FByteReader FlatReader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	TestFalse(TEXT("A hill does not load onto flat ground"), Flat.Load(FlatReader));
	FTerrain Other = MakeHillTerrain();
	Other.Kinds[0] = static_cast<uint8>(EGroundKind::Blocked);
	FFactorySimulation Another(9, Content, Other);
	FByteReader OtherReader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	TestFalse(TEXT("Nor onto ground with another kind in it"), Another.Load(OtherReader));

	// Another seed with the same ground is the same ground, and takes the saved ore: the ore is state
	FTerrain Mined = MakeHillTerrain();
	Mined.Resources[20 * Mined.Width + 20] = 0;
	Mined.Resources[3] = 1;
	FFactorySimulation Moved(9, Content, Mined);
	FByteReader MovedReader(Saved.Bytes.GetData(), Saved.Bytes.Num());
	TestTrue(TEXT("Other resources on the same ground take the saved ones"), Moved.Load(MovedReader));
	TestEqual(TEXT("And have the saved world's hash"), Moved.Hash(), Sim.Hash());
	TestEqual(TEXT("The miner has its ore"), static_cast<int32>(Moved.GetTile(20, 20).Ore), 1);
	TestEqual(TEXT("And the other is gone"), static_cast<int32>(Moved.GetTile(3, 0).Ore), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
