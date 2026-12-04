// Copyright Diego Merayo Merayo. All Rights Reserved

#include "Misc/AutomationTest.h"

#include "Hash/StateHasher.h"
#include "Math/Fixed.h"
#include "Random/Pcg32.h"

#if WITH_DEV_AUTOMATION_TESTS

// Golden values below come from the reference implementations and must be identical on every platform and
// compiler. A failure on one target is exactly the cross-platform divergence this module exists to prevent.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDFSimPcg32GoldenTest, "DFSim.Core.Random.Pcg32Golden", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDFSimPcg32GoldenTest::RunTest(const FString& Parameters)
{
	// pcg32-demo.c: seed 42, stream 54
	DFSim::FPcg32 Rng(42, 54);
	const uint32 Expected[] = { 0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e };
	for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Expected)); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Output %d"), Index), Rng.Next(), Expected[Index]);
	}

	DFSim::FPcg32 Bounded(1, 1);
	for (int32 Index = 0; Index < 1000; ++Index)
	{
		TestTrue(TEXT("NextBounded stays below the bound"), Bounded.NextBounded(7) < 7);
	}
	TestEqual(TEXT("NextBounded(0)"), Bounded.NextBounded(0), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDFSimStateHasherGoldenTest, "DFSim.Core.Hash.Fnv1aGolden", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDFSimStateHasherGoldenTest::RunTest(const FString& Parameters)
{
	DFSim::FStateHasher Empty;
	TestEqual(TEXT("FNV-1a of nothing"), Empty.Finish(), 0xcbf29ce484222325ULL);

	DFSim::FStateHasher A;
	A.AddU8('a');
	TestEqual(TEXT("FNV-1a of \"a\""), A.Finish(), 0xaf63dc4c8601ec8cULL);

	// Multi-byte values are fed little-endian whatever the host byte order
	DFSim::FStateHasher Wide;
	Wide.AddU32(0x04030201);
	DFSim::FStateHasher Bytes;
	for (uint8 Byte = 1; Byte <= 4; ++Byte)
	{
		Bytes.AddU8(Byte);
	}
	TestEqual(TEXT("AddU32 is little-endian"), Wide.Finish(), Bytes.Finish());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDFSimFixedTest, "DFSim.Core.Math.Fixed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDFSimFixedTest::RunTest(const FString& Parameters)
{
	using DFSim::FFixed;

	const FFixed OneAndAHalf = FFixed::FromRatio(3, 2);
	TestEqual(TEXT("3/2 raw"), OneAndAHalf.Raw, 0x18000);
	TestEqual(TEXT("1.5 * 2.5"), (OneAndAHalf * FFixed::FromRatio(5, 2)).Raw, 0x3C000);
	TestEqual(TEXT("1.5 + 2"), (OneAndAHalf + FFixed::FromInt(2)).Raw, 0x38000);
	TestEqual(TEXT("ToIntFloor of 1.5"), OneAndAHalf.ToIntFloor(), 1);
	TestEqual(TEXT("ToIntFloor of -1.5 floors"), (-OneAndAHalf).ToIntFloor(), -2);
	TestEqual(TEXT("Division truncates toward zero"), FFixed::FromRatio(-1, 3).Raw, -0x5555);

	TestEqual(TEXT("x / 0 saturates up"), (FFixed::FromInt(1) / FFixed()).Raw, MAX_int32);
	TestEqual(TEXT("-x / 0 saturates down"), (FFixed::FromInt(-1) / FFixed()).Raw, MIN_int32);
	TestEqual(TEXT("Max + 1 wraps"), (FFixed::Max() + FFixed::FromRaw(1)).Raw, MIN_int32);

	TestEqual(TEXT("1.5 * 3"), (OneAndAHalf * 3).Raw, 0x48000);
	TestEqual(TEXT("3 * 1.5"), (3 * OneAndAHalf).Raw, 0x48000);
	TestEqual(TEXT("-1.5 * 3"), (-OneAndAHalf * 3).Raw, -0x48000);
	TestEqual(TEXT("Max * 2 wraps"), (FFixed::Max() * 2).Raw, -2);

	TestTrue(TEXT("1 < 2"), FFixed::FromInt(1) < FFixed::FromInt(2));
	TestTrue(TEXT("2 >= 2"), FFixed::FromInt(2) >= FFixed::FromInt(2));
	TestTrue(TEXT("-1 < 0"), FFixed::FromInt(-1) < FFixed());
	TestTrue(TEXT("1 != 2"), FFixed::FromInt(1) != FFixed::FromInt(2));
	TestTrue(TEXT("Same raw is equal"), FFixed::FromRaw(7) == FFixed::FromRaw(7));
	return true;
}

#endif
