#include "Handlers/Assets/UnrealMCPAssetHandler.h"
#include "Handlers/Assets/UnrealMCPAssetHandlerShared.h"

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
	ULevel* FindLevelInPackage(UPackage* Package){
		if (!Package)
		{
			return nullptr;
		}
		if (UWorld* World = UWorld::FindWorldInPackage(Package))
		{
			if (World->PersistentLevel && World->PersistentLevel->GetOutermost() == Package)
			{
				return World->PersistentLevel;
			}
		}

		TArray<UObject*> Objects;
		GetObjectsWithPackage(Package, Objects, false);
		for (UObject* Object : Objects)
		{
			ULevel* Level = Cast<ULevel>(Object);
			if (Level && Level->GetOutermost() == Package)
			{
				return Level;
			}
		}
		return nullptr;
	}

	bool SaveDirtyPackage(UPackage* Package, FString& OutCode, FString& OutError){
		if (!Package)
		{
			OutCode = TEXT("SaveFailed");
			OutError = TEXT("Invalid package");
			return false;
		}

		if (UWorld::FindWorldInPackage(Package) || Package->ContainsMap())
		{
			ULevel* Level = FindLevelInPackage(Package);
			if (!Level)
			{
				OutCode = TEXT("SaveFailed");
				OutError = FString::Printf(TEXT("Level '%s' has no level to save"), *Package->GetName());
				return false;
			}
			return FUnrealMCPUtils::SaveLoadedLevel(Level, OutCode, OutError);
		}

		if (!Package->IsFullyLoaded())
		{
			Package->FullyLoad();
		}

		UObject* Asset = Package->FindAssetInPackage();
		if (!Asset)
		{
			OutCode = TEXT("SaveFailed");
			OutError = FString::Printf(TEXT("Package '%s' has no asset to save"), *Package->GetName());
			return false;
		}

		if (FUnrealMCPUtils::IsPackageOnDisk(Package))
		{
			if (!FUnrealMCPUtils::CheckoutPackage(Package, OutError))
			{
				OutCode = TEXT("CheckoutFailed");
				return false;
			}
			if (!FUnrealMCPUtils::SavePackageForAsset(Asset, OutError))
			{
				OutCode = TEXT("SaveFailed");
				return false;
			}
			return true;
		}

		if (!FPackageName::IsValidLongPackageName(Package->GetName(), false))
		{
			OutCode = TEXT("SaveFailed");
			OutError = FString::Printf(TEXT("Package '%s' has not been saved to disk"), *Package->GetName());
			return false;
		}
		if (!FUnrealMCPUtils::SavePackageForAsset(Asset, OutError))
		{
			OutCode = TEXT("SaveFailed");
			return false;
		}
		if (!FUnrealMCPUtils::CheckoutPackage(Package, OutError))
		{
			OutCode = TEXT("CheckoutFailed");
			return false;
		}
		return true;
	}

	FAssetData FindPrimaryAssetData(FName PackageName);

	TArray<ReferenceItem> CollectReferences(
		FName StartPackage,
		bool bReferencers,
		int32 MaxDepth,
		UE::AssetRegistry::EDependencyQuery QueryFlags,
		ReferenceScan* Scan){
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<ReferenceItem> Results;
		TSet<FName> Visited;
		TArray<TPair<FName, int32>> Stack;
		Stack.Add(TPair<FName, int32>(StartPackage, 0));
		Visited.Add(StartPackage);

		while (Stack.Num() > 0)
		{
			if (Scan)
			{
				if (FUnrealMCPUtils::ConsumeCancelRequest())
				{
					Scan->StoppedReason = TEXT("cancelled");
					break;
				}
				if (Scan->ScannedPackages >= Scan->MaxNodes)
				{
					Scan->StoppedReason = TEXT("nodes");
					break;
				}
				if (Scan->Deadline > 0.0 && FPlatformTime::Seconds() > Scan->Deadline)
				{
					Scan->StoppedReason = TEXT("time");
					break;
				}
				++Scan->ScannedPackages;
			}
			const TPair<FName, int32> Current = Stack.Pop(false);
			if (Current.Value >= MaxDepth)
			{
				continue;
			}

			TArray<FAssetDependency> Related;
			const FAssetIdentifier CurrentId(Current.Key);
			if (bReferencers)
			{
				AssetRegistry.GetReferencers(CurrentId, Related, UE::AssetRegistry::EDependencyCategory::Package, QueryFlags);
			}
			else
			{
				AssetRegistry.GetDependencies(CurrentId, Related, UE::AssetRegistry::EDependencyCategory::Package, QueryFlags);
			}

			for (const FAssetDependency& Dependency : Related)
			{
				const FName RelatedName = Dependency.AssetId.PackageName;
				if (RelatedName.IsNone() || Visited.Contains(RelatedName))
				{
					continue;
				}
				Visited.Add(RelatedName);

				ReferenceItem Item;
				Item.PackageName = RelatedName;
				Item.Depth = Current.Value + 1;
				Item.bHard = EnumHasAnyFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Hard);
				Item.bGame = EnumHasAnyFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Game);
				Item.AssetData = FindPrimaryAssetData(RelatedName);
				if (Item.AssetData.IsValid())
				{
					Item.ObjectPath = Item.AssetData.ObjectPath.ToString();
					Item.ClassName = Item.AssetData.AssetClass.ToString();
				}
				Results.Add(Item);
				Stack.Add(TPair<FName, int32>(RelatedName, Current.Value + 1));
			}
		}
		Results.Sort([](const ReferenceItem& A, const ReferenceItem& B)
		{
			if (A.Depth != B.Depth)
			{
				return A.Depth < B.Depth;
			}
			const FString LeftPackage = A.PackageName.ToString();
			const FString RightPackage = B.PackageName.ToString();
			if (LeftPackage != RightPackage)
			{
				return LeftPackage < RightPackage;
			}
			return A.ObjectPath < B.ObjectPath;
		});
		return Results;
	}

	FAssetData FindPrimaryAssetData(FName PackageName){
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPackageName(PackageName, Assets);

		const FString ShortName = FPackageName::GetShortName(PackageName.ToString());
		const FAssetData* Chosen = nullptr;
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClass == TEXT("ObjectRedirector"))
			{
				continue;
			}
			if (!Chosen)
			{
				Chosen = &Asset;
			}
			if (Asset.AssetName.ToString().Equals(ShortName, ESearchCase::IgnoreCase))
			{
				Chosen = &Asset;
				break;
			}
		}
		if (!Chosen && Assets.Num() > 0)
		{
			Chosen = &Assets[0];
		}
		return Chosen ? *Chosen : FAssetData();
	}

	ReferenceClassification ClassifyReference(
		FName TargetPackage,
		FName ReferencerPackage,
		bool bHard,
		bool bIgnoreLabels,
		const FAssetData* CachedAssetData,
		LabelCache* LabelCache){
		ReferenceClassification Result;
		const FAssetData AssetData = CachedAssetData && CachedAssetData->IsValid()
			? *CachedAssetData
			: FindPrimaryAssetData(ReferencerPackage);
		if (!AssetData.IsValid())
		{
			Result.Category = bHard ? TEXT("hard") : TEXT("soft");
			Result.bBlocking = bHard;
			return Result;
		}
		if (AssetData.AssetClass == TEXT("ObjectRedirector"))
		{
			Result.Category = TEXT("redirector");
			Result.bBlocking = false;
			return Result;
		}
		if (AssetData.HasAnyPackageFlags(PKG_EditorOnly))
		{
			Result.Category = TEXT("editor_only");
			Result.bBlocking = false;
			return Result;
		}

		// Only labels need the class/asset resolved; FAssetData::GetClass() with default
		// flags loads the class package, which dominates report latency on large referencer sets.
		static const FName PrimaryAssetLabelClass = UPrimaryAssetLabel::StaticClass()->GetFName();
		if (AssetData.AssetClass == PrimaryAssetLabelClass)
		{
			LabelInfo* Info =
				LabelCache ? LabelCache->Find(AssetData.PackageName) : nullptr;
			if (Info && !Info->bLoaded)
			{
				if (UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(AssetData.GetAsset()))
				{
					Info->bLoaded = true;
					Info->bRuntime = Label->bIsRuntimeLabel;
					Info->bInDirectory = Label->bLabelAssetsInMyDirectory;
					Info->Directory =
						FPackageName::GetLongPackagePath(AssetData.PackageName.ToString());
				}
			}
			bool bRuntime = false;
			bool bInDirectory = false;
			FString LabelDirectory;
			bool bHasLabelInfo = false;
			if (Info)
			{
				bHasLabelInfo = Info->bLoaded;
				bRuntime = Info->bRuntime;
				bInDirectory = Info->bInDirectory;
				LabelDirectory = Info->Directory;
			}
			if (!bHasLabelInfo)
			{
				if (UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(AssetData.GetAsset()))
				{
					bRuntime = Label->bIsRuntimeLabel;
					bInDirectory = Label->bLabelAssetsInMyDirectory;
					LabelDirectory =
						FPackageName::GetLongPackagePath(AssetData.PackageName.ToString());
					bHasLabelInfo = true;
				}
			}
			if (bHasLabelInfo)
			{
				Result.bRuntimeLabel = bRuntime;
				Result.bRecursive = true;
				Result.Label = AssetData.PackageName.ToString();
				const FString TargetName = TargetPackage.ToString();
				if (bInDirectory && (TargetName.StartsWith(LabelDirectory + TEXT("/")) || TargetName == LabelDirectory))
				{
					Result.Category = TEXT("label_only");
					Result.Scope = TEXT("directory");
					Result.bBlocking = !bIgnoreLabels;
					return Result;
				}
				Result.Scope = TEXT("explicit");
			}
		}

		Result.Category = bHard ? TEXT("hard") : TEXT("soft");
		Result.bBlocking = bHard;
		return Result;
	}

	TArray<TSharedPtr<FJsonValue>> OpenEditorsForPackages(const TArray<FName>& Packages){
		TArray<TSharedPtr<FJsonValue>> OpenEditors;
		UAssetEditorSubsystem* AssetEditor =
			GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!AssetEditor)
		{
			return OpenEditors;
		}
		for (UObject* Edited : AssetEditor->GetAllEditedAssets())
		{
			UPackage* EditedPackage = Edited ? Edited->GetOutermost() : nullptr;
			if (EditedPackage && Packages.Contains(EditedPackage->GetFName()))
			{
				OpenEditors.Add(MakeShared<FJsonValueString>(Edited->GetPathName()));
			}
		}
		return OpenEditors;
	}

	TSharedPtr<FJsonObject> DeleteFailureDetails(const TArray<FName>& Packages){
		TArray<TSharedPtr<FJsonValue>> Rows;
		TSet<FName> Seen;
		int32 Total = 0;
		LabelCache LabelCache;
		for (const FName& Package : Packages)
		{
			const TArray<ReferenceItem> Items =
				CollectReferences(Package, true, 1, UE::AssetRegistry::EDependencyQuery::NoRequirements);
			Total += Items.Num();
			for (const ReferenceItem& Item : Items)
			{
				if (Rows.Num() >= 10 || Seen.Contains(Item.PackageName))
				{
					continue;
				}
				Seen.Add(Item.PackageName);
				const ReferenceClassification Classification =
					ClassifyReference(
						Package,
						Item.PackageName,
						Item.bHard,
						true,
						&Item.AssetData,
						&LabelCache);
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("package_name"), Item.PackageName.ToString());
				Row->SetStringField(TEXT("object_path"), Item.ObjectPath);
				Row->SetStringField(TEXT("class"), Item.ClassName);
				Row->SetBoolField(TEXT("hard"), Item.bHard);
				Row->SetStringField(TEXT("classification"), Classification.Category);
				Row->SetBoolField(TEXT("blocking"), Classification.bBlocking);
				Rows.Add(MakeShared<FJsonValueObject>(Row));
			}
		}
		TArray<UObject*> LoadedAssets;
		for (const FName& PackageName : Packages)
		{
			UPackage* Package = FindPackage(nullptr, *PackageName.ToString());
			if (!Package)
			{
				continue;
			}
			TArray<UObject*> Objects;
			GetObjectsWithOuter(Package, Objects, false);
			for (UObject* Object : Objects)
			{
				if (Object && Object->IsAsset())
				{
					LoadedAssets.Add(Object);
				}
			}
		}
		TSharedPtr<FJsonObject> MemoryDetails;
		if (LoadedAssets.Num() > 0)
		{
			MemoryDetails = FUnrealMCPUtils::MemoryReferencerDetails(LoadedAssets, 10);
		}
		const auto AttachMemory = [&MemoryDetails](const TSharedPtr<FJsonObject>& Details)
		{
			if (Details.IsValid() && MemoryDetails.IsValid())
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : MemoryDetails->Values)
				{
					Details->SetField(Pair.Key, Pair.Value);
				}
			}
		};
		const int32 MemoryTotal = MemoryDetails.IsValid()
			? static_cast<int32>(MemoryDetails->GetNumberField(TEXT("memory_referencers_total")))
			: 0;
		if (Rows.Num() == 0 && Total == 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("referencer_count"), 0);
			Details->SetBoolField(TEXT("truncated"), false);
			Details->SetArrayField(TEXT("referencers"), Rows);
			Details->SetArrayField(
				TEXT("open_editors"), OpenEditorsForPackages(Packages));
			AttachMemory(Details);
			Details->SetStringField(
				TEXT("hint"),
				MemoryTotal > 0
					? TEXT("In-memory transient objects still reference the asset (see memory_referencers). ")
						TEXT("Restart the editor and delete without force; force on a recently compiled AnimBlueprint can hang.")
					: TEXT("The Asset Registry lists no referencers and no transient editor object was found ")
						TEXT("(GC bookkeeping is ignored). If the asset is still loaded, restart the editor, or retry ")
						TEXT("with force=true for non-AnimBlueprint assets."));
			return Details;
		}
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("referencer_count"), Total);
		Details->SetBoolField(TEXT("truncated"), Total > Rows.Num());
		Details->SetArrayField(TEXT("referencers"), Rows);
		Details->SetArrayField(
			TEXT("open_editors"), OpenEditorsForPackages(Packages));
		AttachMemory(Details);
		return Details;
	}

	TSharedPtr<FJsonObject> DeleteOutcomeDetails(
		const TArray<FString>& Paths,
		const TArray<FName>& Packages,
		const TArray<FString>& MissingPaths){
		TSharedPtr<FJsonObject> Details = DeleteFailureDetails(Packages);
		if (!Details.IsValid())
		{
			Details = MakeShared<FJsonObject>();
		}
		TArray<TSharedPtr<FJsonValue>> Deleted;
		TArray<TSharedPtr<FJsonValue>> Failed;
		TArray<TSharedPtr<FJsonValue>> Missing;
		for (const FString& Path : Paths)
		{
			if (MissingPaths.Contains(Path))
			{
				Missing.Add(MakeShared<FJsonValueString>(Path));
				continue;
			}
			FString FindError;
			const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, FindError);
			if (!AssetData.IsValid())
			{
				Deleted.Add(MakeShared<FJsonValueString>(Path));
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"), Path);
			Row->SetStringField(TEXT("code"), TEXT("DeleteFailed"));
			Failed.Add(MakeShared<FJsonValueObject>(Row));
		}
		Details->SetArrayField(TEXT("deleted"), Deleted);
		Details->SetArrayField(TEXT("failed"), Failed);
		Details->SetArrayField(TEXT("missing"), Missing);
		Details->SetNumberField(TEXT("total"), Paths.Num());
		Details->SetNumberField(TEXT("count"), Paths.Num());
		Details->SetNumberField(TEXT("succeeded"), Deleted.Num());
		Details->SetNumberField(TEXT("failed_count"), Failed.Num());
		Details->SetNumberField(TEXT("missing_count"), Missing.Num());
		Details->SetBoolField(TEXT("ok"), Failed.Num() == 0 && Missing.Num() == 0);
		Details->SetBoolField(TEXT("partial"), Deleted.Num() > 0 && Failed.Num() > 0);
		return Details;
	}

	bool IsWorldPackageInUse(FName PackageName){
		if (!GEditor)
		{
			return false;
		}
		for (const FWorldContext& WorldContext : GEditor->GetWorldContexts())
		{
			const UWorld* World = WorldContext.World();
			if (!World)
			{
				continue;
			}
			if (World->GetOutermost() && World->GetOutermost()->GetFName() == PackageName)
			{
				return true;
			}
			for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
			{
				if (StreamingLevel && StreamingLevel->GetWorldAssetPackageFName() == PackageName)
				{
					return true;
				}
			}
		}
		return false;
	}

	FUnrealMCPResult EnsureAssetRegistryReady();

	const TArray<FString>& ReferenceFieldNames(){
		static const TArray<FString> Names = {
			TEXT("package_name"),
			TEXT("object_path"),
			TEXT("class"),
			TEXT("depth"),
			TEXT("hard"),
			TEXT("soft"),
			TEXT("game"),
		};
		return Names;
	}

	const TArray<FString>& DeletePlanFieldNames(){
		static const TArray<FString> Names = {
			TEXT("package_name"),
			TEXT("class"),
			TEXT("hard"),
			TEXT("classification"),
		};
		return Names;
	}

	const TArray<FString>& ReferenceReportFieldNames(){
		static const TArray<FString> Names = {
			TEXT("package_name"),
			TEXT("object_path"),
			TEXT("class"),
			TEXT("depth"),
			TEXT("hard"),
			TEXT("soft"),
			TEXT("game"),
			TEXT("classification"),
			TEXT("blocking"),
			TEXT("scope"),
			TEXT("label"),
			TEXT("runtime_label"),
			TEXT("recursive"),
			TEXT("exists"),
		};
		return Names;
	}

