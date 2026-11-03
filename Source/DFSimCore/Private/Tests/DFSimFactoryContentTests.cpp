// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Factory/FactoryContent.h"
#include "Factory/FactorySimulation.h"
#include "Snapshot/Snapshot.h"

#if WITH_DEV_AUTOMATION_TESTS

#define DFSIM_CONTENT_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace DFSim::Tests::ContentTests
{
	// The runtime indices and the ids of the items of MakeCustom, which are not the same
	constexpr uint32 OreItem = 1;
	constexpr uint32 PlateItem = 2;
	constexpr int32 OreId = 10;
	constexpr int32 PlateId = 20;

	// The runtime indices of the kinds of MakeCustom, in the order they are added
	constexpr int32 FastBelt = 1;
	constexpr int32 SmallChest = 2;
	constexpr int32 DrillKind = 3;
	constexpr int32 Crusher = 4;
	constexpr int32 BigChest = 5;
	constexpr int32 SlowBelt = 6;
	constexpr int32 SlowBeltId = 7;
	constexpr int32 PairChest = 7;
	constexpr int32 PairChestId = 8;

	// Content that is not the base: ore that stacks to two and plates to three, a belt that moves every tick, a chest with one stack, a miner that works every
	// second tick, a producer that turns plates into ore in three ticks, a chest with four stacks, a belt as slow as the base one, with an id that is not its
	// index, and a chest with two stacks
	FContent MakeCustom()
	{
		FContent Content;
		FItemDef OreDef;
		OreDef.Id = OreId;
		OreDef.StackSize = 2;
		(void)Content.AddItem(OreDef);
		FItemDef PlateDef;
		PlateDef.Id = PlateId;
		PlateDef.StackSize = 3;
		(void)Content.AddItem(PlateDef);
		FConduitParams FastParams;
		FastParams.Interval = 1;
		const int32 Fast = Content.AddConduit(FastParams);
		FConduitParams SlowParams;
		SlowParams.Interval = 4;
		const int32 Slow = Content.AddConduit(SlowParams);
		FStorageParams SmallParams;
		SmallParams.Slots = 1;
		const int32 Small = Content.AddStorage(SmallParams);
		FStorageParams BigParams;
		BigParams.Slots = 4;
		const int32 Big = Content.AddStorage(BigParams);
		FStorageParams PairParams;
		PairParams.Slots = 2;
		const int32 Pair = Content.AddStorage(PairParams);
		FProducerParams CrusherParams;
		CrusherParams.Input = static_cast<uint16>(PlateItem);
		CrusherParams.Output = static_cast<uint16>(OreItem);
		CrusherParams.Ticks = 3;
		CrusherParams.InputMax = 2;
		CrusherParams.OutputMax = 1;
		CrusherParams.OutputInterval = 1;
		const int32 Crush = Content.AddProducer(CrusherParams);
		FMinerParams DrillParams;
		DrillParams.Item = static_cast<uint16>(OreItem);
		DrillParams.Interval = 2;
		const int32 Drill = Content.AddMiner(DrillParams);

		FStructureDef Def;
		Def.Id = 1;
		Def.Conduit = static_cast<int16>(Fast);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = 2;
		Def.Storage = static_cast<int16>(Small);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = 3;
		Def.bRequiresOre = true;
		Def.Miner = static_cast<int16>(Drill);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = 4;
		Def.Producer = static_cast<int16>(Crush);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = 5;
		Def.Storage = static_cast<int16>(Big);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = SlowBeltId;
		Def.Conduit = static_cast<int16>(Slow);
		(void)Content.AddKind(Def);
		Def = FStructureDef();
		Def.Id = 8;
		Def.Storage = static_cast<int16>(Pair);
		(void)Content.AddKind(Def);
		return Content;
	}

	FCommand PlaceKind(int32 X, int32 Y, int32 Kind)
	{
		FCommand Command;
		Command.Type = static_cast<uint16>(EFactoryCommand::Place);
		Command.Args[0] = X;
		Command.Args[1] = Y;
		Command.Args[2] = Kind;
		Command.Args[3] = static_cast<int32>(EDirection::East);
		return Command;
	}

	// The first row with Length cells in a row that have no ore
	bool FindBareRun(const FFactorySimulation& Sim, int32 Length, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X + Length <= FFactorySimulation::Width; ++X)
			{
				bool bBare = true;
				for (int32 Offset = 0; Offset < Length; ++Offset)
				{
					bBare = bBare && Sim.GetTile(X + Offset, Y).Ore == 0;
				}
				if (bBare)
				{
					OutX = X;
					OutY = Y;
					return true;
				}
			}
		}
		return false;
	}

	// An ore cell with a cell after it to the east
	bool FindOreWithRoom(const FFactorySimulation& Sim, int32& OutX, int32& OutY)
	{
		for (int32 Y = 0; Y < FFactorySimulation::Height; ++Y)
		{
			for (int32 X = 0; X + 1 < FFactorySimulation::Width; ++X)
			{
				if (Sim.GetTile(X, Y).Ore != 0)
				{
					OutX = X;
					OutY = Y;
					return true;
				}
			}
		}
		return false;
	}

	void StepTicks(FFactorySimulation& Sim, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			Sim.Step(nullptr, 0);
		}
	}

	FStructureDef OnlyConduit()
	{
		FStructureDef Def;
		Def.Id = 1;
		Def.Conduit = 0;
		return Def;
	}

	FContent WithConduit(uint8 Interval)
	{
		FContent Content;
		FConduitParams Params;
		Params.Interval = Interval;
		(void)Content.AddConduit(Params);
		(void)Content.AddKind(OnlyConduit());
		return Content;
	}

	// The items of the base content, for tables that need some
	void AddBaseItems(FContent& Content)
	{
		FItemDef Ore;
		Ore.Id = 1;
		(void)Content.AddItem(Ore);
		FItemDef Plate;
		Plate.Id = 2;
		(void)Content.AddItem(Plate);
	}

	FContent WithStorage(uint8 Slots)
	{
		FContent Content;
		FStorageParams Params;
		Params.Slots = Slots;
		(void)Content.AddStorage(Params);
		FStructureDef Def;
		Def.Id = 1;
		Def.Storage = 0;
		(void)Content.AddKind(Def);
		return Content;
	}

	FContent WithProducer(const FProducerParams& Params)
	{
		FContent Content;
		AddBaseItems(Content);
		(void)Content.AddProducer(Params);
		FStructureDef Def;
		Def.Id = 1;
		Def.Producer = 0;
		(void)Content.AddKind(Def);
		return Content;
	}

	FContent WithMiner(const FMinerParams& Params)
	{
		FContent Content;
		AddBaseItems(Content);
		(void)Content.AddMiner(Params);
		FStructureDef Def;
		Def.Id = 1;
		Def.Miner = 0;
		(void)Content.AddKind(Def);
		return Content;
	}

	FProducerParams FineProducer()
	{
		FProducerParams Params;
		Params.Input = static_cast<ItemIndex>(EItem::Ore);
		Params.Output = static_cast<ItemIndex>(EItem::Plate);
		Params.Ticks = 2;
		Params.InputMax = 1;
		Params.OutputMax = 1;
		Params.OutputInterval = 1;
		return Params;
	}

	// Where the first slot of a save starts, and where its kind is
	constexpr int32 FirstSlotAt = 4 + 8 + 8 + 24 + 8 + 4 + 4 + FFactorySimulation::TileCount;
	constexpr int32 KindOffset = 12;
	// The item on a belt, in two bytes, comes after the owner
	constexpr int32 BeltItemOffset = 17;
} // namespace DFSim::Tests::ContentTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentTest, "DFSim.Core.Factory.Content", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	// The base content is valid, and its kinds are those the enum names, at the indices the enum gives
	const FContent Base = FContent::MakeBase();
	TestEqual(TEXT("The base content is valid"), Base.Validate(), EContentError::None);
	TestEqual(TEXT("Four kinds"), Base.Num(), static_cast<int32>(EBuilding::Count) - 1);
	TestEqual(TEXT("Two items"), Base.NumItems(), static_cast<int32>(EItem::Count) - 1);
	for (uint32 Item = 1; Item < static_cast<uint32>(EItem::Count); ++Item)
	{
		TestTrue(TEXT("Is an item"), Base.IsItem(Item));
		TestEqual(TEXT("Its id is its index"), static_cast<uint32>(Base.GetItem(Item).Id), Item);
		TestEqual(TEXT("Found by id"), Base.FindItemById(Item), Item);
	}
	TestTrue(TEXT("0 is not an item"), !Base.IsItem(0));
	TestTrue(TEXT("Nor one past the end"), !Base.IsItem(static_cast<uint32>(EItem::Count)));
	TestEqual(TEXT("No item has id 0"), Base.FindItemById(0), 0u);
	TestEqual(TEXT("The most stacks is the chest's"), Base.MaxStorageSlots(), 8);
	for (uint32 Kind = 1; Kind < static_cast<uint32>(EBuilding::Count); ++Kind)
	{
		TestTrue(TEXT("Is a kind"), Base.IsKind(Kind));
		TestEqual(TEXT("Its id is its index"), static_cast<uint32>(Base.GetDef(Kind).Id), Kind);
		TestEqual(TEXT("Found by id"), Base.FindById(Kind), Kind);
	}
	TestTrue(TEXT("0 is not a kind"), !Base.IsKind(0));
	TestTrue(TEXT("Nor one past the end"), !Base.IsKind(static_cast<uint32>(EBuilding::Count)));
	TestEqual(TEXT("No row has id 0"), Base.FindById(0), 0u);
	TestEqual(TEXT("Nor an id that is not there"), Base.FindById(static_cast<uint32>(EBuilding::Count)), 0u);
	TestTrue(TEXT("Only a miner needs ore"), Base.GetDef(static_cast<uint32>(EBuilding::Miner)).bRequiresOre && !Base.GetDef(static_cast<uint32>(EBuilding::Belt)).bRequiresOre);

	// The hash is the same for the same table and changes with any parameter
	TestEqual(TEXT("Same table, same hash"), Base.Hash(), FContent::MakeBase().Hash());
	TestTrue(TEXT("Another interval, another hash"), WithConduit(4).Hash() != WithConduit(5).Hash());
	TestTrue(TEXT("Another number of stacks, another hash"), WithStorage(10).Hash() != WithStorage(11).Hash());
	{
		FContent Other = MakeCustom();
		FContent Same = MakeCustom();
		TestEqual(TEXT("Same items, same hash"), Other.Hash(), Same.Hash());
		FItemDef Extra;
		Extra.Id = 30;
		(void)Same.AddItem(Extra);
		TestTrue(TEXT("Another item, another hash"), Other.Hash() != Same.Hash());
	}
	TestTrue(TEXT("Another table, another hash"), Base.Hash() != MakeCustom().Hash());

	// What a table must be to be accepted
	TestEqual(TEXT("Custom content is valid"), MakeCustom().Validate(), EContentError::None);
	TestEqual(TEXT("No kinds"), FContent().Validate(), EContentError::NoKinds);
	{
		FContent Content = WithConduit(1);
		FItemDef Item;
		Item.Id = 0;
		(void)Content.AddItem(Item);
		TestEqual(TEXT("An item with id 0"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content = WithConduit(1);
		FItemDef Item;
		Item.Id = 5;
		(void)Content.AddItem(Item);
		TestEqual(TEXT("An item"), Content.Validate(), EContentError::None);
		(void)Content.AddItem(Item);
		TestEqual(TEXT("The same item id twice"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content = WithConduit(1);
		FItemDef Item;
		Item.Id = 5;
		Item.StackSize = 0;
		(void)Content.AddItem(Item);
		TestEqual(TEXT("A stack that holds nothing"), Content.Validate(), EContentError::BadItem);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def = OnlyConduit();
		Def.Id = 0;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("An id of 0"), Content.Validate(), EContentError::BadId);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def = OnlyConduit();
		Def.Id = 1;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("The same id twice"), Content.Validate(), EContentError::IdsNotAscending);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def = OnlyConduit();
		Def.Id = 0xffff;
		(void)Content.AddKind(Def);
		Def.Id = 2;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("Ids that go down"), Content.Validate(), EContentError::IdsNotAscending);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def = OnlyConduit();
		Def.Id = 2;
		Def.Storage = 0; // there is no storage table
		(void)Content.AddKind(Def);
		TestEqual(TEXT("A parameter row that is not there"), Content.Validate(), EContentError::BadReference);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def = OnlyConduit();
		Def.Id = 2;
		Def.Conduit = -2;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("A negative index that is not the none"), Content.Validate(), EContentError::BadReference);
	}
	{
		FContent Content = WithConduit(1);
		FStructureDef Def;
		Def.Id = 2;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("A kind with no components"), Content.Validate(), EContentError::NoComponents);
	}
	{
		FContent Content = WithConduit(1);
		FStorageParams Storage;
		(void)Content.AddStorage(Storage);
		FStructureDef Def = OnlyConduit();
		Def.Id = 2;
		Def.Storage = 0;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("A conduit that is also a storage"), Content.Validate(), EContentError::BadCombination);
	}
	{
		FContent Content = WithConduit(1);
		AddBaseItems(Content);
		FMinerParams Miner;
		Miner.Item = static_cast<ItemIndex>(EItem::Ore);
		(void)Content.AddMiner(Miner);
		FStructureDef Def = OnlyConduit();
		Def.Id = 2;
		Def.Miner = 0;
		(void)Content.AddKind(Def);
		TestEqual(TEXT("A miner that is also a conduit is fine"), Content.Validate(), EContentError::None);
	}
	TestEqual(TEXT("A conduit that never moves"), WithConduit(0).Validate(), EContentError::BadParameter);
	TestEqual(TEXT("A storage with no stacks"), WithStorage(0).Validate(), EContentError::BadParameter);
	TestEqual(TEXT("A fine producer"), WithProducer(FineProducer()).Validate(), EContentError::None);
	{
		FProducerParams Params = FineProducer();
		Params.Input = 0;
		TestEqual(TEXT("A producer that takes nothing"), WithProducer(Params).Validate(), EContentError::BadParameter);
		Params = FineProducer();
		Params.Output = 3;
		TestEqual(TEXT("A producer that makes an item that does not exist"), WithProducer(Params).Validate(), EContentError::BadParameter);
		Params = FineProducer();
		Params.Ticks = 1;
		TestEqual(TEXT("A batch of one tick, which progress cannot count"), WithProducer(Params).Validate(), EContentError::BadParameter);
		Params = FineProducer();
		Params.InputMax = 0;
		TestEqual(TEXT("A producer that holds no input"), WithProducer(Params).Validate(), EContentError::BadParameter);
		Params = FineProducer();
		Params.OutputMax = 0;
		TestEqual(TEXT("A producer that holds no output"), WithProducer(Params).Validate(), EContentError::BadParameter);
		Params = FineProducer();
		Params.OutputInterval = 0;
		TestEqual(TEXT("A producer that never hands on"), WithProducer(Params).Validate(), EContentError::BadParameter);
	}
	{
		FMinerParams Params;
		Params.Item = static_cast<ItemIndex>(EItem::Ore);
		Params.Interval = 1;
		TestEqual(TEXT("A fine miner"), WithMiner(Params).Validate(), EContentError::None);
		Params.Interval = 0;
		TestEqual(TEXT("A miner that never works"), WithMiner(Params).Validate(), EContentError::BadParameter);
		Params.Interval = 1;
		Params.Item = 0;
		TestEqual(TEXT("A miner of nothing"), WithMiner(Params).Validate(), EContentError::BadParameter);
	}

	// The runtime index is the position, and the id is what the table says
	const FContent Custom = MakeCustom();
	TestEqual(TEXT("Seven kinds"), Custom.Num(), PairChest);
	TestEqual(TEXT("Two items, with ids that are not their indices"), Custom.NumItems(), 2);
	TestEqual(TEXT("Ore has the index 1"), Custom.FindItemById(OreId), OreItem);
	TestEqual(TEXT("Plates the index 2"), Custom.FindItemById(PlateId), PlateItem);
	TestEqual(TEXT("Id 1 is no item"), Custom.FindItemById(1), 0u);
	TestEqual(TEXT("Ore stacks to two"), static_cast<int32>(Custom.GetItem(OreItem).StackSize), 2);
	TestEqual(TEXT("Plates to three"), static_cast<int32>(Custom.GetItem(PlateItem).StackSize), 3);
	TestEqual(TEXT("The most stacks is the big chest's"), Custom.MaxStorageSlots(), 4);
	TestEqual(TEXT("The last has the index 6"), Custom.FindById(SlowBeltId), static_cast<uint32>(SlowBelt));
	TestEqual(TEXT("And the id 7"), static_cast<int32>(Custom.GetDef(SlowBelt).Id), SlowBeltId);
	TestEqual(TEXT("Id 6 is nothing"), Custom.FindById(6), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFactoryContentRunTest, "DFSim.Core.Factory.ContentRun", DFSIM_CONTENT_TEST_FLAGS)

