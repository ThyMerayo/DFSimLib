// Copyright Diego Merayo Merayo. All Rights Reserved

using UnrealBuildTool;

// The deterministic simulation. It must stay free of Engine, CoreUObject and every float type:
// run Scripts/CheckSimPurity.py before committing.
public class DFSimCore : ModuleRules
{
	public DFSimCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);
	}
}
