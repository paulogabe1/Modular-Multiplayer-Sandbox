// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class WishCraft : ModuleRules
{
	public WishCraft(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
				"AIModule",
				"StateTreeModule",
				"GameplayStateTreeModule",
				"UMG",
				"Slate",
				// Slate is only a private consumer of SlateCore, so the widget classes the element colour-curve
				// row instantiates (SWidget, SImage, SColorGradientEditor's SlateCore base) need it declared here.
				"SlateCore",
				// Attach-to-socket ability effects are spawned from C++, so the runtime module is needed here.
				"Niagara"
		});

			PrivateDependencyModuleNames.AddRange(new string[] { "HTTP", "Json",
				// The character casts to ASharedCameraManager to swap the view target, .cpp only.
				"SharedCameraSystem",
				// URecipeSettings derives from UDeveloperSettings, which lives in this module, not Engine.
				"DeveloperSettings",
				// UElementDefinition::SyncMissingEntriesFromOtherElements reads every element asset in the project
				// from the asset registry, which is its own module rather than part of Engine.
				"AssetRegistry" });

		// The element colour-curve row draws the Curves / Gradient switch that Niagara's own editor draws, which needs
		// the details panel (PropertyEditor) and SColorGradientEditor (UnrealEd). Editor builds only: a packaged game
		// has no details panel, and its WITH_EDITOR code is compiled out.
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "PropertyEditor", "UnrealEd" });
		}

		PublicIncludePaths.AddRange(new string[] {
			"WishCraft",
			"WishCraft/Core",
			"WishCraft/Match",
			"WishCraft/Abilities",
			"WishCraft/Delivery",
			"WishCraft/Effects",
			"WishCraft/Data",
			"WishCraft/Rules",
			"WishCraft/Parser",
			"WishCraft/UI",
			"WishCraft/Variant_Combat",
			"WishCraft/Variant_Combat/AI",
			"WishCraft/Variant_Combat/Animation",
			"WishCraft/Variant_Combat/Gameplay",
			"WishCraft/Variant_Combat/Interfaces",
			"WishCraft/Variant_Combat/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