extern const int32 MaxDeleteManyAssets = 10;

	bool IsGameContentPackage(const FString& PackageName){
		return PackageName.StartsWith(TEXT("/Game/"));
	}

	IAssetRegistry& GetAssetRegistry(){
		return FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	}

	FUnrealMCPResult EnsureAssetRegistryReady(){
		if (GetAssetRegistry().IsLoadingAssets())
		{
			return FUnrealMCPResult::Error(TEXT("RegistryLoading"), TEXT("Asset Registry is still scanning"));
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult EnsureSourceControlAvailable(){
		ISourceControlModule& SourceControl = ISourceControlModule::Get();
		if (!SourceControl.IsEnabled())
		{
			return FUnrealMCPResult::Ok();
		}

		ISourceControlProvider& Provider = SourceControl.GetProvider();
		if (!Provider.IsAvailable())
		{
			Provider.Login();
		}
		if (!Provider.IsAvailable())
		{
			return FUnrealMCPResult::Error(
				TEXT("SourceControlUnavailable"),
				TEXT("Source control is enabled but the provider is unavailable"));
		}
		return FUnrealMCPResult::Ok();
	}

	bool TryParseGameAssetPath(const FString& InPath, FUnrealMCPAssetPath& OutPath, FString& OutError){
		if (!FUnrealMCPUtils::ParseAssetPath(InPath, OutPath, OutError))
		{
			return false;
		}
		if (!IsGameContentPackage(OutPath.PackageName))
		{
			OutError = FString::Printf(TEXT("Asset path must be under /Game: %s"), *OutPath.PackageName);
			return false;
		}

		FText Reason;
		if (!FPackageName::IsValidLongPackageName(OutPath.PackageName, false, &Reason))
		{
			OutError = Reason.ToString();
			return false;
		}
		if (!FName(*OutPath.AssetName).IsValidObjectName(Reason))
		{
			OutError = Reason.ToString();
			return false;
		}
		return true;
	}

	bool PackageExists(const FString& PackageName){
		if (FPackageName::DoesPackageExist(PackageName))
		{
			return true;
		}

		TArray<FAssetData> Assets;
		GetAssetRegistry().GetAssetsByPackageName(*PackageName, Assets);
		return Assets.Num() > 0;
	}

	FUnrealMCPResult CheckSourcePackageStatus(UPackage* Package){
		ISourceControlModule& SourceControl = ISourceControlModule::Get();
		if (!Package || !SourceControl.IsEnabled() || !SourceControl.GetProvider().IsAvailable())
		{
			return FUnrealMCPResult::Ok();
		}

		ISourceControlProvider& Provider = SourceControl.GetProvider();
		TArray<UPackage*> Packages;
		Packages.Add(Package);
		Provider.Execute(ISourceControlOperation::Create<FUpdateStatus>(), Packages);

		const FSourceControlStatePtr State = Provider.GetState(Package, EStateCacheUsage::Use);
		if (!State.IsValid() || State->IsLocal() || !State->IsSourceControlled())
		{
			return FUnrealMCPResult::Ok();
		}
		if (State->IsCheckedOutOther())
		{
			return FUnrealMCPResult::Error(
				TEXT("CheckedOutByOther"),
				FString::Printf(TEXT("Checked out by another user: %s"), *Package->GetName()));
		}
		if (!State->IsCurrent())
		{
			return FUnrealMCPResult::Error(
				TEXT("NotAtHead"),
				FString::Printf(TEXT("Asset is not at head revision: %s"), *Package->GetName()));
		}
		return FUnrealMCPResult::Ok();
	}

	void CollectCdoReferencedObjects(
		TSet<UObject*>& OutReferences,
		double Deadline,
		int32& OutScannedClasses,
		bool& bOutTruncated){
		OutReferences.Reset();
		OutScannedClasses = 0;
		bOutTruncated = false;
		constexpr int32 MaxScannedClasses = 200000;
		for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
		{
			if (OutScannedClasses >= MaxScannedClasses)
			{
				bOutTruncated = true;
				return;
			}
			if (Deadline > 0.0 && FPlatformTime::Seconds() > Deadline)
			{
				bOutTruncated = true;
				return;
			}
			++OutScannedClasses;
			UClass* Class = *ClassIt;
			UObject* ClassDefaultObject = Class->ClassDefaultObject;
			if (!ClassDefaultObject || !ClassDefaultObject->HasAllFlags(RF_ClassDefaultObject) || Class->ClassGeneratedBy != nullptr)
			{
				continue;
			}
			if (Class->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists) || FKismetEditorUtilities::IsClassABlueprintSkeleton(Class))
			{
				continue;
			}

			for (TFieldIterator<FObjectProperty> PropertyIt(Class); PropertyIt; ++PropertyIt)
			{
				UObject* Value = PropertyIt->GetPropertyValue(PropertyIt->ContainerPtrToValuePtr<UObject>(ClassDefaultObject));
				if (Value)
				{
					OutReferences.Add(Value);
				}
			}
		}
	}

	bool IsReferencedByClassDefaultObject(UObject* Asset, const TSet<UObject*>& References){
		return Asset && References.Contains(Asset);
	}

	bool IsOpenEditorWorld(UObject* Asset){
		const UWorld* World = Cast<UWorld>(Asset);
		if (!World || !GEditor)
		{
			return false;
		}

		for (const FWorldContext& WorldContext : GEditor->GetWorldContexts())
		{
			const UWorld* ActiveWorld = WorldContext.World();
			if (!ActiveWorld)
			{
				continue;
			}
			if (ActiveWorld == World)
			{
				return true;
			}

			for (const ULevelStreaming* StreamingLevel : ActiveWorld->GetStreamingLevels())
			{
				if (!StreamingLevel || !StreamingLevel->GetLoadedLevel() || !StreamingLevel->GetLoadedLevel()->GetOuter())
				{
					continue;
				}
				if (Cast<UWorld>(StreamingLevel->GetLoadedLevel()->GetOuter()) == World)
				{
					return true;
				}
			}
		}
		return false;
	}

	FString FindRedirectorObjectPath(const FString& PackageName){
		TArray<FAssetData> Assets;
		GetAssetRegistry().GetAssetsByPackageName(*PackageName, Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClass == TEXT("ObjectRedirector"))
			{
				return Asset.ObjectPath.ToString();
			}
		}
		return FString();
	}

	bool IsContentDirectory(const FString& LongPackagePath){
		FString Filename;
		if (FPackageName::TryConvertLongPackageNameToFilename(LongPackagePath, Filename)
			&& IFileManager::Get().DirectoryExists(*Filename))
		{
			return true;
		}

		TArray<FAssetData> Assets;
		GetAssetRegistry().GetAssetsByPath(*LongPackagePath, Assets, false);
		if (Assets.Num() > 0)
		{
			return true;
		}

		TArray<FString> SubPaths;
		GetAssetRegistry().GetSubPaths(LongPackagePath, SubPaths, false);
		return SubPaths.Num() > 0;
	}

	FUnrealMCPResult CollectRedirectors(
		const FString& InPath,
		bool bRecursive,
		TArray<RedirectorSnapshot>& OutRedirectors){
		FString Path = InPath;
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		Path.TrimStartAndEndInline();
		while (Path.Len() > 1 && Path.EndsWith(TEXT("/")))
		{
			Path.LeftChopInline(1);
		}

		if (Path.Contains(TEXT("*")) || Path.Contains(TEXT("?")))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Asset path must be exact, not a wildcard: %s"), *Path));
		}

		const bool bObjectPath = Path.Contains(TEXT("."));
		FString ParseError;
		FUnrealMCPAssetPath Parsed;
		if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, ParseError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), ParseError);
		}
		if (!Parsed.PackageName.Equals(TEXT("/Game"), ESearchCase::IgnoreCase)
			&& !IsGameContentPackage(Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Asset path must be under /Game: %s"), *Parsed.PackageName));
		}

		TArray<FAssetData> AssetList;
		if (bObjectPath)
		{
			FString FindError;
			TArray<FString> Suggestions;
			const FAssetData AssetData =
				FUnrealMCPUtils::FindAssetData(Path, FindError, Suggestions);
			if (!AssetData.IsValid())
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					FindError,
					FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
			}
			if (AssetData.AssetClass != TEXT("ObjectRedirector"))
			{
				return FUnrealMCPResult::Error(
					TEXT("NotRedirector"),
					FString::Printf(TEXT("'%s' is not a redirector"), *AssetData.ObjectPath.ToString()));
			}
			AssetList.Add(AssetData);
		}
		else
		{
			FString FindError;
			const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, FindError);
			if (AssetData.IsValid())
			{
				if (AssetData.AssetClass != TEXT("ObjectRedirector"))
				{
					return FUnrealMCPResult::Error(
						TEXT("NotRedirector"),
						FString::Printf(TEXT("'%s' is not a redirector"), *AssetData.ObjectPath.ToString()));
				}
				AssetList.Add(AssetData);
			}
			else if (!IsContentDirectory(Parsed.PackageName))
			{
				TArray<FString> Suggestions;
				FString LookupError;
				FUnrealMCPUtils::FindAssetData(Path, LookupError, Suggestions);
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					FindError,
					FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
			}
			else
			{
				FARFilter Filter;
				Filter.bRecursivePaths = bRecursive;
				Filter.PackagePaths.Add(*Parsed.PackageName);
				Filter.ClassNames.Add(TEXT("ObjectRedirector"));
				GetAssetRegistry().GetAssets(Filter, AssetList);
				AssetList.Sort([](const FAssetData& Left, const FAssetData& Right)
				{
					return Left.ObjectPath.LexicalLess(Right.ObjectPath);
				});
			}
		}

		TSet<FName> SeenPackages;
		for (const FAssetData& AssetData : AssetList)
		{
			if (SeenPackages.Contains(AssetData.PackageName))
			{
				continue;
			}
			SeenPackages.Add(AssetData.PackageName);
			if (AssetData.AssetClass != TEXT("ObjectRedirector"))
			{
				return FUnrealMCPResult::Error(
					TEXT("NotRedirector"),
					FString::Printf(TEXT("'%s' is not a redirector"), *AssetData.ObjectPath.ToString()));
			}

			UObjectRedirector* Redirector = Cast<UObjectRedirector>(AssetData.GetAsset());
			if (!Redirector)
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					FString::Printf(TEXT("Failed to load redirector '%s'"), *AssetData.ObjectPath.ToString()));
			}

			RedirectorSnapshot Snapshot;
			Snapshot.ObjectPath = AssetData.ObjectPath.ToString();
			Snapshot.PackageName = AssetData.PackageName.ToString();
			Snapshot.Redirector = Redirector;
			if (Redirector->DestinationObject)
			{
				Snapshot.Destination = Redirector->DestinationObject->GetPathName();
			}
			OutRedirectors.Add(Snapshot);
		}
		return FUnrealMCPResult::Ok();
	}

	bool IsDestinationMarkedForDelete(const FString& PackageName, const UObject* SourceAsset){
		ISourceControlModule& SourceControl = ISourceControlModule::Get();
		if (!SourceControl.IsEnabled() || !SourceControl.GetProvider().IsAvailable())
		{
			return false;
		}

		const FString& Extension = SourceAsset && SourceAsset->IsA<UWorld>()
			? FPackageName::GetMapPackageExtension()
			: FPackageName::GetAssetPackageExtension();
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, Extension))
		{
			return false;
		}

		const FSourceControlStatePtr State = SourceControl.GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
		return State.IsValid() && State->IsDeleted();
	}

	FUnrealMCPResult LoadGameAsset(
		const FString& Path,
		FAssetData& OutAssetData,
		UObject*& OutAsset,
		bool bCollectSuggestions){
		FString Error;
		FUnrealMCPAssetPath Parsed;
		if (!TryParseGameAssetPath(Path, Parsed, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
		}

		TArray<FString> Suggestions;
		OutAssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions, bCollectSuggestions);
		if (!OutAssetData.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
		}
		if (!IsGameContentPackage(OutAssetData.PackageName.ToString()))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Asset path must be under /Game: %s"), *OutAssetData.PackageName.ToString()));
		}

		OutAsset = OutAssetData.GetAsset();
		if (!OutAsset)
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotFound"),
				FString::Printf(TEXT("Failed to load '%s'"), *OutAssetData.ObjectPath.ToString()));
		}
		return FUnrealMCPResult::Ok();
	}

