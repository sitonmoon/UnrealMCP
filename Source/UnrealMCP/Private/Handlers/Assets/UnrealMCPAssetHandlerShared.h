// Shared declarations for _AssetHandler. Definitions live in UnrealMCPAssetHandler.cpp.
#pragma once

#include "Handlers/Assets/UnrealMCPAssetHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetViewUtils.h"
#include "CollectionManagerModule.h"
#include "ICollectionManager.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "EditorBuildUtils.h"
#include "Engine/Engine.h"
#include "Engine/Blueprint.h"
#include "Engine/DataTable.h"
#include "Engine/Level.h"
#include "LevelSequence.h"
#include "Engine/UserDefinedEnum.h"
#include "Engine/UserDefinedStruct.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "Factories/Factory.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Engine/LevelStreaming.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/World.h"
#include "ISourceControlState.h"
#include "IContentBrowserSingleton.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "SourceControlOperations.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"

namespace _AssetHandler
{

	ULevel* FindLevelInPackage(UPackage* Package);

	bool SaveDirtyPackage(UPackage* Package, FString& OutCode, FString& OutError);

	FAssetData FindPrimaryAssetData(FName PackageName);

	FAssetData FindPrimaryAssetData(FName PackageName);

	TArray<TSharedPtr<FJsonValue>> OpenEditorsForPackages(const TArray<FName>& Packages);

	TSharedPtr<FJsonObject> DeleteFailureDetails(const TArray<FName>& Packages);

	TSharedPtr<FJsonObject> DeleteOutcomeDetails(
		const TArray<FString>& Paths,
		const TArray<FName>& Packages,
		const TArray<FString>& MissingPaths);

	bool IsWorldPackageInUse(FName PackageName);

	FUnrealMCPResult EnsureAssetRegistryReady();

	const TArray<FString>& ReferenceFieldNames();

	const TArray<FString>& DeletePlanFieldNames();

	const TArray<FString>& ReferenceReportFieldNames();

extern const int32 MaxDeleteManyAssets;

	bool IsGameContentPackage(const FString& PackageName);

	IAssetRegistry& GetAssetRegistry();

	FUnrealMCPResult EnsureAssetRegistryReady();

	FUnrealMCPResult EnsureSourceControlAvailable();

	bool TryParseGameAssetPath(const FString& InPath, FUnrealMCPAssetPath& OutPath, FString& OutError);

	bool PackageExists(const FString& PackageName);

	FUnrealMCPResult CheckSourcePackageStatus(UPackage* Package);

	void CollectCdoReferencedObjects(
		TSet<UObject*>& OutReferences,
		double Deadline,
		int32& OutScannedClasses,
		bool& bOutTruncated);

	bool IsReferencedByClassDefaultObject(UObject* Asset, const TSet<UObject*>& References);

	bool IsOpenEditorWorld(UObject* Asset);

	FString FindRedirectorObjectPath(const FString& PackageName);

	bool IsContentDirectory(const FString& LongPackagePath);

	bool IsDestinationMarkedForDelete(const FString& PackageName, const UObject* SourceAsset);

	FUnrealMCPResult LoadGameAsset(
		const FString& Path,
		FAssetData& OutAssetData,
		UObject*& OutAsset,
		bool bCollectSuggestions = true);

	bool IsAssetPackage(const FString& PackageName);

	bool FolderExists(const FString& FolderPath);

	bool NormalizeFolderPath(const FString& InPath, FString& OutPath, FString& OutError);

	FUnrealMCPResult RequireFolder(const FString& InPath, FString& OutFolder, bool bAllowGameRoot);

	bool DirectoryHasFiles(const FString& Directory);

	bool MakeFolder(const FString& FolderPath, FString& OutError);

	bool DeleteEmptyFolder(const FString& FolderPath);

	void MoveFolderColor(const FString& Source, const FString& Dest);

	FString RemapFolderPath(const FString& SourceFolder, const FString& DestFolder, const FString& Path);

	void AdoptRenamedFolders(const FString& Source, const FString& Dest, TArray<FString> Paths);

	bool RemoveFolderTree(const FString& Folder);

	bool IsCurrentEditorMap(const UPackage* Package);

	FUnrealMCPResult RejectEditorBusy();

extern const int32 MaxBatchAssets;

	FUnrealMCPResult PrepareFolderDestination(const FString& Source, const FString& Dest);

	FUnrealMCPResult CreateMissingFolderParents(const FString& Folder);

	FUnrealMCPResult RelocateFolder(const FString& Source, const FString& Dest, const TCHAR* Action);

	bool ReadMoveEntry(
		const TSharedPtr<FJsonValue>& Value,
		const TCHAR* SecondKey,
		FString& OutPath,
		FString& OutSecond,
		FString& OutError);

