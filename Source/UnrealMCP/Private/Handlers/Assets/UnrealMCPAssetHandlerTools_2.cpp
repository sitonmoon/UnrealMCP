// Methods split out of UnrealMCPAssetHandler.cpp as an independent translation unit.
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
#include "Handlers/Assets/UnrealMCPAssetHandlerShared.h"

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDuplicateMany(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("duplicates"), Entries) || !Entries)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duplicates must be an array of {path, destination}"));
	}
	if (Entries->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duplicates is empty"));
	}
	if (Entries->Num() > _AssetHandler::MaxBatchAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("duplicates contains %d entries; the limit is %d"), Entries->Num(), _AssetHandler::MaxBatchAssets));
	}

	struct PendingDuplicate
	{
		FAssetData AssetData;
		UObject* Asset = nullptr;
		FString Destination;
	};

	TArray<PendingDuplicate> Pending;
	TSet<FName> SourcePackages;
	Pending.Reserve(Entries->Num());
	for (const TSharedPtr<FJsonValue>& Entry : *Entries)
	{
		FString Path;
		FString Destination;
		FString Error;
		if (!_AssetHandler::ReadMoveEntry(Entry, TEXT("destination"), Path, Destination, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}

		FAssetData AssetData;
		UObject* Asset = nullptr;
		const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset);
		if (!Loaded.bOk)
		{
			return Loaded;
		}
		if (SourcePackages.Contains(AssetData.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate source package: %s"), *AssetData.PackageName.ToString()));
		}
		SourcePackages.Add(AssetData.PackageName);

		PendingDuplicate Item;
		Item.AssetData = AssetData;
		Item.Asset = Asset;
		Item.Destination = Destination;
		Pending.Add(Item);
	}

	TArray<_AssetHandler::DuplicatePlan> Plans;
	TSet<FName> DestinationPackages;
	Plans.Reserve(Pending.Num());
	for (const PendingDuplicate& Item : Pending)
	{
		FString Error;
		FUnrealMCPAssetPath DestinationPath;
		if (!_AssetHandler::TryParseGameAssetPath(Item.Destination, DestinationPath, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
		}

		const FName DestinationPackage(*DestinationPath.PackageName);
		if (DestinationPackage == Item.AssetData.PackageName)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
		}
		if (DestinationPackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate destination package: %s"), *DestinationPath.PackageName));
		}
		if (SourcePackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Destination is another asset in this batch: %s"), *DestinationPath.PackageName));
		}
		if (_AssetHandler::PackageExists(DestinationPath.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationExists"),
				FString::Printf(TEXT("Destination already exists: %s"), *DestinationPath.PackageName));
		}
		if (_AssetHandler::IsDestinationMarkedForDelete(DestinationPath.PackageName, Item.Asset))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationDeleted"),
				FString::Printf(TEXT("Destination is marked for delete in source control: %s"), *DestinationPath.PackageName));
		}

		DestinationPackages.Add(DestinationPackage);
		_AssetHandler::DuplicatePlan Plan;
		Plan.Asset = Item.Asset;
		Plan.SourceObjectPath = Item.AssetData.ObjectPath.ToString();
		Plan.DestinationAssetName = DestinationPath.AssetName;
		Plan.DestinationPackagePath = DestinationPath.PackagePath;
		Plan.DestinationPackageName = DestinationPath.PackageName;
		Plan.DestinationObjectPath = DestinationPath.ObjectPath;
		Plans.Add(Plan);
	}

	return _AssetHandler::ExecuteDuplicates(Plans);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDuplicateFolder(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Source;
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Source, false);
	if (!Required.bOk)
	{
		return Required;
	}

	FString Destination;
	FString Error;
	if (!_AssetHandler::NormalizeFolderPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("destination")), Destination, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}
	if (Destination.StartsWith(Source + TEXT("/"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Cannot duplicate a folder into itself"));
	}

	const FUnrealMCPResult Prepared = _AssetHandler::PrepareFolderDestination(Source, Destination);
	if (!Prepared.bOk)
	{
		return Prepared;
	}

	TArray<_AssetHandler::FolderAsset> Assets;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadFolderAssets(Source, Assets);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	TMap<FName, const _AssetHandler::FolderAsset*> ByPackage;
	for (const _AssetHandler::FolderAsset& Item : Assets)
	{
		if (Item.AssetData.AssetClass == TEXT("ObjectRedirector"))
		{
			continue;
		}
		const _AssetHandler::FolderAsset*& Existing = ByPackage.FindOrAdd(Item.AssetData.PackageName);
		const FString ShortName = FPackageName::GetShortName(Item.AssetData.PackageName.ToString());
		if (!Existing || Item.AssetData.AssetName.ToString().Equals(ShortName, ESearchCase::IgnoreCase))
		{
			Existing = &Item;
		}
	}

	TArray<_AssetHandler::DuplicatePlan> Plans;
	Plans.Reserve(ByPackage.Num());
	for (const TPair<FName, const _AssetHandler::FolderAsset*>& Pair : ByPackage)
	{
		const _AssetHandler::FolderAsset& Item = *Pair.Value;
		const FString NewPackageName = _AssetHandler::RemapFolderPath(Source, Destination, Item.AssetData.PackageName.ToString());
		if (_AssetHandler::PackageExists(NewPackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationExists"),
				FString::Printf(TEXT("Destination already exists: %s"), *NewPackageName));
		}
		if (_AssetHandler::IsDestinationMarkedForDelete(NewPackageName, Item.Asset))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationDeleted"),
				FString::Printf(TEXT("Destination is marked for delete in source control: %s"), *NewPackageName));
		}

		_AssetHandler::DuplicatePlan Plan;
		Plan.Asset = Item.Asset;
		Plan.SourceObjectPath = Item.AssetData.ObjectPath.ToString();
		Plan.DestinationPackageName = NewPackageName;
		Plan.DestinationPackagePath = FPackageName::GetLongPackagePath(NewPackageName);
		Plan.DestinationAssetName = FPackageName::GetShortName(NewPackageName);
		Plan.DestinationObjectPath = NewPackageName + TEXT(".") + Plan.DestinationAssetName;
		Plans.Add(Plan);
	}

	const FUnrealMCPResult Parents = _AssetHandler::CreateMissingFolderParents(Destination);
	if (!Parents.bOk)
	{
		return Parents;
	}

	TArray<FString> SubPaths;
	_AssetHandler::GetAssetRegistry().GetSubPaths(Source, SubPaths, true);
	SubPaths.Add(Source);
	for (const FString& SubPath : SubPaths)
	{
		if (!_AssetHandler::MakeFolder(_AssetHandler::RemapFolderPath(Source, Destination, SubPath), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
	}

	FUnrealMCPResult Executed = _AssetHandler::ExecuteDuplicates(Plans);
	if (Executed.bOk && Executed.Payload.IsValid())
	{
		Executed.Payload->SetStringField(TEXT("source"), Source);
		Executed.Payload->SetStringField(TEXT("destination"), Destination);
	}
	return Executed;
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleListCollections(const TSharedPtr<FJsonObject>& Params) const
{
	const FString ShareText = FUnrealMCPUtils::GetStringParam(Params, TEXT("share"));
	TArray<ECollectionShareType::Type> ShareTypes;
	if (ShareText.IsEmpty())
	{
		ShareTypes.Add(ECollectionShareType::CST_Local);
		ShareTypes.Add(ECollectionShareType::CST_Private);
		ShareTypes.Add(ECollectionShareType::CST_Shared);
	}
	else
	{
		ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
		FString Error;
		if (!_AssetHandler::ParseShareType(ShareText, ShareType, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		ShareTypes.Add(ShareType);
	}

	ICollectionManager& Manager = _AssetHandler::GetCollectionManager();
	TArray<TSharedPtr<FJsonValue>> Collections;
	for (const ECollectionShareType::Type ShareType : ShareTypes)
	{
		TArray<FName> Names;
		Manager.GetCollectionNames(ShareType, Names);
		Names.Sort(FNameLexicalLess());
		for (const FName Name : Names)
		{
			ECollectionStorageMode::Type StorageMode = ECollectionStorageMode::Static;
			Manager.GetCollectionStorageMode(Name, ShareType, StorageMode);
			const TOptional<FCollectionNameType> Parent = Manager.GetParentCollection(Name, ShareType);

			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("name"), Name.ToString());
			Item->SetStringField(TEXT("share"), FString(ECollectionShareType::ToString(ShareType)).ToLower());
			Item->SetStringField(TEXT("storage"), FString(ECollectionStorageMode::ToString(StorageMode)).ToLower());
			Item->SetStringField(TEXT("parent"), Parent.IsSet() ? Parent.GetValue().Name.ToString() : FString());
			Collections.Add(MakeShareable(new FJsonValueObject(Item)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("collections"), Collections);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("collections"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleListCollectionAssets(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	FString ShareError;
	ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
	if (!_AssetHandler::ParseShareType(FUnrealMCPUtils::GetStringParam(Params, TEXT("share")), ShareType, ShareError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
	}

	const FUnrealMCPResult StaticCollection = _AssetHandler::RequireStaticCollection(Name, ShareType);
	if (!StaticCollection.bOk)
	{
		return StaticCollection;
	}

	TArray<FName> ObjectPaths;
	_AssetHandler::GetCollectionManager().GetObjectsInCollection(*Name, ShareType, ObjectPaths, ECollectionRecursionFlags::Self);
	ObjectPaths.Sort(FNameLexicalLess());

	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	TArray<TSharedPtr<FJsonValue>> Assets;
	const int32 End = FMath::Min(ObjectPaths.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Assets.Add(MakeShareable(new FJsonValueString(ObjectPaths[Index].ToString())));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("share"), FString(ECollectionShareType::ToString(ShareType)).ToLower());
	Payload->SetNumberField(TEXT("total"), ObjectPaths.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Assets.Num());
	Payload->SetBoolField(TEXT("truncated"), ObjectPaths.Num() > End);
	Payload->SetArrayField(TEXT("assets"), Assets);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCreateCollection(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	const FString ShareText = FUnrealMCPUtils::GetStringParam(Params, TEXT("share"), TEXT("local"));
	FString ShareError;
	ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
	if (!_AssetHandler::ParseShareType(ShareText, ShareType, ShareError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
	}

	const FString StorageText = FUnrealMCPUtils::GetStringParam(Params, TEXT("storage"), TEXT("static"));
	FString StorageError;
	ECollectionStorageMode::Type StorageMode = ECollectionStorageMode::Static;
	if (!_AssetHandler::ParseStorageMode(StorageText, StorageMode, StorageError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), StorageError);
	}

	ICollectionManager& Manager = _AssetHandler::GetCollectionManager();
	if (!Manager.IsValidCollectionName(Name, ShareType))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidName"), Manager.GetLastError().ToString());
	}
	if (Manager.CollectionExists(*Name, ShareType))
	{
		return FUnrealMCPResult::Error(
			TEXT("CollectionExists"),
			FString::Printf(TEXT("Collection already exists: %s"), *Name));
	}
	if (!Manager.CreateCollection(*Name, ShareType, StorageMode))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Manager.GetLastError().ToString());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("share"), FString(ECollectionShareType::ToString(ShareType)).ToLower());
	Payload->SetStringField(TEXT("storage"), FString(ECollectionStorageMode::ToString(StorageMode)).ToLower());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCollectionAdd(const TSharedPtr<FJsonObject>& Params) const
{
	return _AssetHandler::UpdateCollectionMembers(Params, true);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCollectionRemove(const TSharedPtr<FJsonObject>& Params) const
{
	return _AssetHandler::UpdateCollectionMembers(Params, false);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleResave(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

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
	if (Values->Num() > _AssetHandler::MaxBatchAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyAssets"),
			FString::Printf(TEXT("paths contains %d entries; the limit is %d"), Values->Num(), _AssetHandler::MaxBatchAssets));
	}

	struct ResaveItem
	{
		UPackage* Package = nullptr;
		FString PackageName;
		bool bLevelNotOnDisk = false;
	};

	TArray<ResaveItem> Items;
	TSet<FName> SeenPackages;
	Items.Reserve(Values->Num());
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		FString Path;
		if (!Value.IsValid() || !Value->TryGetString(Path) || Path.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths must be an array of strings"));
		}

		FAssetData AssetData;
		UObject* Asset = nullptr;
		const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset);
		if (!Loaded.bOk)
		{
			return Loaded;
		}
		if (SeenPackages.Contains(AssetData.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate source package: %s"), *AssetData.PackageName.ToString()));
		}
		SeenPackages.Add(AssetData.PackageName);

		ResaveItem Item;
		Item.Package = Asset->GetOutermost();
		Item.PackageName = Item.Package ? Item.Package->GetName() : AssetData.PackageName.ToString();
		const bool bLevel = Item.Package && (Item.Package->ContainsMap() || UWorld::FindWorldInPackage(Item.Package) != nullptr);
		Item.bLevelNotOnDisk = bLevel && !FPackageName::DoesPackageExist(Item.PackageName);
		Items.Add(Item);
	}

	for (const ResaveItem& Item : Items)
	{
		if (Item.bLevelNotOnDisk)
		{
			continue;
		}
		FString CheckoutError;
		if (!FUnrealMCPUtils::CheckoutPackage(Item.Package, CheckoutError))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Saved;
	TArray<TSharedPtr<FJsonValue>> Failed;
	for (const ResaveItem& Item : Items)
	{
		if (Item.bLevelNotOnDisk)
		{
			TSharedPtr<FJsonObject> Failure = MakeShared<FJsonObject>();
			Failure->SetStringField(TEXT("package"), Item.PackageName);
			Failure->SetStringField(TEXT("code"), TEXT("LevelNotOnDisk"));
			Failure->SetStringField(TEXT("message"), FString::Printf(TEXT("Level '%s' has not been saved to disk"), *Item.PackageName));
			Failed.Add(MakeShareable(new FJsonValueObject(Failure)));
			continue;
		}

		FString Code;
		FString SaveError;
		if (!_AssetHandler::SaveDirtyPackage(Item.Package, Code, SaveError))
		{
			TSharedPtr<FJsonObject> Failure = MakeShared<FJsonObject>();
			Failure->SetStringField(TEXT("package"), Item.PackageName);
			Failure->SetStringField(TEXT("code"), Code);
			Failure->SetStringField(TEXT("message"), SaveError);
			Failed.Add(MakeShareable(new FJsonValueObject(Failure)));
			continue;
		}
		Saved.Add(MakeShareable(new FJsonValueString(Item.PackageName)));
	}

	bool bAnyDirty = false;
	for (const ResaveItem& Item : Items)
	{
		bAnyDirty = bAnyDirty || (Item.Package && Item.Package->IsDirty());
	}
	const int32 Succeeded = Saved.Num();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("saved_packages"), Saved);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0 && Succeeded == Items.Num());
	Payload->SetNumberField(TEXT("total"), Items.Num());
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetNumberField(TEXT("succeeded"), Succeeded);
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Succeeded < Items.Num());
	Payload->SetBoolField(TEXT("save_requested"), true);
	Payload->SetBoolField(TEXT("saved"), Items.Num() > 0 && Succeeded == Items.Num());
	Payload->SetBoolField(TEXT("dirty"), bAnyDirty);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleRenameCollection(const TSharedPtr<FJsonObject>& Params) const
{
	FString Name;
	ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
	const FUnrealMCPResult Identity = _AssetHandler::ReadCollectionIdentity(Params, Name, ShareType);
	if (!Identity.bOk)
	{
		return Identity;
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}

	ECollectionShareType::Type NewShareType = ShareType;
	if (Params.IsValid() && Params->HasField(TEXT("new_share")))
	{
		FString NewShareText;
		if (!Params->TryGetStringField(TEXT("new_share"), NewShareText) || NewShareText.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_share must be local, private, or shared"));
		}
		FString ShareError;
		if (!_AssetHandler::ParseShareType(NewShareText, NewShareType, ShareError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
		}
	}

	ICollectionManager& Manager = _AssetHandler::GetCollectionManager();
	if (!Manager.CollectionExists(*Name, ShareType))
	{
		return _AssetHandler::CollectionNotFound(Name, ShareType);
	}
	if (NewName.Equals(Name, ESearchCase::IgnoreCase) && NewShareType == ShareType)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Source and destination are the same"));
	}
	if (!Manager.IsValidCollectionName(NewName, NewShareType))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidName"), Manager.GetLastError().ToString());
	}
	if (Manager.CollectionExists(*NewName, NewShareType))
	{
		return FUnrealMCPResult::Error(
			TEXT("CollectionExists"),
			FString::Printf(TEXT("Collection already exists: %s"), *NewName));
	}
	if (!Manager.RenameCollection(*Name, ShareType, *NewName, NewShareType))
	{
		return FUnrealMCPResult::Error(TEXT("RenameFailed"), Manager.GetLastError().ToString());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), NewName);
	Payload->SetStringField(TEXT("share"), _AssetHandler::ShareTypeString(NewShareType));
	Payload->SetStringField(TEXT("previous_name"), Name);
	Payload->SetStringField(TEXT("previous_share"), _AssetHandler::ShareTypeString(ShareType));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDeleteCollection(const TSharedPtr<FJsonObject>& Params) const
{
	FString Name;
	ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
	const FUnrealMCPResult Identity = _AssetHandler::ReadCollectionIdentity(Params, Name, ShareType);
	if (!Identity.bOk)
	{
		return Identity;
	}

	ICollectionManager& Manager = _AssetHandler::GetCollectionManager();
	if (!Manager.CollectionExists(*Name, ShareType))
	{
		return _AssetHandler::CollectionNotFound(Name, ShareType);
	}
	if (!Manager.DestroyCollection(*Name, ShareType))
	{
		return FUnrealMCPResult::Error(TEXT("DeleteFailed"), Manager.GetLastError().ToString());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("share"), _AssetHandler::ShareTypeString(ShareType));
	Payload->SetBoolField(TEXT("deleted"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleReparentCollection(const TSharedPtr<FJsonObject>& Params) const
{
	FString Name;
	ECollectionShareType::Type ShareType = ECollectionShareType::CST_Local;
	const FUnrealMCPResult Identity = _AssetHandler::ReadCollectionIdentity(Params, Name, ShareType);
	if (!Identity.bOk)
	{
		return Identity;
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("parent")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent is required"));
	}

	FString Parent;
	if (!Params->TryGetStringField(TEXT("parent"), Parent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent must be a string"));
	}

	ICollectionManager& Manager = _AssetHandler::GetCollectionManager();
	if (!Manager.CollectionExists(*Name, ShareType))
	{
		return _AssetHandler::CollectionNotFound(Name, ShareType);
	}

	FName ParentName = NAME_None;
	ECollectionShareType::Type ParentShareType = ShareType;
	if (!Parent.IsEmpty())
	{
		if (!Params->HasField(TEXT("parent_share")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent_share is required"));
		}
		FString ParentShareText;
		if (!Params->TryGetStringField(TEXT("parent_share"), ParentShareText) || ParentShareText.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent_share must be local, private, or shared"));
		}
		FString ShareError;
		if (!_AssetHandler::ParseShareType(ParentShareText, ParentShareType, ShareError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ShareError);
		}
		if (!Manager.CollectionExists(*Parent, ParentShareType))
		{
			return _AssetHandler::CollectionNotFound(Parent, ParentShareType);
		}
		if (!Manager.IsValidParentCollection(*Name, ShareType, *Parent, ParentShareType))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidParent"), Manager.GetLastError().ToString());
		}
		ParentName = *Parent;
	}

	if (!Manager.ReparentCollection(*Name, ShareType, ParentName, ParentShareType))
	{
		return FUnrealMCPResult::Error(TEXT("ReparentFailed"), Manager.GetLastError().ToString());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("share"), _AssetHandler::ShareTypeString(ShareType));
	Payload->SetStringField(TEXT("parent"), Parent);
	Payload->SetStringField(TEXT("parent_share"), Parent.IsEmpty() ? FString() : _AssetHandler::ShareTypeString(ParentShareType));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetTags(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString Error;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			Error,
			FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	TSharedPtr<FJsonObject> Tags = MakeShared<FJsonObject>();
	int32 Total = 0;
	AssetData.TagsAndValues.ForEach([&Tags, &Total](const TPair<FName, FAssetTagValueRef>& Pair)
	{
		if (Total < _AssetHandler::MaxRegistryTags)
		{
			Tags->SetStringField(Pair.Key.ToString(), Pair.Value.AsString());
		}
		++Total;
	});

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("object_path"), AssetData.ObjectPath.ToString());
	Payload->SetObjectField(TEXT("tags"), Tags);
	Payload->SetNumberField(TEXT("count"), FMath::Min(Total, _AssetHandler::MaxRegistryTags));
	Payload->SetBoolField(TEXT("truncated"), Total > _AssetHandler::MaxRegistryTags);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSetTags(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}

	if (!Params.IsValid() || !Params->HasField(TEXT("tags")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags is required"));
	}
	const TSharedPtr<FJsonObject> Tags = FUnrealMCPUtils::GetObjectParam(Params, TEXT("tags"));
	if (!Tags.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags must be an object of strings"));
	}
	if (Tags->Values.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags is empty"));
	}

	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	struct TagWrite
	{
		FProperty* Property = nullptr;
		FString Name;
		FString NewText;
		FString OldText;
	};

	TArray<TagWrite> Writes;
	TSet<FName> SeenProperties;
	Writes.Reserve(Tags->Values.Num());
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Tags->Values)
	{
		FString TagValue;
		if (!Pair.Value.IsValid() || !Pair.Value->TryGetString(TagValue))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Tag '%s' must be a string"), *Pair.Key));
		}

		FProperty* Property = Asset->GetClass()->FindPropertyByName(*Pair.Key);
		if (!_AssetHandler::IsWritableRegistryProperty(Property))
		{
			TArray<FString> Writable;
			for (TFieldIterator<FProperty> It(Asset->GetClass()); It; ++It)
			{
				if (_AssetHandler::IsWritableRegistryProperty(*It))
				{
					Writable.AddUnique(It->GetName());
				}
			}
			const TArray<FString> Candidates =
				FUnrealMCPUtils::SuggestNameMatches(Writable, Pair.Key, 5);
			return FUnrealMCPResult::Error(
				TEXT("TagNotWritable"),
				FString::Printf(TEXT("Tag '%s' is not a writable Asset Registry property"), *Pair.Key),
				FUnrealMCPUtils::NotFoundDetails(TEXT("tag"), Pair.Key, Candidates));
		}
		if (SeenProperties.Contains(Property->GetFName()))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate tag property: %s"), *Property->GetName()));
		}
		SeenProperties.Add(Property->GetFName());

		TagWrite Write;
		Write.Property = Property;
		Write.Name = Property->GetName();
		Write.NewText = TagValue;
		Write.OldText = FUnrealMCPUtils::ExportPropertyValue(Property, Asset);
		Writes.Add(Write);
	}

	auto RestoreWrites = [Asset, &Writes]()
	{
		for (const TagWrite& Write : Writes)
		{
			FString RestoreError;
			FUnrealMCPUtils::ImportPropertyValue(Write.Property, Asset, Asset, Write.OldText, RestoreError);
		}
	};

	for (const TagWrite& Write : Writes)
	{
		FString ImportError;
		if (!FUnrealMCPUtils::ImportPropertyValue(Write.Property, Asset, Asset, Write.NewText, ImportError))
		{
			RestoreWrites();
			return FUnrealMCPResult::Error(TEXT("TagValueInvalid"), ImportError);
		}
	}

	UPackage* Package = Asset->GetOutermost();
	const bool bWasDirty = Package && Package->IsDirty();
	FString CheckoutError;
	if (!FUnrealMCPUtils::CheckoutPackage(Package, CheckoutError))
	{
		RestoreWrites();
		if (Package && !bWasDirty)
		{
			Package->SetDirtyFlag(false);
		}
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
	}

	FString SaveCode;
	FString SaveError;
	if (!_AssetHandler::SaveDirtyPackage(Package, SaveCode, SaveError))
	{
		RestoreWrites();
		if (Package && !bWasDirty)
		{
			Package->SetDirtyFlag(false);
		}
		return FUnrealMCPResult::Error(SaveCode, SaveError);
	}

	TArray<TSharedPtr<FJsonValue>> Applied;
	for (const TagWrite& Write : Writes)
	{
		Applied.Add(MakeShareable(new FJsonValueString(Write.Name)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("object_path"), Asset->GetPathName());
	Payload->SetArrayField(TEXT("applied"), Applied);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetFolderReferences(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Folder;
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path"), TEXT("/Game")),
		Folder,
		true);
	if (!Required.bOk)
	{
		return Required;
	}

	const bool bRecursive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("recursive"), true);
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = Started + MaxSeconds;
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	static const TArray<FString> FolderReferenceFields = {
		TEXT("package_name"),
		TEXT("object_path"),
		TEXT("class"),
		TEXT("count"),
		TEXT("hard"),
	};
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), FolderReferenceFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<FAssetData> Assets;
	_AssetHandler::GetAssetRegistry().GetAssetsByPath(*Folder, Assets, bRecursive);
	if (Assets.Num() > _AssetHandler::MaxFolderReferenceAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyAssets"),
			FString::Printf(TEXT("Folder contains %d assets; the limit is %d"), Assets.Num(), _AssetHandler::MaxFolderReferenceAssets));
	}

	TSet<FName> InternalPackages;
	TMap<FName, int32> PackageAssetCounts;
	for (const FAssetData& Asset : Assets)
	{
		InternalPackages.Add(Asset.PackageName);
		PackageAssetCounts.FindOrAdd(Asset.PackageName) += 1;
	}

	TMap<FName, _AssetHandler::ExternalReference> External;
	IAssetRegistry& AssetRegistry = _AssetHandler::GetAssetRegistry();
	int32 ScannedPackages = 0;
	FString Stopped;
	for (const TPair<FName, int32>& PackageCount : PackageAssetCounts)
	{
		if ((ScannedPackages & 0x3F) == 0 && ScannedPackages > 0)
		{
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				Stopped = TEXT("cancelled");
				break;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
		}
		++ScannedPackages;
		TArray<FAssetDependency> Referencers;
		AssetRegistry.GetReferencers(
			FAssetIdentifier(PackageCount.Key),
			Referencers,
			UE::AssetRegistry::EDependencyCategory::Package,
			UE::AssetRegistry::EDependencyQuery::NoRequirements);
		for (const FAssetDependency& Dependency : Referencers)
		{
			const FName Referencer = Dependency.AssetId.PackageName;
			if (Referencer.IsNone() || InternalPackages.Contains(Referencer))
			{
				continue;
			}

			_AssetHandler::ExternalReference& Entry = External.FindOrAdd(Referencer);
			if (EnumHasAnyFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Hard))
			{
				Entry.bHard = true;
			}
			if (!Entry.SeenPackages.Contains(PackageCount.Key))
			{
				Entry.SeenPackages.Add(PackageCount.Key);
				Entry.Count += PackageCount.Value;
			}
		}
	}

	TArray<FName> ExternalNames;
	External.GetKeys(ExternalNames);
	ExternalNames.Sort(FNameLexicalLess());

	TArray<TSharedPtr<FJsonValue>> Page;
	const int32 End = FMath::Min(ExternalNames.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		const FName PackageName = ExternalNames[Index];
		const _AssetHandler::ExternalReference& Entry = External.FindChecked(PackageName);
		FString ObjectPath;
		FString ClassName;
		if (Fields.Matches(TEXT("object_path")) || Fields.Matches(TEXT("class")))
		{
			FUnrealMCPUtils::SummarizePackage(PackageName, ObjectPath, ClassName);
		}

		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("package_name")))
		{
			Item->SetStringField(TEXT("package_name"), PackageName.ToString());
		}
		if (Fields.Matches(TEXT("object_path")))
		{
			Item->SetStringField(TEXT("object_path"), ObjectPath);
		}
		if (Fields.Matches(TEXT("class")))
		{
			Item->SetStringField(TEXT("class"), ClassName);
		}
		if (Fields.Matches(TEXT("count")))
		{
			Item->SetNumberField(TEXT("count"), Entry.Count);
		}
		if (Fields.Matches(TEXT("hard")))
		{
			Item->SetBoolField(TEXT("hard"), Entry.bHard);
		}
		Page.Add(MakeShareable(new FJsonValueObject(Item)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Folder);
	Payload->SetBoolField(TEXT("recursive"), bRecursive);
	Payload->SetNumberField(TEXT("asset_count"), Assets.Num());
	Payload->SetNumberField(TEXT("external_total"), ExternalNames.Num());
	Payload->SetNumberField(TEXT("total"), ExternalNames.Num());
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, ExternalNames.Num()));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, ExternalNames.Num()) + Page.Num() < ExternalNames.Num());
	Payload->SetNumberField(TEXT("scanned_packages"), ScannedPackages);
	Payload->SetNumberField(TEXT("packages_total"), PackageAssetCounts.Num());
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("max_seconds"), MaxSeconds);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	Payload->SetArrayField(TEXT("external"), Page);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSearchByProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString ClassName;
	TArray<TPair<FString, TSharedPtr<FJsonValue>>> Filters;
	FString FilterError;
	if (Params.IsValid())
	{
		ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	}
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	if (!FUnrealMCPUtils::ReadPropertyFilters(Params, Filters, FilterError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FilterError);
	}
	const FString Property = Filters[0].Key;
	FUnrealMCPUtils::EUnrealMCPMatchMode MatchMode = FUnrealMCPUtils::EUnrealMCPMatchMode::Eq;
	if (!FUnrealMCPUtils::ParseMatchMode(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("match"), TEXT("eq")), MatchMode))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("match must be eq, contains, or regex"));
	}
	static const TArray<FString> MatchFields = {
		TEXT("object_path"),
		TEXT("class"),
		TEXT("property"),
		TEXT("value"),
		TEXT("values"),
	};
	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (bHasFields
		&& !FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("fields"), MatchFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"), TEXT("/Game"));
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (!Path.StartsWith(TEXT("/")))
	{
		Path = TEXT("/Game/") + Path;
	}
	if (Path.Contains(TEXT(".")))
	{
		Path = FPackageName::GetLongPackagePath(Path);
	}
	const FString QueryFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("query"));
	int32 Offset = 0;
	int32 Limit = 20;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 20, 200, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 MaxAssets = 100;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_assets"), 100, 1, 500, MaxAssets, ParamReadError0))
	{
		return ParamReadError0;
	}
	const bool bCaseSensitive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("case_sensitive"), false);
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 30.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 30.0, 1.0, MAX_dbl, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Deadline = Started + MaxSeconds;
	const ESearchCase::Type SearchCase = bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase;
	auto MatchProperties = [&Filters, MatchMode, bCaseSensitive](
		const TSharedPtr<FJsonObject>& Properties,
		TSharedPtr<FJsonValue>& OutFirst,
		TSharedPtr<FJsonObject>& OutValues,
		FString& OutError) -> bool
	{
		OutFirst.Reset();
		OutValues = MakeShared<FJsonObject>();
		if (!Properties.IsValid())
		{
			return false;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Filter : Filters)
		{
			TSharedPtr<FJsonValue> Actual;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Properties->Values)
			{
				if (Pair.Key.Equals(Filter.Key, ESearchCase::IgnoreCase))
				{
					Actual = Pair.Value;
					break;
				}
			}
			if (!Actual.IsValid())
			{
				return false;
			}
			if (!FUnrealMCPUtils::JsonValueMatches(
					Actual, Filter.Value, MatchMode, bCaseSensitive, OutError))
			{
				return false;
			}
			if (!OutFirst.IsValid())
			{
				OutFirst = Actual;
			}
			OutValues->SetField(Filter.Key, Actual);
		}
		return true;
	};

	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FARFilter Filter;
	Filter.bRecursivePaths = true;
	Filter.bRecursiveClasses = true;
	Filter.PackagePaths.Add(*Path);
	FString ClassError;
	UClass* ResolvedClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
	if (ResolvedClass)
	{
		Filter.ClassNames.Add(ResolvedClass->GetFName());
	}
	else
	{
		Filter.ClassNames.Add(*ClassName);
	}

	TArray<FAssetData> Assets;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.GetAssets(Filter, Assets);
	if (!ResolvedClass && Assets.Num() == 0)
	{
		static TMap<FString, TArray<FString>> CachedClassCandidates;
		static TMap<FString, double> CachedClassCandidatesAt;
		const double CandidatesNow = FPlatformTime::Seconds();
		const TArray<FString>* Cached = CachedClassCandidates.Find(Path);
		const double* CachedAt = CachedClassCandidatesAt.Find(Path);
		if (!Cached || !CachedAt || CandidatesNow - *CachedAt > 10.0)
		{
			FARFilter HarvestFilter;
			HarvestFilter.bRecursivePaths = true;
			HarvestFilter.PackagePaths.Add(*Path);
			TArray<FAssetData> Harvest;
			AssetRegistry.GetAssets(HarvestFilter, Harvest);
			TArray<FString> LocalCandidates;
			const int32 HarvestLimit = FMath::Min(Harvest.Num(), 5000);
			for (int32 Index = 0; Index < HarvestLimit; ++Index)
			{
				const FString FullName = Harvest[Index].AssetClass.ToString();
				int32 DotIndex = INDEX_NONE;
				const FString ShortName = FullName.FindLastChar(TEXT('.'), DotIndex) ? FullName.Mid(DotIndex + 1) : FullName;
				LocalCandidates.AddUnique(FullName);
				LocalCandidates.AddUnique(ShortName);
			}
			CachedClassCandidates.Add(Path, LocalCandidates);
			CachedClassCandidatesAt.Add(Path, CandidatesNow);
			if (CachedClassCandidates.Num() > 64)
			{
				CachedClassCandidates.Empty();
				CachedClassCandidatesAt.Empty();
				CachedClassCandidates.Add(Path, LocalCandidates);
				CachedClassCandidatesAt.Add(Path, CandidatesNow);
			}
			Cached = CachedClassCandidates.Find(Path);
		}
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError, Cached);
	}
	Assets.Sort([](const FAssetData& Left, const FAssetData& Right)
	{
		return Left.ObjectPath.ToString() < Right.ObjectPath.ToString();
	});
	const bool bScanTruncated = Assets.Num() > MaxAssets;
	const int32 ScanCount = FMath::Min(Assets.Num(), MaxAssets);

	TArray<TSharedPtr<FJsonValue>> Matches;
	int32 Total = 0;
	int32 Scanned = 0;
	int32 LoadFailures = 0;
	FString Stopped;
	for (int32 Index = 0; Index < ScanCount; ++Index)
	{
		if (FUnrealMCPUtils::ConsumeCancelRequest())
		{
			Stopped = TEXT("cancelled");
			break;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			Stopped = TEXT("time");
			break;
		}
		const FAssetData& AssetData = Assets[Index];
		if (!QueryFilter.IsEmpty())
		{
			const FString ObjectText = AssetData.ObjectPath.ToString();
			if (!ObjectText.Contains(QueryFilter, bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase))
			{
				continue;
			}
		}

		FString LoadError;
		UObject* Object = FUnrealMCPUtils::LoadAsset(AssetData.ObjectPath.ToString(), LoadError);
		if (!Object)
		{
			++LoadFailures;
			continue;
		}
		++Scanned;

		TSharedPtr<FJsonObject> Properties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(Object, Properties, PropertyError) || !Properties.IsValid())
		{
			++LoadFailures;
			continue;
		}
		TSharedPtr<FJsonValue> Actual;
		TSharedPtr<FJsonObject> MatchedValues;
		FString MatchError;
		if (!MatchProperties(Properties, Actual, MatchedValues, MatchError))
		{
			if (!MatchError.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), MatchError);
			}
			continue;
		}

		const int32 MatchIndex = Total++;
		if (MatchIndex < Offset || MatchIndex >= Offset + Limit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("object_path"), AssetData.ObjectPath.ToString());
		Row->SetStringField(TEXT("class"), AssetData.AssetClass.ToString());
		Row->SetStringField(TEXT("property"), Property);
		Row->SetField(TEXT("value"), Actual);
		Row->SetObjectField(TEXT("values"), MatchedValues);
		Matches.Add(MakeShareable(new FJsonValueObject(
			bHasFields ? FUnrealMCPUtils::ProjectObject(Row, Fields) : Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Path);
	Payload->SetStringField(TEXT("class"), ClassName);
	Payload->SetStringField(TEXT("property"), Property);
	Payload->SetField(TEXT("value"), Filters[0].Value);
	Payload->SetStringField(
		TEXT("match"),
		MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Contains ? TEXT("contains")
			: MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Regex ? TEXT("regex") : TEXT("eq"));
	TSharedPtr<FJsonObject> FiltersJson = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonValue>>& FilterJson : Filters)
	{
		FiltersJson->SetField(FilterJson.Key, FilterJson.Value);
	}
	Payload->SetObjectField(TEXT("properties"), FiltersJson);
	Payload->SetArrayField(TEXT("matches"), Matches);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Matches.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Matches.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_assets"), Scanned);
	Payload->SetNumberField(TEXT("max_assets"), MaxAssets);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty() && !bScanTruncated);
	Payload->SetNumberField(TEXT("load_failures"), LoadFailures);
	Payload->SetStringField(
		TEXT("stopped_reason"), !Stopped.IsEmpty() ? Stopped : (bScanTruncated ? TEXT("assets") : TEXT("")));
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetProperties(const TSharedPtr<FJsonObject>& Params) const
{
	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	TSharedPtr<FJsonObject> Properties;
	FString Error;
	if (!FUnrealMCPUtils::EditableObjectToJson(Asset, Properties, Error))
	{
		return FUnrealMCPResult::Error(TEXT("PropertyReadFailed"), Error);
	}

	TArray<FString> Allowed;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Properties->Values)
	{
		Allowed.Add(Pair.Key);
	}

	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	if (bHasFields)
	{
		FUnrealMCPJsonFieldSet Fields;
		FString FieldsError;
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), Allowed, Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
		// Projection narrows the page domain: offset/limit and properties_total apply to the
		// selected fields, so fields + offset cannot land past the end of the full key list.
		TArray<FString> Selected;
		for (const FString& Key : Allowed)
		{
			if (Fields.Matches(*Key))
			{
				Selected.Add(Key);
			}
			else
			{
				Properties->RemoveField(Key);
			}
		}
		Allowed = Selected;
	}

	Allowed.Sort();
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 5000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 Total = Allowed.Num();
	const int32 PageEnd = Limit == 0 ? Total : FMath::Min(Total, Offset + Limit);
	TArray<FString> Page;
	for (int32 Index = Offset; Index < PageEnd; ++Index)
	{
		Page.Add(Allowed[Index]);
	}
	for (const FString& Key : Allowed)
	{
		if (!Page.Contains(Key))
		{
			Properties->RemoveField(Key);
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Asset->GetName());
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass() ? Asset->GetClass()->GetPathName() : FString());
	Payload->SetNumberField(TEXT("property_count"), Page.Num());
	Payload->SetNumberField(TEXT("properties_total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Page.Num() < Total);
	Payload->SetObjectField(TEXT("properties"), Properties);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const
{
	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	const FUnrealMCPResult Dedicated = _AssetHandler::RejectDedicatedClass(Asset->GetClass());
	if (!Dedicated.bOk)
	{
		return Dedicated;
	}

	FString Error;
	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::ResolveJsonValues(Params, TEXT("property"), true, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Asset, Values, Error, nullptr, true))
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<FString> Applied;
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Asset, Values, Error, &Applied))
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Asset->GetName());
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass() ? Asset->GetClass()->GetPathName() : FString());
	TArray<TSharedPtr<FJsonValue>> AppliedJson;
	for (const FString& Name : Applied)
	{
		AppliedJson.Add(MakeShareable(new FJsonValueString(Name)));
	}
	Payload->SetArrayField(TEXT("applied"), AppliedJson);
	return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, false);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}

	FString Error;
	UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!Class)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, Error);
	}
	if (Class->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidClass"),
			FString::Printf(TEXT("'%s' is abstract and cannot be created"), *Class->GetName()));
	}
	const FUnrealMCPResult Dedicated = _AssetHandler::RejectDedicatedClass(Class);
	if (!Dedicated.bOk)
	{
		return Dedicated;
	}

	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}
	if (!_AssetHandler::IsGameContentPackage(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidPath"),
			FString::Printf(TEXT("Asset path must be under /Game: %s"), *Parsed.PackageName));
	}
	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(
			TEXT("AlreadyExists"),
			FString::Printf(TEXT("Package already exists: %s"), *Parsed.PackageName));
	}

	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::ResolveJsonValues(Params, TEXT("property"), false, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UFactory* Factory = _AssetHandler::FindFactoryForClass(Class);
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	UObject* Asset = AssetToolsModule.Get().CreateAsset(Parsed.AssetName, Parsed.PackagePath, Class, Factory);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(
			TEXT("CreateFailed"),
			FString::Printf(TEXT("Failed to create a '%s' asset at '%s'"), *Class->GetName(), *Parsed.PackageName));
	}
	if (!Asset->IsA(Class))
	{
		FUnrealMCPUtils::DiscardNewAsset(Asset);
		return FUnrealMCPResult::Error(
			TEXT("CreatedClassMismatch"),
			FString::Printf(
				TEXT("The factory created '%s' instead of '%s'"),
				Asset->GetClass() ? *Asset->GetClass()->GetName() : TEXT("<none>"),
				*Class->GetName()));
	}

	if (Values.IsValid() && Values->Values.Num() > 0)
	{
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Asset, Values, Error, nullptr))
		{
			FUnrealMCPUtils::DiscardNewAsset(Asset);
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Asset->GetName());
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass()->GetPathName());
	Payload->SetStringField(TEXT("factory"), Factory ? Factory->GetClass()->GetName() : TEXT("new_object"));
	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Asset);
	}
	return Saved;
}