extern const int32 MaxFolderAssets = 100;

	bool IsAssetPackage(const FString& PackageName){
		TArray<FAssetData> Assets;
		GetAssetRegistry().GetAssetsByPackageName(*PackageName, Assets);
		return Assets.Num() > 0;
	}

	bool FolderExists(const FString& FolderPath){
		if (FolderPath.Equals(TEXT("/Game"), ESearchCase::IgnoreCase))
		{
			return true;
		}
		if (AssetViewUtils::DoesFolderExist(FolderPath))
		{
			return true;
		}
		return IsContentDirectory(FolderPath);
	}

	bool NormalizeFolderPath(const FString& InPath, FString& OutPath, FString& OutError){
		FString Path = InPath;
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		Path.TrimStartAndEndInline();
		while (Path.Len() > 1 && Path.EndsWith(TEXT("/")))
		{
			Path.LeftChopInline(1);
		}
		if (Path.IsEmpty())
		{
			OutError = TEXT("Folder path is empty");
			return false;
		}
		if (Path.Contains(TEXT("*")) || Path.Contains(TEXT("?")))
		{
			OutError = FString::Printf(TEXT("Folder path must be exact, not a wildcard: %s"), *Path);
			return false;
		}
		if (Path.Contains(TEXT(".")))
		{
			OutError = FString::Printf(TEXT("Folder path must not include an asset name: %s"), *Path);
			return false;
		}

		FUnrealMCPAssetPath Parsed;
		if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, OutError))
		{
			return false;
		}
		OutPath = Parsed.PackageName;
		if (!OutPath.Equals(TEXT("/Game"), ESearchCase::IgnoreCase) && !IsGameContentPackage(OutPath))
		{
			OutError = FString::Printf(TEXT("Folder path must be under /Game: %s"), *OutPath);
			return false;
		}
		if (!OutPath.Equals(TEXT("/Game"), ESearchCase::IgnoreCase))
		{
			FText Reason;
			if (!FPackageName::IsValidLongPackageName(OutPath, false, &Reason))
			{
				OutError = Reason.ToString();
				return false;
			}
		}
		return true;
	}

	FUnrealMCPResult RequireFolder(const FString& InPath, FString& OutFolder, bool bAllowGameRoot){
		FString Path = InPath;
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		Path.TrimStartAndEndInline();
		if (Path.Contains(TEXT(".")))
		{
			FString FindError;
			if (FUnrealMCPUtils::FindAssetData(Path, FindError).IsValid())
			{
				return FUnrealMCPResult::Error(
					TEXT("NotFolder"),
					FString::Printf(TEXT("'%s' is an asset, not a folder"), *Path));
			}
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Folder path must not include an asset name: %s"), *Path));
		}

		FString Error;
		if (!NormalizeFolderPath(InPath, OutFolder, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
		}
		if (!bAllowGameRoot && OutFolder.Equals(TEXT("/Game"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("This operation cannot target /Game"));
		}
		if (IsAssetPackage(OutFolder))
		{
			return FUnrealMCPResult::Error(
				TEXT("NotFolder"),
				FString::Printf(TEXT("'%s' is an asset, not a folder"), *OutFolder));
		}
		if (!FolderExists(OutFolder))
		{
			TArray<FString> SubPaths;
			IAssetRegistry& Registry =
				FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			Registry.GetSubPaths(FPackageName::GetLongPackagePath(OutFolder), SubPaths, false);
			return FUnrealMCPResult::Error(
				TEXT("FolderNotFound"),
				FString::Printf(TEXT("Folder not found: %s"), *OutFolder),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("folder"),
					OutFolder,
					FUnrealMCPUtils::SuggestNameMatches(SubPaths, OutFolder, 5)));
		}
		return FUnrealMCPResult::Ok();
	}

	bool DirectoryHasFiles(const FString& Directory){
		struct FFileVisitor : public IPlatformFile::FDirectoryVisitor
		{
			bool bHasFile = false;

			virtual bool Visit(const TCHAR* FilenameOrDirectory, bool bIsDirectory) override
			{
				if (!bIsDirectory)
				{
					bHasFile = true;
					return false;
				}
				return true;
			}
		};

		FFileVisitor Visitor;
		IFileManager::Get().IterateDirectoryRecursively(*Directory, Visitor);
		return Visitor.bHasFile;
	}

	bool MakeFolder(const FString& FolderPath, FString& OutError){
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(FolderPath, Filename))
		{
			OutError = FString::Printf(TEXT("Cannot map '%s' to a directory"), *FolderPath);
			return false;
		}
		if (!IFileManager::Get().DirectoryExists(*Filename) && !IFileManager::Get().MakeDirectory(*Filename, true))
		{
			OutError = FString::Printf(TEXT("Failed to create directory '%s'"), *Filename);
			return false;
		}
		GetAssetRegistry().AddPath(FolderPath);
		return true;
	}

	bool DeleteEmptyFolder(const FString& FolderPath){
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(FolderPath, Filename))
		{
			return false;
		}
		if (DirectoryHasFiles(Filename))
		{
			return false;
		}
		if (IFileManager::Get().DirectoryExists(*Filename) && !IFileManager::Get().DeleteDirectory(*Filename, false, true))
		{
			return false;
		}
		GetAssetRegistry().RemovePath(FolderPath);
		return true;
	}

	void MoveFolderColor(const FString& Source, const FString& Dest){
		const TSharedPtr<FLinearColor> Color = AssetViewUtils::LoadColor(Source);
		if (Color.IsValid())
		{
			AssetViewUtils::SaveColor(Dest, Color);
			AssetViewUtils::SaveColor(Source, nullptr);
		}
	}

	FString RemapFolderPath(const FString& SourceFolder, const FString& DestFolder, const FString& Path){
		if (Path.Equals(SourceFolder, ESearchCase::IgnoreCase))
		{
			return DestFolder;
		}
		const FString Prefix = SourceFolder + TEXT("/");
		if (Path.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			return DestFolder + Path.Mid(SourceFolder.Len());
		}
		return Path;
	}

	void AdoptRenamedFolders(const FString& Source, const FString& Dest, TArray<FString> Paths){
		Paths.Add(Source);
		Paths.Sort([](const FString& Left, const FString& Right)
		{
			return Left.Len() < Right.Len();
		});
		for (const FString& OldPath : Paths)
		{
			FString Error;
			MakeFolder(RemapFolderPath(Source, Dest, OldPath), Error);
			MoveFolderColor(OldPath, RemapFolderPath(Source, Dest, OldPath));
		}

		Paths.Sort([](const FString& Left, const FString& Right)
		{
			return Left.Len() > Right.Len();
		});
		for (const FString& OldPath : Paths)
		{
			TArray<FAssetData> Assets;
			GetAssetRegistry().GetAssetsByPath(*OldPath, Assets, false);
			TArray<FString> Children;
			GetAssetRegistry().GetSubPaths(OldPath, Children, false);
			if (Assets.Num() == 0 && Children.Num() == 0)
			{
				DeleteEmptyFolder(OldPath);
			}
		}
	}

	bool RemoveFolderTree(const FString& Folder){
		TArray<FString> Paths;
		GetAssetRegistry().GetSubPaths(Folder, Paths, true);
		Paths.Add(Folder);
		Paths.Sort([](const FString& Left, const FString& Right)
		{
			return Left.Len() > Right.Len();
		});
		for (const FString& Path : Paths)
		{
			TArray<FAssetData> Assets;
			GetAssetRegistry().GetAssetsByPath(*Path, Assets, false);
			TArray<FString> Children;
			GetAssetRegistry().GetSubPaths(Path, Children, false);
			if (Assets.Num() == 0 && Children.Num() == 0)
			{
				DeleteEmptyFolder(Path);
			}
		}
		return !FolderExists(Folder);
	}

	FUnrealMCPResult LoadFolderAssets(const FString& Folder, TArray<FolderAsset>& OutAssets){
		TArray<FAssetData> AssetList;
		GetAssetRegistry().GetAssetsByPath(*Folder, AssetList, true);
		AssetList.Sort([](const FAssetData& Left, const FAssetData& Right)
		{
			return Left.ObjectPath.LexicalLess(Right.ObjectPath);
		});
		if (AssetList.Num() > MaxFolderAssets)
		{
			return FUnrealMCPResult::Error(
				TEXT("TooManyAssets"),
				FString::Printf(TEXT("Folder contains %d assets; the limit is %d"), AssetList.Num(), MaxFolderAssets));
		}

		OutAssets.Reserve(AssetList.Num());
		const double Deadline = FPlatformTime::Seconds() + 2.0;
		for (const FAssetData& AssetData : AssetList)
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				return FUnrealMCPResult::Error(
					TEXT("ScanTimeout"),
					FString::Printf(
						TEXT("Loading '%s' exceeded the 2 second budget after %d of %d assets"),
						*Folder, OutAssets.Num(), AssetList.Num()));
			}
			UObject* Asset = AssetData.GetAsset();
			if (!Asset)
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					FString::Printf(TEXT("Failed to load '%s'"), *AssetData.ObjectPath.ToString()));
			}
			FolderAsset Item;
			Item.AssetData = AssetData;
			Item.Asset = Asset;
			OutAssets.Add(Item);
		}
		return FUnrealMCPResult::Ok();
	}

	bool IsCurrentEditorMap(const UPackage* Package){
		if (!Package || !GEditor)
		{
			return false;
		}
		const UWorld* World = GEditor->GetEditorWorldContext().World();
		return World && World->GetOutermost() == Package;
	}

	FUnrealMCPResult RejectEditorBusy(){
		return FUnrealMCPUtils::RejectEditorBusy();
	}