bool FDFSimFactoryContentRunTest::RunTest(const FString& Parameters)
{
	using namespace DFSim;
	using namespace DFSim::Tests::ContentTests;

	// A conduit that moves every tick takes an item along three belts to a chest in three ticks; the base belt, which moves every fourth, has not
	{
		FFactorySimulation Fast(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Fast, 4, X, Y));
		for (int32 Offset = 0; Offset < 3; ++Offset)
		{
			TestEqual(TEXT("A fast belt"), Fast.Apply(PlaceKind(X + Offset, Y, FastBelt)), EFactoryResult::Done);
		}
		TestEqual(TEXT("A chest"), Fast.Apply(PlaceKind(X + 3, Y, BigChest)), EFactoryResult::Done);
		TestTrue(TEXT("An item on the first"), Fast.Inject(X, Y, static_cast<uint32>(EItem::Ore)));
		StepTicks(Fast, 3);
		TestEqual(TEXT("Delivered in three ticks"), Fast.GetDelivered(), 1u);
		TestEqual(TEXT("To the chest"), Fast.GetStored(X + 3, Y, OreItem), 1u);
		TestEqual(TEXT("Nothing is left on the belts"), Fast.CountItemsOnBelts(), 0);
		TestEqual(TEXT("Incremental hash"), Fast.Hash(), Fast.HashFromScratch());

		FFactorySimulation Slow(1);
		for (int32 Offset = 0; Offset < 3; ++Offset)
		{
			TestEqual(TEXT("A base belt"), Slow.Apply(PlaceKind(X + Offset, Y, static_cast<int32>(EBuilding::Belt))), EFactoryResult::Done);
		}
		TestEqual(TEXT("A base chest"), Slow.Apply(PlaceKind(X + 3, Y, static_cast<int32>(EBuilding::Chest))), EFactoryResult::Done);
		TestTrue(TEXT("An item on the first"), Slow.Inject(X, Y, static_cast<uint32>(EItem::Ore)));
		StepTicks(Slow, 3);
		TestEqual(TEXT("Not delivered yet"), Slow.GetDelivered(), 0u);
		TestEqual(TEXT("It is on the second belt"), Slow.GetTile(X + 1, Y).Item, static_cast<ItemIndex>(EItem::Ore));
	}

	// A chest of this content has one stack, which holds two ore, and what it cannot take stays where it is
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A small chest"), Sim.Apply(PlaceKind(X + 1, Y, SmallChest)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 3; ++Round)
		{
			TestTrue(TEXT("An item on the belt"), Sim.Inject(X, Y, static_cast<uint32>(EItem::Ore)));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("It took two"), Sim.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("The third waits on the belt"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(EItem::Ore));
		StepTicks(Sim, 5);
		TestEqual(TEXT("And is not taken later"), Sim.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("Nor does a plate fit in the one stack"), Sim.GetStored(X + 1, Y, PlateItem), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());
	}

	// A chest of two stacks fills the first stack of an item before it starts the second, and a stack holds one kind of item only
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest of two stacks"), Sim.Apply(PlaceKind(X + 1, Y, PairChest)), EFactoryResult::Done);
		for (int32 Round = 0; Round < 5; ++Round)
		{
			TestTrue(TEXT("An ore on the belt"), Sim.Inject(X, Y, OreItem));
			StepTicks(Sim, 1);
		}
		TestEqual(TEXT("Four ore fit, two stacks of two"), Sim.GetStored(X + 1, Y, OreItem), 4u);
		TestEqual(TEXT("The fifth waits"), static_cast<int32>(Sim.GetTile(X, Y).Item), static_cast<int32>(OreItem));
		TestEqual(TEXT("Stored in all"), Sim.GetTile(X + 1, Y).Stored, 4u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		FFactorySimulation Mixed(1, MakeCustom());
		TestEqual(TEXT("A belt"), Mixed.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest of two stacks"), Mixed.Apply(PlaceKind(X + 1, Y, PairChest)), EFactoryResult::Done);
		TestTrue(TEXT("A plate on the belt"), Mixed.Inject(X, Y, PlateItem));
		StepTicks(Mixed, 1);
		for (int32 Round = 0; Round < 3; ++Round)
		{
			TestTrue(TEXT("An ore on the belt"), Mixed.Inject(X, Y, OreItem));
			StepTicks(Mixed, 1);
		}
		TestEqual(TEXT("A plate took a stack"), Mixed.GetStored(X + 1, Y, PlateItem), 1u);
		TestEqual(TEXT("Ore took the other and no more"), Mixed.GetStored(X + 1, Y, OreItem), 2u);
		TestEqual(TEXT("The third ore waits, for the plate's stack is not for ore"), static_cast<int32>(Mixed.GetTile(X, Y).Item), static_cast<int32>(OreItem));
	}

	// A miner that works every second tick puts out four in eight; the base miner, every sixteenth, one
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("An ore cell"), FindOreWithRoom(Sim, X, Y));
		TestEqual(TEXT("A drill"), Sim.Apply(PlaceKind(X, Y, DrillKind)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 1, Y, BigChest)), EFactoryResult::Done);
		StepTicks(Sim, 8);
		TestEqual(TEXT("Four mined"), Sim.GetMined(), 4u);
		TestEqual(TEXT("Four in the chest"), Sim.GetStored(X + 1, Y, OreItem), 4u);

		int32 BareX = 0;
		int32 BareY = 0;
		TestTrue(TEXT("A bare cell"), FindBareRun(Sim, 1, BareX, BareY));
		TestEqual(TEXT("A drill needs ore here too"), Sim.Apply(PlaceKind(BareX, BareY, DrillKind)), EFactoryResult::NeedsOre);

		FFactorySimulation BaseSim(1);
		TestEqual(TEXT("A base miner"), BaseSim.Apply(PlaceKind(X, Y, static_cast<int32>(EBuilding::Miner))), EFactoryResult::Done);
		TestEqual(TEXT("A base chest"), BaseSim.Apply(PlaceKind(X + 1, Y, static_cast<int32>(EBuilding::Chest))), EFactoryResult::Done);
		StepTicks(BaseSim, 8);
		TestEqual(TEXT("One mined"), BaseSim.GetMined(), 1u);
	}

	// A producer of this content turns plates into ore, and refuses ore
	{
		FFactorySimulation Sim(1, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 3, X, Y));
		TestEqual(TEXT("A belt"), Sim.Apply(PlaceKind(X, Y, FastBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A crusher"), Sim.Apply(PlaceKind(X + 1, Y, Crusher)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 2, Y, BigChest)), EFactoryResult::Done);
		TestTrue(TEXT("A plate on the belt"), Sim.Inject(X, Y, static_cast<uint32>(EItem::Plate)));
		StepTicks(Sim, 4);
		TestEqual(TEXT("One batch made"), Sim.GetSmelted(), 1u);
		TestEqual(TEXT("It came out as ore"), Sim.GetStored(X + 2, Y, OreItem), 1u);
		TestEqual(TEXT("And not as plates"), Sim.GetStored(X + 2, Y, PlateItem), 0u);
		TestEqual(TEXT("Incremental hash"), Sim.Hash(), Sim.HashFromScratch());

		TestTrue(TEXT("Ore on the belt"), Sim.Inject(X, Y, static_cast<uint32>(EItem::Ore)));
		StepTicks(Sim, 6);
		TestEqual(TEXT("Not taken by the crusher"), Sim.GetTile(X, Y).Item, static_cast<ItemIndex>(EItem::Ore));
		TestEqual(TEXT("Which holds nothing"), int32(Sim.GetTile(X + 1, Y).Input), 0);
	}

	// A placement of a kind the content does not have is refused
	{
		FFactorySimulation Sim(1, MakeCustom());
		TestEqual(TEXT("Not index 0"), Sim.Apply(PlaceKind(0, 0, 0)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not one past the end"), Sim.Apply(PlaceKind(0, 0, PairChest + 1)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not the id of the last"), Sim.Apply(PlaceKind(0, 0, PairChestId)), EFactoryResult::BadBuilding);
		TestEqual(TEXT("Not a negative"), Sim.Apply(PlaceKind(0, 0, -1)), EFactoryResult::BadBuilding);
	}

	// A save names its kinds by id and its content by hash, and loads into the same content only
	{
		FFactorySimulation Sim(5, MakeCustom());
		int32 X = 0;
		int32 Y = 0;
		TestTrue(TEXT("A bare run"), FindBareRun(Sim, 2, X, Y));
		TestEqual(TEXT("A slow belt"), Sim.Apply(PlaceKind(X, Y, SlowBelt)), EFactoryResult::Done);
		TestEqual(TEXT("A chest"), Sim.Apply(PlaceKind(X + 1, Y, BigChest)), EFactoryResult::Done);
		StepTicks(Sim, 10);

		TestTrue(TEXT("An ore on the belt"), Sim.Inject(X, Y, OreItem));
		const FSnapshot Snapshot = FSnapshot::Capture(Sim, FFactorySimulation::Version);
		TestEqual(TEXT("The item is saved as its id, not its index"), static_cast<int32>(Snapshot.State[FirstSlotAt + BeltItemOffset]), OreId);
		TestEqual(TEXT("In two bytes"), static_cast<int32>(Snapshot.State[FirstSlotAt + BeltItemOffset + 1]), 0);
		TestEqual(TEXT("The belt is saved as its id"), static_cast<int32>(Snapshot.State[FirstSlotAt + KindOffset]), SlowBeltId);
		TestEqual(TEXT("In two bytes"), static_cast<int32>(Snapshot.State[FirstSlotAt + KindOffset + 1]), 0);

		FFactorySimulation Same(77, MakeCustom());
		TestTrue(TEXT("Loads into the same content"), Snapshot.Restore(Same, FFactorySimulation::Version));
		TestEqual(TEXT("The same state"), Same.Hash(), Sim.Hash());
		TestEqual(TEXT("Its belt is the same kind"), static_cast<int32>(Same.GetTile(X, Y).Building), SlowBelt);
		TestEqual(TEXT("Carrying the same item"), static_cast<uint32>(Same.GetTile(X, Y).Item), OreItem);

		FFactorySimulation Other(77);
		const uint64 OtherHash = Other.Hash();
		TestTrue(TEXT("Refused by other content"), !Snapshot.Restore(Other, FFactorySimulation::Version));
		TestEqual(TEXT("Which is left as it was"), Other.Hash(), OtherHash);

		FFactorySimulation Base(5);
		const FSnapshot BaseSnapshot = FSnapshot::Capture(Base, FFactorySimulation::Version);
		FFactorySimulation Custom(5, MakeCustom());
		TestTrue(TEXT("A base save is refused by custom content"), !BaseSnapshot.Restore(Custom, FFactorySimulation::Version));

		// The content is part of the hash: the same commands on other content do not agree
		FFactorySimulation Twin(5);
		TestTrue(TEXT("Other content, other hash"), Twin.Hash() != FFactorySimulation(5, MakeCustom()).Hash());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
