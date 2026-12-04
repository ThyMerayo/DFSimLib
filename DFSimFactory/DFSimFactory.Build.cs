// Copyright Diego Merayo Merayo. All Rights Reserved

using UnrealBuildTool;

// The factory game's deterministic simulation, built on DFSimCore. The same rules apply as there: no Engine, no CoreUObject and no float types.
// Run Scripts/CheckSimPurity.py before committing.
public class DFSimFactory : ModuleRules
{
	public DFSimFactory(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"DFSimCore",
			}
			);
	}
}