extern const int32 MaxBatchAssets = 20;

	FUnrealMCPResult PrepareFolderDestination(const FString& Source, const FString& Dest){
		if (Source.Equals(TEXT("/Game"), ESearchCase::IgnoreCase) || Dest.Equals(TEXT("/Game"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("This operation cannot target /Game"));
		}
		if (Dest.Equals(Source, ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
		}
		if (Dest.StartsWith(Source + TEXT("/"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Cannot move a folder into itself"));
		}

		FText Reason;
		if (!FPackageName::IsValidLongPackageName(Dest, false, &Reason))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Reason.ToString());
		}
		if (!IsGameContentPackage(Dest))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Folder path must be under /Game: %s"), *Dest));
		}

		const FString GamePrefix = TEXT("/Game/");
		TArray<FString> Segments;
		Dest.Mid(GamePrefix.Len()).ParseIntoArray(Segments, TEXT("/"), true);
		if (Segments.Num() == 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("This operation cannot target /Game"));
		}

		FString Current = TEXT("/Game");
		for (int32 Index = 0; Index < Segments.Num(); ++Index)
		{
			FText NameReason;
			if (!AssetViewUtils::IsValidFolderName(Segments[Index], NameReason))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidPath"), NameReason.ToString());
			}
			Current = Current / Segments[Index];
			if (IsAssetPackage(Current) || (Index == Segments.Num() - 1 && FolderExists(Current)))
			{
				return FUnrealMCPResult::Error(
					TEXT("DestinationExists"),
					FString::Printf(TEXT("Destination already exists: %s"), *Current));
			}
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult CreateMissingFolderParents(const FString& Folder){
		const FString GamePrefix = TEXT("/Game/");
		TArray<FString> Segments;
		Folder.Mid(GamePrefix.Len()).ParseIntoArray(Segments, TEXT("/"), true);
		FString Current = TEXT("/Game");
		for (int32 Index = 0; Index < Segments.Num() - 1; ++Index)
		{
			Current = Current / Segments[Index];
			if (FolderExists(Current))
			{
				continue;
			}
			FString Error;
			if (!MakeFolder(Current, Error))
			{
				return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
			}
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult ExecuteMoves(
		const TArray<FolderMove>& Moves,
		const FString& FailureMessage,
		int32 TotalItems,
		const TArray<TSharedPtr<FJsonValue>>* MissingItems){
		TArray<TSharedPtr<FJsonValue>> Moved;
		TArray<TSharedPtr<FJsonValue>> Redirectors;
		TArray<TSharedPtr<FJsonValue>> Failed;
		bool bAnyDirty = false;
		if (Moves.Num() > 0)
		{
			TArray<FAssetRenameData> RenameData;
			RenameData.Reserve(Moves.Num());
			for (const FolderMove& Move : Moves)
			{
				RenameData.Add(FAssetRenameData(Move.Asset, Move.NewPackagePath, Move.NewAssetName));
			}

			FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
			AssetToolsModule.Get().RenameAssets(RenameData);
			for (const FolderMove& Move : Moves)
			{
				const FString Actual = Move.Asset ? Move.Asset->GetPathName() : FString();
				if (Actual.Equals(Move.NewObjectPath, ESearchCase::IgnoreCase))
				{
					TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
					Item->SetStringField(TEXT("source"), Move.SourceObjectPath);
					Item->SetStringField(TEXT("destination"), Actual);
					Moved.Add(MakeShareable(new FJsonValueObject(Item)));

					const FString Redirector = FindRedirectorObjectPath(Move.SourcePackageName);
					if (!Redirector.IsEmpty())
					{
						Redirectors.Add(MakeShareable(new FJsonValueString(Redirector)));
					}
					bAnyDirty = bAnyDirty || (Move.Asset && Move.Asset->GetOutermost() && Move.Asset->GetOutermost()->IsDirty());
				}
				else
				{
					Failed.Add(MakeShareable(new FJsonValueString(Move.SourceObjectPath)));
				}
			}
		}

		const int32 MissingCount = MissingItems ? MissingItems->Num() : 0;
		const int32 Total = FMath::Max(TotalItems, Moves.Num() + MissingCount);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("moved"), Moved);
		Payload->SetArrayField(TEXT("redirectors"), Redirectors);
		Payload->SetArrayField(TEXT("failed"), Failed);
		if (MissingItems)
		{
			Payload->SetArrayField(TEXT("missing"), *MissingItems);
		}
		const int32 Succeeded = Moved.Num();
		Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0 && Succeeded == Moves.Num() && MissingCount == 0);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("count"), Total);
		Payload->SetNumberField(TEXT("succeeded"), Succeeded);
		Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
		Payload->SetNumberField(TEXT("missing_count"), MissingCount);
		Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && (Failed.Num() > 0 || MissingCount > 0));
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), bAnyDirty);
		Payload->SetStringField(TEXT("message"), Failed.Num() > 0 || Succeeded < Moves.Num() ? FailureMessage : FString());
		Payload->SetArrayField(TEXT("items"), Moved);
		return FUnrealMCPResult::Ok(Payload);
	}

	FUnrealMCPResult RelocateFolder(const FString& Source, const FString& Dest, const TCHAR* Action){
		const FUnrealMCPResult Prepared = PrepareFolderDestination(Source, Dest);
		if (!Prepared.bOk)
		{
			return Prepared;
		}

		TArray<FString> SubPaths;
		GetAssetRegistry().GetSubPaths(Source, SubPaths, true);

		TArray<FolderAsset> Assets;
		const FUnrealMCPResult Loaded = LoadFolderAssets(Source, Assets);
		if (!Loaded.bOk)
		{
			return Loaded;
		}

		TArray<FolderMove> Moves;
		TSet<FName> CheckedPackages;
		TSet<UObject*> CdoReferences;
		int32 ScannedClasses = 0;
		bool bCdoTruncated = false;
		CollectCdoReferencedObjects(
			CdoReferences,
			FPlatformTime::Seconds() + 2.0,
			ScannedClasses,
			bCdoTruncated);
		if (bCdoTruncated)
		{
			return FUnrealMCPResult::Error(
				TEXT("CdoCheckTruncated"),
				TEXT("Timed out while checking class default object references; retry the operation"));
		}
		Moves.Reserve(Assets.Num());
		for (const FolderAsset& Item : Assets)
		{
			if (IsReferencedByClassDefaultObject(Item.Asset, CdoReferences))
			{
				return FUnrealMCPResult::Error(
					TEXT("CDOReference"),
					FString::Printf(TEXT("'%s' is referenced by a class default object"), *Item.AssetData.ObjectPath.ToString()));
			}
			if (!CheckedPackages.Contains(Item.AssetData.PackageName))
			{
				const FUnrealMCPResult Status = CheckSourcePackageStatus(Item.Asset->GetOutermost());
				if (!Status.bOk)
				{
					return Status;
				}
				CheckedPackages.Add(Item.AssetData.PackageName);
			}

			const FString NewPackageName = RemapFolderPath(Source, Dest, Item.AssetData.PackageName.ToString());
			if (PackageExists(NewPackageName))
			{
				return FUnrealMCPResult::Error(
					TEXT("DestinationExists"),
					FString::Printf(TEXT("Destination already exists: %s"), *NewPackageName));
			}

			FolderMove Move;
			Move.Asset = Item.Asset;
			Move.SourceObjectPath = Item.AssetData.ObjectPath.ToString();
			Move.SourcePackageName = Item.AssetData.PackageName.ToString();
			Move.NewPackagePath = FPackageName::GetLongPackagePath(NewPackageName);
			Move.NewAssetName = FPackageName::GetShortName(NewPackageName);
			Move.NewObjectPath = NewPackageName + TEXT(".") + Move.NewAssetName;
			Moves.Add(Move);
		}

		const FUnrealMCPResult Parents = CreateMissingFolderParents(Dest);
		if (!Parents.bOk)
		{
			return Parents;
		}

		FUnrealMCPResult Executed = ExecuteMoves(
			Moves,
			FString::Printf(TEXT("Failed to %s '%s' to '%s'. See the editor LogAssetTools for the reason."), Action, *Source, *Dest),
			Moves.Num());
		if (!Executed.bOk)
		{
			return Executed;
		}

		const TArray<TSharedPtr<FJsonValue>>* Failed = nullptr;
		if (!Executed.Payload.IsValid() || !Executed.Payload->TryGetArrayField(TEXT("failed"), Failed) || !Failed || Failed->Num() == 0)
		{
			AdoptRenamedFolders(Source, Dest, SubPaths);
		}
		if (Executed.Payload.IsValid())
		{
			Executed.Payload->SetStringField(TEXT("source"), Source);
			Executed.Payload->SetStringField(TEXT("destination"), Dest);
		}
		return Executed;
	}

	bool ReadMoveEntry(
		const TSharedPtr<FJsonValue>& Value,
		const TCHAR* SecondKey,
		FString& OutPath,
		FString& OutSecond,
		FString& OutError){
		const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(ObjectPtr) || !ObjectPtr || !(*ObjectPtr).IsValid())
		{
			OutError = TEXT("Each entry must be an object");
			return false;
		}
		if (!(*ObjectPtr)->TryGetStringField(TEXT("path"), OutPath) || OutPath.IsEmpty())
		{
			OutError = TEXT("path is required");
			return false;
		}
		if (!(*ObjectPtr)->TryGetStringField(SecondKey, OutSecond) || OutSecond.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s is required"), SecondKey);
			return false;
		}
		return true;
	}

	UAssetEditorSubsystem* GetAssetEditor(){
		return GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	}

	TSharedPtr<FJsonObject> EditedAssetToJson(UObject* Asset, UAssetEditorSubsystem* AssetEditor){
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		if (!Asset)
		{
			return Item;
		}
		Item->SetStringField(TEXT("object_path"), Asset->GetPathName());
		Item->SetStringField(TEXT("package_name"), Asset->GetOutermost() ? Asset->GetOutermost()->GetName() : FString());
		Item->SetStringField(TEXT("class"), Asset->GetClass() ? Asset->GetClass()->GetName() : FString());

		TArray<TSharedPtr<FJsonValue>> Editors;
		if (AssetEditor)
		{
			TSet<FName> SeenNames;
			for (IAssetEditorInstance* Editor : AssetEditor->FindEditorsForAsset(Asset))
			{
				if (!Editor)
				{
					continue;
				}
				const FName EditorName = Editor->GetEditorName();
				if (SeenNames.Contains(EditorName))
				{
					continue;
				}
				SeenNames.Add(EditorName);
				Editors.Add(MakeShareable(new FJsonValueString(EditorName.ToString())));
			}
		}
		Item->SetArrayField(TEXT("editors"), Editors);
		return Item;
	}

	FUnrealMCPResult ValidateEditorsToClose(const TArray<UObject*>& Assets){
		for (UObject* Asset : Assets)
		{
			UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
			if (!Asset || !Package)
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotFound"), TEXT("Asset is null"));
			}
			if (IsCurrentEditorMap(Package))
			{
				return FUnrealMCPResult::Error(
					TEXT("LevelInUse"),
					FString::Printf(TEXT("Unable to close the level open in the editor: %s"), *Asset->GetPathName()));
			}
			if (Package->IsDirty())
			{
				return FUnrealMCPResult::Error(
					TEXT("PackageDirty"),
					FString::Printf(TEXT("Package has unsaved changes: %s"), *Package->GetName()));
			}
		}
		return FUnrealMCPResult::Ok();
	}

