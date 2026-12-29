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
				// The Mover locomotion adapter talks to the Mover component and its instant movement effects.
				"Mover",
				"MotionWarping",
				"PhysicsControl",
				// URecipeSettings derives from UDeveloperSettings, which lives in this module, not Engine.
				"DeveloperSettings",
				// UElementDefinition::SyncMissingEntriesFromOtherElements reads every element asset in the project
				// from the asset registry, which is its own module rather than part of Engine.
				"AssetRegistry",
				// Cinematic sequence shots scrub a Level Sequence and read their authored camera cuts directly.
				"LevelSequence",
				"MovieScene",
				"MovieSceneTracks" });

		// The element colour-curve row draws the Curves / Gradient switch that Niagara's own editor draws, which needs
		// the details panel (PropertyEditor) and SColorGradientEditor (UnrealEd). Editor builds only: a packaged game
		// has no details panel, and its WITH_EDITOR code is compiled out.
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "PropertyEditor", "UnrealEd" });
		}

		// Ships the composition service with a packaged game. A packaged build resolves RecipeServiceExecutable
		// against the folder holding the executable (RecipeServiceBaseDir), so the files are copied to exactly that
		// folder and staged with it. Only what serve.py loads at runtime: its import chain, the two checkpoints and
		// the two JSON files they read. Training data and backup checkpoints stay in the project. The editor runs
		// the service from Tools/ in place, so nothing is copied for it.
		if (Target.Type != TargetType.Editor)
		{
			string[] ServiceFiles = new string[] {
 				"run_service.bat", "setup_service.bat", "requirements.txt",
				"serve.py", "clauses.py", "exclusion.py", "schema.py", "train.py", "train_recipes.py",
				"recipe_schema.py", "generate_dataset.py", "dataset_audit.py",
				"catalogue.json", "recipe_labels.json",
				"model.pt", "model_recipes.pt"
			};

			foreach (string ServiceFile in ServiceFiles)
			{
				RuntimeDependencies.Add(
					"$(TargetOutputDir)/Tools/intent_model/" + ServiceFile,
					"$(ProjectDir)/Tools/intent_model/" + ServiceFile,
					StagedFileType.NonUFS);
			}

			// The model service setup, as one obvious file next to the game executable: a portable build has no
			// installer, so this is how a player installs the Python requirements for the service.
			RuntimeDependencies.Add(
				"$(TargetOutputDir)/Setup Model Service.bat",
				"$(ProjectDir)/Tools/intent_model/Setup Model Service.bat",
				StagedFileType.NonUFS);

		}

		PublicIncludePaths.AddRange(new string[] {
			"WishCraft",
			"WishCraft/Core",
			"WishCraft/Camera",
			"WishCraft/Match",
			"WishCraft/Abilities",
			"WishCraft/Combat",
			"WishCraft/Delivery",
			"WishCraft/Effects",
			"WishCraft/Data",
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
