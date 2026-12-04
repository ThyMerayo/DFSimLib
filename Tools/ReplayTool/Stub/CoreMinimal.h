// Copyright Diego Merayo Merayo. All Rights Reserved

// Stand-in for Unreal's CoreMinimal.h so the simulation headers build outside the engine, with any compiler.
// It provides only what DFSimCore and DFSimFactory use outside their tests: the fixed-width types, the int32 limits, check, MoveTemp, a small TArray and views of it.
// Anything new the simulation takes from Core has to be added here, with the same behaviour, or CompareReplayChecksums.py stops building.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <vector>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;

// The export macros of the modules: nothing outside the engine
#define DFSIMCORE_API
#define DFSIMFACTORY_API

#define MAX_int32 INT32_MAX
#define MIN_int32 INT32_MIN

// Stops the program at every optimization level, so that a broken invariant fails the comparison instead of changing a checksum
#define check(Expression) ((Expression) ? (void)0 : (std::fprintf(stderr, "check failed: %s (%s:%d)\n", #Expression, __FILE__, __LINE__), std::abort()))

template <typename T> constexpr std::remove_reference_t<T>&& MoveTemp(T&& Value)
{
	return std::move(Value);
}

enum class EAllowShrinking
{
	No,
	Yes
};

// A view of elements held elsewhere
template <typename T> class TArrayView
{
public:
	TArrayView(T* InData, int32 InNum) : Data(InData), Count(InNum) {}

	int32 Num() const { return Count; }

	T* GetData() const { return Data; }

	T& operator[](int32 Index) const { return Data[Index]; }

	TArrayView Slice(int32 Index, int32 InNum) const { return TArrayView(Data + Index, InNum); }

	T* begin() const { return Data; }

	T* end() const { return Data + Count; }

private:
	T* Data;
	int32 Count;
};

template <typename T> using TConstArrayView = TArrayView<const T>;

template <typename T> class TArray
{
public:
	int32 Num() const { return static_cast<int32>(Items.size()); }

	int32 Add(const T& Item)
	{
		Items.push_back(Item);
		return Num() - 1;
	}

	void Reserve(int32 Count) { Items.reserve(static_cast<size_t>(Count)); }

	void Reset() { Items.clear(); }

	void SetNum(int32 Count, EAllowShrinking = EAllowShrinking::Yes) { Items.resize(static_cast<size_t>(Count)); }

	// Only for numbers, where a new element of zero bytes is a zero
	void SetNumZeroed(int32 Count)
	{
		static_assert(std::is_arithmetic_v<T>, "SetNumZeroed is only stood in for numbers");
		Items.resize(static_cast<size_t>(Count));
	}

	void Insert(const T& Item, int32 Index) { Items.insert(Items.begin() + Index, Item); }

	void RemoveAt(int32 Index) { Items.erase(Items.begin() + Index); }

	T Pop()
	{
		T Last = std::move(Items.back());
		Items.pop_back();
		return Last;
	}

	T* GetData() { return Items.data(); }

	const T* GetData() const { return Items.data(); }

	T& operator[](int32 Index) { return Items[static_cast<size_t>(Index)]; }

	const T& operator[](int32 Index) const { return Items[static_cast<size_t>(Index)]; }

	operator TConstArrayView<T>() const { return TConstArrayView<T>(GetData(), Num()); }

	auto begin() { return Items.begin(); }

	auto begin() const { return Items.begin(); }

	auto end() { return Items.end(); }

	auto end() const { return Items.end(); }

private:
	std::vector<T> Items;
};

template <typename T> TArrayView<T> MakeArrayView(TArray<T>& Array)
{
	return TArrayView<T>(Array.GetData(), Array.Num());
}