extern const int32 MaxCollectionPaths = 100;

	FUnrealMCPResult DuplicateOne(const DuplicatePlan& Plan, FString& OutDestination){
		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
		UObject* Copy = AssetToolsModule.Get().DuplicateAsset(Plan.DestinationAssetName, Plan.DestinationPackagePath, Plan.Asset);
		if (!Copy)
		{
			return FUnrealMCPResult::Error(
				TEXT("DuplicateFailed"),
				FString::Printf(TEXT("Failed to duplicate '%s' to '%s'"), *Plan.SourceObjectPath, *Plan.DestinationObjectPath));
		}

		ISourceControlModule& SourceControl = ISourceControlModule::Get();
		const bool bSourceControlReady = SourceControl.IsEnabled() && SourceControl.GetProvider().IsAvailable();
		FString Error;
		if (!bSourceControlReady)
		{
			if (!FUnrealMCPUtils::SaveNewAsset(Copy, true, Error))
			{
				return FUnrealMCPResult::Error(TEXT("DuplicateFailed"), Error);
			}
		}
		else if (!FPackageName::DoesPackageExist(Copy->GetOutermost()->GetName()))
		{
			return FUnrealMCPResult::Error(
				TEXT("DuplicateFailed"),
				FString::Printf(TEXT("Duplicate of '%s' was not saved to disk"), *Plan.SourceObjectPath));
		}

		OutDestination = Copy->GetPathName();
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult ExecuteDuplicates(const TArray<DuplicatePlan>& Plans){
		TArray<TSharedPtr<FJsonValue>> Duplicated;
		TArray<TSharedPtr<FJsonValue>> Failed;
		for (const DuplicatePlan& Plan : Plans)
		{
			FString Destination;
			const FUnrealMCPResult Copied = DuplicateOne(Plan, Destination);
			if (!Copied.bOk)
			{
				Failed.Add(MakeShareable(new FJsonValueString(Plan.SourceObjectPath)));
				continue;
			}

			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("source"), Plan.SourceObjectPath);
			Item->SetStringField(TEXT("destination"), Destination);
			Duplicated.Add(MakeShareable(new FJsonValueObject(Item)));
		}

		bool bAnyDirty = false;
		for (const DuplicatePlan& Plan : Plans)
		{
			if (const UPackage* Package = FindPackage(nullptr, *Plan.DestinationPackageName))
			{
				bAnyDirty = bAnyDirty || Package->IsDirty();
			}
		}

		const int32 Total = Plans.Num();
		const int32 Succeeded = Duplicated.Num();
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("duplicated"), Duplicated);
		Payload->SetArrayField(TEXT("failed"), Failed);
		Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0 && Succeeded == Total);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("count"), Total);
		Payload->SetNumberField(TEXT("succeeded"), Succeeded);
		Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
		Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Succeeded < Total);
		Payload->SetBoolField(TEXT("save_requested"), true);
		Payload->SetBoolField(TEXT("saved"), Total > 0 && Succeeded == Total);
		Payload->SetNumberField(TEXT("saved_count"), Succeeded);
		Payload->SetBoolField(TEXT("dirty"), bAnyDirty);
		if (Succeeded == 0 && Total > 0)
		{
			Payload->SetStringField(TEXT("message"), TEXT("Failed to duplicate assets"));
		}
		return FUnrealMCPResult::Ok(Payload);
	}

	bool ParseShareType(const FString& Text, ECollectionShareType::Type& OutType, FString& OutError){
		if (Text.Equals(TEXT("local"), ESearchCase::IgnoreCase))
		{
			OutType = ECollectionShareType::CST_Local;
			return true;
		}
		if (Text.Equals(TEXT("private"), ESearchCase::IgnoreCase))
		{
			OutType = ECollectionShareType::CST_Private;
			return true;
		}
		if (Text.Equals(TEXT("shared"), ESearchCase::IgnoreCase))
		{
			OutType = ECollectionShareType::CST_Shared;
			return true;
		}
		OutError = TEXT("share must be local, private, or shared");
		return false;
	}

	bool ParseStorageMode(const FString& Text, ECollectionStorageMode::Type& OutMode, FString& OutError){
		if (Text.Equals(TEXT("static"), ESearchCase::IgnoreCase))
		{
			OutMode = ECollectionStorageMode::Static;
			return true;
		}
		if (Text.Equals(TEXT("dynamic"), ESearchCase::IgnoreCase))
		{
			OutMode = ECollectionStorageMode::Dynamic;
			return true;
		}
		OutError = TEXT("storage must be static or dynamic");
		return false;
	}

	ICollectionManager& GetCollectionManager(){
		return FCollectionManagerModule::GetModule().Get();
	}

	FUnrealMCPResult CollectionNotFound(
		const FString& Name,
		ECollectionShareType::Type ShareType){
		TArray<FName> Names;
		GetCollectionManager().GetCollectionNames(ShareType, Names);
		TArray<FString> Candidates;
		Candidates.Reserve(Names.Num());
		for (const FName& Collection : Names)
		{
			Candidates.Add(Collection.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("CollectionNotFound"),
			FString::Printf(TEXT("Collection not found: %s"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("collection"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, Name, 5)));
	}

	FUnrealMCPResult RequireStaticCollection(const FString& Name, ECollectionShareType::Type ShareType){
		ICollectionManager& Manager = GetCollectionManager();
		if (!Manager.CollectionExists(*Name, ShareType))
		{
			return CollectionNotFound(Name, ShareType);
		}

		ECollectionStorageMode::Type StorageMode = ECollectionStorageMode::Static;
		if (!Manager.GetCollectionStorageMode(*Name, ShareType, StorageMode) || StorageMode != ECollectionStorageMode::Static)
		{
			return FUnrealMCPResult::Error(TEXT("NotStatic"), TEXT("Only a static collection stores an asset list"));
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult ResolveCollectionPaths(const TSharedPtr<FJsonObject>& Params, TArray<FName>& OutObjectPaths){
		if (!Params.IsValid() || !Params->HasField(TEXT("paths")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths is required"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(TEXT("paths"), Values) || !Values)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths must be an array of strings"));
		}
		if (Values->Num() == 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths is empty"));
		}
		if (Values->Num() > MaxCollectionPaths)
		{
			return FUnrealMCPResult::Error(
				TEXT("TooManyAssets"),
				FString::Printf(TEXT("paths contains %d entries; the limit is %d"), Values->Num(), MaxCollectionPaths));
		}

		TSet<FName> Seen;
		OutObjectPaths.Reserve(Values->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString Path;
			if (!Value.IsValid() || !Value->TryGetString(Path) || Path.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths must be an array of strings"));
			}
			if (Path.Contains(TEXT("*")) || Path.Contains(TEXT("?")))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidPath"),
					FString::Printf(TEXT("Asset path must be exact, not a wildcard: %s"), *Path));
			}

			FString Error;
			TArray<FString> Suggestions;
			const FAssetData AssetData =
				FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
			if (!AssetData.IsValid())
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					Error,
					FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
			}
			if (!AssetData.PackageName.ToString().StartsWith(TEXT("/Game/")))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidPath"),
					FString::Printf(TEXT("Asset path must be under /Game: %s"), *AssetData.PackageName.ToString()));
			}
			if (Seen.Contains(AssetData.ObjectPath))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("Duplicate path: %s"), *AssetData.ObjectPath.ToString()));
			}
			Seen.Add(AssetData.ObjectPath);
			OutObjectPaths.Add(AssetData.ObjectPath);
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult UpdateCollectionMembers(const TSharedPtr<FJsonObject>& Params, bool bAdd){
		const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
		}

		FString ShareError;
		ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
		if (!ParseShareType(FUnrealMCPUtils::GetStringParam(Params, TEXT("share")), ShareType, ShareError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
		}

		const FUnrealMCPResult StaticCollection = RequireStaticCollection(Name, ShareType);
		if (!StaticCollection.bOk)
		{
			return StaticCollection;
		}

		TArray<FName> ObjectPaths;
		const FUnrealMCPResult Resolved = ResolveCollectionPaths(Params, ObjectPaths);
		if (!Resolved.bOk)
		{
			return Resolved;
		}

		ICollectionManager& Manager = GetCollectionManager();
		TArray<FName> Existing;
		Manager.GetObjectsInCollection(*Name, ShareType, Existing, ECollectionRecursionFlags::Self);
		const TSet<FName> ExistingSet(Existing);

		TArray<FName> ToChange;
		TArray<TSharedPtr<FJsonValue>> Skipped;
		for (const FName ObjectPath : ObjectPaths)
		{
			const bool bPresent = ExistingSet.Contains(ObjectPath);
			if (bAdd == bPresent)
			{
				Skipped.Add(MakeShareable(new FJsonValueString(ObjectPath.ToString())));
			}
			else
			{
				ToChange.Add(ObjectPath);
			}
		}

		if (ToChange.Num() > 0)
		{
			int32 ChangedCount = 0;
			const bool bUpdated = bAdd
				? Manager.AddToCollection(*Name, ShareType, ToChange, &ChangedCount)
				: Manager.RemoveFromCollection(*Name, ShareType, ToChange, &ChangedCount);
			if (!bUpdated)
			{
				return FUnrealMCPResult::Error(TEXT("CollectionUpdateFailed"), Manager.GetLastError().ToString());
			}
		}

		TArray<TSharedPtr<FJsonValue>> Changed;
		Changed.Reserve(ToChange.Num());
		for (const FName ObjectPath : ToChange)
		{
			Changed.Add(MakeShareable(new FJsonValueString(ObjectPath.ToString())));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Name);
		Payload->SetStringField(TEXT("share"), FString(ECollectionShareType::ToString(ShareType)).ToLower());
		Payload->SetArrayField(TEXT("changed"), Changed);
		Payload->SetArrayField(TEXT("skipped"), Skipped);
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetNumberField(TEXT("total"), ObjectPaths.Num());
		Payload->SetNumberField(TEXT("count"), ObjectPaths.Num());
		Payload->SetNumberField(TEXT("succeeded"), Changed.Num());
		Payload->SetNumberField(TEXT("skipped_count"), Skipped.Num());
		Payload->SetArrayField(TEXT("failed"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("failed_count"), 0);
		Payload->SetBoolField(TEXT("partial"), false);
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), false);
		return FUnrealMCPResult::Ok(Payload);
	}