	UAssetEditorSubsystem* GetAssetEditor();

	TSharedPtr<FJsonObject> EditedAssetToJson(UObject* Asset, UAssetEditorSubsystem* AssetEditor);

	FUnrealMCPResult ValidateEditorsToClose(const TArray<UObject*>& Assets);

extern const int32 MaxCollectionPaths;

	bool ParseShareType(const FString& Text, ECollectionShareType::Type& OutType, FString& OutError);

	bool ParseStorageMode(const FString& Text, ECollectionStorageMode::Type& OutMode, FString& OutError);

	ICollectionManager& GetCollectionManager();

	FUnrealMCPResult CollectionNotFound(
		const FString& Name,
		ECollectionShareType::Type ShareType);

	FUnrealMCPResult RequireStaticCollection(const FString& Name, ECollectionShareType::Type ShareType);

	FUnrealMCPResult ResolveCollectionPaths(const TSharedPtr<FJsonObject>& Params, TArray<FName>& OutObjectPaths);

	FUnrealMCPResult UpdateCollectionMembers(const TSharedPtr<FJsonObject>& Params, bool bAdd);

extern const int32 MaxRegistryTags;

extern const int32 MaxFolderReferenceAssets;

	FString ShareTypeString(ECollectionShareType::Type ShareType);

	FUnrealMCPResult ReadCollectionIdentity(
		const TSharedPtr<FJsonObject>& Params,
		FString& OutName,
		ECollectionShareType::Type& OutShareType);

	bool IsWritableRegistryProperty(const FProperty* Property);

	FUnrealMCPResult RejectDedicatedClass(const UClass* Class);

	UFactory* FindFactoryForClass(UClass* Class);

	struct ReferenceItem
	{
		FName PackageName;
		int32 Depth = 0;
		bool bHard = false;
		bool bGame = false;
		FString ObjectPath;
		FString ClassName;
		FAssetData AssetData;
	};

	struct ReferenceScan
	{
		double Deadline = 0.0;
		int32 MaxNodes = MAX_int32;
		int32 ScannedPackages = 0;
		FString StoppedReason;
	};

	struct ReferenceClassification
	{
		FString Category = TEXT("soft");
		bool bBlocking = false;
		FString Scope;
		bool bRuntimeLabel = false;
		bool bRecursive = false;
		FString Label;
	};

	struct LabelInfo
	{
		bool bLoaded = false;
		bool bRuntime = false;
		bool bInDirectory = false;
		FString Directory;
	};

	struct RedirectorSnapshot
	{
		FString ObjectPath;
		FString PackageName;
		FString Destination;
		UObjectRedirector* Redirector = nullptr;
	};

	struct FolderAsset
	{
		FAssetData AssetData;
		UObject* Asset = nullptr;
	};

	struct FolderMove
	{
		UObject* Asset = nullptr;
		FString SourceObjectPath;
		FString SourcePackageName;
		FString NewPackagePath;
		FString NewAssetName;
		FString NewObjectPath;
	};

	struct DuplicatePlan
	{
		UObject* Asset = nullptr;
		FString SourceObjectPath;
		FString DestinationAssetName;
		FString DestinationPackagePath;
		FString DestinationPackageName;
		FString DestinationObjectPath;
	};

	struct ExternalReference
	{
		int32 Count = 0;
		bool bHard = false;
		TSet<FName> SeenPackages;
	};

	using LabelCache = TMap<FName, LabelInfo>;

	TArray<ReferenceItem> CollectReferences(
		FName StartPackage,
		bool bReferencers,
		int32 MaxDepth,
		UE::AssetRegistry::EDependencyQuery QueryFlags,
		ReferenceScan* Scan = nullptr);

	ReferenceClassification ClassifyReference(
		FName TargetPackage,
		FName ReferencerPackage,
		bool bHard,
		bool bIgnoreLabels,
		const FAssetData* CachedAssetData = nullptr,
		LabelCache* LabelCache = nullptr);

	FUnrealMCPResult CollectRedirectors(
		const FString& InPath,
		bool bRecursive,
		TArray<RedirectorSnapshot>& OutRedirectors);

extern const int32 MaxFolderAssets;

	FUnrealMCPResult LoadFolderAssets(const FString& Folder, TArray<FolderAsset>& OutAssets);

	FUnrealMCPResult ExecuteMoves(
		const TArray<FolderMove>& Moves,
		const FString& FailureMessage,
		int32 TotalItems,
		const TArray<TSharedPtr<FJsonValue>>* MissingItems = nullptr);

	FUnrealMCPResult DuplicateOne(const DuplicatePlan& Plan, FString& OutDestination);

	FUnrealMCPResult ExecuteDuplicates(const TArray<DuplicatePlan>& Plans);
}
