// Copyright Diego Merayo Merayo. All Rights Reserved

// Stand-in for Unreal's Algo/Sort.h. Neither this sort nor Unreal's is stable: the simulation may only sort what has no two distinct elements that compare equal.

#pragma once

#include "CoreMinimal.h"

#include <algorithm>

namespace Algo
{
	template <typename Range> void Sort(Range&& Elements)
	{
		std::sort(Elements.begin(), Elements.end());
	}
} // namespace Algo