extern const int32 MaxRegistryTags = 256;

extern const int32 MaxFolderReferenceAssets = 500;

	FString ShareTypeString(ECollectionShareType::Type ShareType){
		return FString(ECollectionShareType::ToString(ShareType)).ToLower();
	}

	FUnrealMCPResult ReadCollectionIdentity(
		const TSharedPtr<FJsonObject>& Params,
		FString& OutName,
		ECollectionShareType::Type& OutShareType){
		OutName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (OutName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
		}

		FString ShareError;
		if (!ParseShareType(FUnrealMCPUtils::GetStringParam(Params, TEXT("share")), OutShareType, ShareError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
		}
		return FUnrealMCPResult::Ok();
	}

	bool IsWritableRegistryProperty(const FProperty* Property){
		return Property
			&& Property->HasAnyPropertyFlags(CPF_AssetRegistrySearchable)
			&& Property->HasAnyPropertyFlags(CPF_Edit)
			&& !Property->HasAnyPropertyFlags(CPF_EditConst | CPF_Deprecated | CPF_Transient);
	}

	FUnrealMCPResult RejectDedicatedClass(const UClass* Class){
		struct FDedicated
		{
			const UClass* Base = nullptr;
			const TCHAR* Tool = nullptr;
		};
		const TArray<FDedicated> Dedicated = {
			{UWorld::StaticClass(), TEXT("level_create")},
			{UBlueprint::StaticClass(), TEXT("blueprint_create")},
			{UDataTable::StaticClass(), TEXT("datatable_create")},
			{UUserDefinedStruct::StaticClass(), TEXT("struct_create")},
			{UUserDefinedEnum::StaticClass(), TEXT("enum_create")},
			{UBehaviorTree::StaticClass(), TEXT("behaviortree_create")},
			{UBlackboardData::StaticClass(), TEXT("blackboard_create")},
			{ULevelSequence::StaticClass(), TEXT("sequencer asset creation is not exposed; use asset_duplicate on a template")},
		};
		for (const FDedicated& Entry : Dedicated)
		{
			if (Entry.Base && Class && Class->IsChildOf(Entry.Base))
			{
				return FUnrealMCPResult::Error(
					TEXT("UseDedicatedTool"),
					FString::Printf(
						TEXT("'%s' must be created with %s, not asset_create"),
						*Class->GetName(),
						Entry.Tool));
			}
		}
		return FUnrealMCPResult::Ok();
	}

	UFactory* FindFactoryForClass(UClass* Class){
		UFactory* Exact = nullptr;
		UFactory* Subclass = nullptr;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* FactoryClass = *It;
			if (!FactoryClass
				|| !FactoryClass->IsChildOf(UFactory::StaticClass())
				|| FactoryClass->HasAnyClassFlags(CLASS_Abstract))
			{
				continue;
			}
			UFactory* Factory = FactoryClass->GetDefaultObject<UFactory>();
			if (!Factory || !Factory->CanCreateNew())
			{
				continue;
			}
			UClass* Supported = Factory->GetSupportedClass();
			if (!Supported)
			{
				continue;
			}
			if (Supported == Class)
			{
				Exact = Factory;
				break;
			}
			if (!Subclass && Supported->IsChildOf(Class))
			{
				Subclass = Factory;
			}
		}
		return Exact ? Exact : Subclass;
	}
}

