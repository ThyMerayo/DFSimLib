// Copyright Diego Merayo Merayo. All Rights Reserved

// Stand-in for Unreal's CoreMinimal.h so the simulation headers build outside the engine, with any compiler.
// It provides only what DFSimCore uses: the fixed-width types, the int32 limits and a small TArray.

#pragma once

#include <cstdint>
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

	T* GetData() { return Items.data(); }

	const T* GetData() const { return Items.data(); }

	T& operator[](int32 Index) { return Items[static_cast<size_t>(Index)]; }

	const T& operator[](int32 Index) const { return Items[static_cast<size_t>(Index)]; }

private:
	std::vector<T> Items;
};
