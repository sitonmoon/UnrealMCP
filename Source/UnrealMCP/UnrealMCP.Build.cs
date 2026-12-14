using UnrealBuildTool;

public class UnrealMCP : ModuleRules
{
	public UnrealMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
			});

		// Optional: the Perforce provider's private state header gives source_control tools the
		// have/head revision numbers. Engine builds that do not ship the plugin source skip it.
		string PerforcePrivateDir = System.IO.Path.Combine(
			EngineDirectory, "Plugins", "Developer", "PerforceSourceControl", "Source", "PerforceSourceControl", "Private");
		bool bHasPerforceState = System.IO.File.Exists(System.IO.Path.Combine(PerforcePrivateDir, "PerforceSourceControlState.h"));
		if (bHasPerforceState)
		{
			PrivateIncludePaths.Add(PerforcePrivateDir);
		}
		PrivateDefinitions.Add("UNREALMCP_WITH_PERFORCE_STATE=" + (bHasPerforceState ? "1" : "0"));

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Json",
				"JsonUtilities",
				"ImageWrapper",
				"RenderCore",
				"Sockets",
				"Networking",
				"AssetRegistry",
				"AssetTools",
				"CollectionManager",
				"UnrealEd",
				"AIModule",
				"GameplayTasks",
				"GameplayTags",
				"GameplayAbilities",
				"AIGraph",
				"BehaviorTreeEditor",
				"NavigationSystem",
				"Foliage",
				"Landscape",
				"HierarchicalLODUtilities",
				"MeshMergeUtilities",
				"LevelEditor",
				"MainFrame",
				"PackagesDialog",
				"Slate",
				"SlateCore",
				"InputCore",
				"EditorStyle",
				"ContentBrowser",
				"SourceControl",
				"Kismet",
				"KismetCompiler",
				"BlueprintGraph",
				"Projects",
				"UMG",
				"UMGEditor",
				"CommonUI",
				"MediaAssets",
				"MovieScene",
				"MovieSceneTracks",
				"LevelSequence",
				"CinematicCamera",
				"MovieSceneTools",
				"Sequencer",
				"AnimationModifiers",
				"AnimGraph",
				"AnimGraphRuntime",
				"MaterialEditor",
				"Niagara",
				"NiagaraEditor",
				"StringTableEditor",
				"PhysicsCore",
				"MessageLog",
				"PythonScriptPlugin",
			});
	}
}