FUnrealMCPResult FUnrealMCPAssetHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("search"))
	{
		return HandleSearch(Params);
	}
	if (Method == TEXT("search_by_property"))
	{
		return HandleSearchByProperty(Params);
	}
	if (Method == TEXT("exists"))
	{
		return HandleExists(Params);
	}	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	if (Method == TEXT("locate"))
	{
		return HandleLocate(Params);
	}
	if (Method == TEXT("get_references"))
	{
		return HandleGetReferences(Params);
	}
	if (Method == TEXT("get_reference_report"))
	{
		return HandleGetReferenceReport(Params);
	}
	if (Method == TEXT("get_delete_plan"))
	{
		return HandleGetDeletePlan(Params);
	}
	if (Method == TEXT("move"))
	{
		return HandleMove(Params);
	}
	if (Method == TEXT("rename"))
	{
		return HandleRename(Params);
	}
	if (Method == TEXT("duplicate"))
	{
		return HandleDuplicate(Params);
	}
	if (Method == TEXT("duplicate_many"))
	{
		return HandleDuplicateMany(Params);
	}
	if (Method == TEXT("duplicate_folder"))
	{
		return HandleDuplicateFolder(Params);
	}
	if (Method == TEXT("delete"))
	{
		return HandleDelete(Params);
	}
	if (Method == TEXT("delete_many"))
	{
		return HandleDeleteMany(Params);
	}
	if (Method == TEXT("save_dirty"))
	{
		return HandleSaveDirty(Params);
	}
	if (Method == TEXT("fixup_redirectors"))
	{
		return HandleFixupRedirectors(Params);
	}
	if (Method == TEXT("list"))
	{
		return HandleList(Params);
	}
	if (Method == TEXT("create_folder"))
	{
		return HandleCreateFolder(Params);
	}
	if (Method == TEXT("rename_folder"))
	{
		return HandleRenameFolder(Params);
	}
	if (Method == TEXT("move_folder"))
	{
		return HandleMoveFolder(Params);
	}
	if (Method == TEXT("move_many"))
	{
		return HandleMoveMany(Params);
	}
	if (Method == TEXT("rename_many"))
	{
		return HandleRenameMany(Params);
	}
	if (Method == TEXT("list_editors"))
	{
		return HandleListEditors(Params);
	}
	if (Method == TEXT("close_editors"))
	{
		return HandleCloseEditors(Params);
	}
	if (Method == TEXT("delete_folder"))
	{
		return HandleDeleteFolder(Params);
	}
	if (Method == TEXT("save"))
	{
		return HandleSave(Params);
	}
	if (Method == TEXT("list_dirty"))
	{
		return HandleListDirty(Params);
	}
	if (Method == TEXT("reload"))
	{
		return HandleReload(Params);
	}
	if (Method == TEXT("list_collections"))
	{
		return HandleListCollections(Params);
	}
	if (Method == TEXT("list_collection_assets"))
	{
		return HandleListCollectionAssets(Params);
	}
	if (Method == TEXT("create_collection"))
	{
		return HandleCreateCollection(Params);
	}
	if (Method == TEXT("collection_add"))
	{
		return HandleCollectionAdd(Params);
	}
	if (Method == TEXT("collection_remove"))
	{
		return HandleCollectionRemove(Params);
	}
	if (Method == TEXT("rename_collection"))
	{
		return HandleRenameCollection(Params);
	}
	if (Method == TEXT("delete_collection"))
	{
		return HandleDeleteCollection(Params);
	}
	if (Method == TEXT("reparent_collection"))
	{
		return HandleReparentCollection(Params);
	}
	if (Method == TEXT("get_tags"))
	{
		return HandleGetTags(Params);
	}
	if (Method == TEXT("set_tags"))
	{
		return HandleSetTags(Params);
	}
	if (Method == TEXT("get_folder_references"))
	{
		return HandleGetFolderReferences(Params);
	}
	if (Method == TEXT("resave"))
	{
		return HandleResave(Params);
	}
	if (Method == TEXT("get_properties"))
	{
		return HandleGetProperties(Params);
	}
	if (Method == TEXT("set_properties"))
	{
		return HandleSetProperties(Params);
	}
	if (Method == TEXT("create"))
	{
		return HandleCreate(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}





FUnrealMCPResult FUnrealMCPAssetHandler::RelocateAsset(const FAssetData& AssetData, UObject* Asset, const FString& NewPackagePath, const FString& NewAssetName) const
{
	const FString SourcePackageName = AssetData.PackageName.ToString();
	const FString SourceObjectPath = AssetData.ObjectPath.ToString();
	const FString NewPackageName = NewPackagePath / NewAssetName;
	const FString NewObjectPath = NewPackageName + TEXT(".") + NewAssetName;

	FText Reason;
	if (!FName(*NewAssetName).IsValidObjectName(Reason) || !FPackageName::IsValidLongPackageName(NewPackageName, false, &Reason))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Reason.ToString());
	}
	if (!_AssetHandler::IsGameContentPackage(NewPackageName))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidPath"),
			FString::Printf(TEXT("Asset path must be under /Game: %s"), *NewPackageName));
	}
	if (NewPackageName.Equals(SourcePackageName, ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
	}
	if (_AssetHandler::PackageExists(NewPackageName))
	{
		return FUnrealMCPResult::Error(
			TEXT("DestinationExists"),
			FString::Printf(TEXT("Destination already exists: %s"), *NewPackageName));
	}

	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), FString::Printf(TEXT("Failed to load '%s'"), *SourceObjectPath));
	}

	const FUnrealMCPResult Status = _AssetHandler::CheckSourcePackageStatus(Asset->GetOutermost());
	if (!Status.bOk)
	{
		return Status;
	}
	TSet<UObject*> CdoReferences;
	int32 ScannedClasses = 0;
	bool bCdoTruncated = false;
	_AssetHandler::CollectCdoReferencedObjects(
		CdoReferences,
		FPlatformTime::Seconds() + 2.0,
		ScannedClasses,
		bCdoTruncated);
	if (bCdoTruncated)
	{
		return FUnrealMCPResult::Error(
			TEXT("CdoCheckTruncated"),
			TEXT("Timed out while checking class default object references; retry the operation"));
	}
	if (_AssetHandler::IsReferencedByClassDefaultObject(Asset, CdoReferences))
	{
		return FUnrealMCPResult::Error(
			TEXT("CDOReference"),
			FString::Printf(TEXT("'%s' is referenced by a class default object"), *SourceObjectPath));
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	TArray<FAssetRenameData> RenameData;
	RenameData.Add(FAssetRenameData(Asset, NewPackagePath, NewAssetName));
	const bool bRenamed = AssetToolsModule.Get().RenameAssets(RenameData);
	const FString ActualPath = Asset->GetPathName();
	if (!bRenamed || !ActualPath.Equals(NewObjectPath, ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(
			TEXT("MoveFailed"),
			FString::Printf(TEXT("Failed to move '%s' to '%s'. See the editor LogAssetTools for the reason."), *SourceObjectPath, *NewObjectPath));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("source"), SourceObjectPath);
	Payload->SetStringField(TEXT("destination"), ActualPath);
	Payload->SetStringField(TEXT("redirector"), _AssetHandler::FindRedirectorObjectPath(SourcePackageName));
	return FUnrealMCPResult::Ok(Payload);
}








