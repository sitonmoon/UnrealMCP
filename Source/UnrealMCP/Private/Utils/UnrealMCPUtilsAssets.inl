// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

const TArray<FString>& FUnrealMCPUtils::GetAssetDataFieldNames()
{
	static const TArray<FString> Names = {
		TEXT("object_path"),
		TEXT("package_name"),
		TEXT("package_path"),
		TEXT("asset_name"),
		TEXT("class"),
		TEXT("filesystem_path"),
	};
	return Names;
}

bool FUnrealMCPUtils::ParseAssetPath(const FString& InPath, FUnrealMCPAssetPath& OutPath, FString& OutError)
{
	FString Path = _Utils::NormalizePathSlashes(InPath);
	Path.TrimStartAndEndInline();
	if (Path.IsEmpty())
	{
		OutError = TEXT("Asset path is empty");
		return false;
	}

	if (Path.StartsWith(TEXT("/Script/"), ESearchCase::CaseSensitive) && !Path.Contains(TEXT(".")))
	{
		OutError = FString::Printf(TEXT("'%s' looks like a class path, not an asset path"), *Path);
		return false;
	}

	int32 DotIndex = INDEX_NONE;
	FString PackageName = Path;
	FString AssetName;
	FString RawAssetName;
	if (Path.FindLastChar(TEXT('.'), DotIndex))
	{
		PackageName = Path.Left(DotIndex);
		AssetName = Path.Mid(DotIndex + 1);
		if (AssetName.Contains(TEXT(":")))
		{
			AssetName = AssetName.RightChop(AssetName.Find(TEXT(":")) + 1);
		}
		RawAssetName = AssetName;
		if (AssetName.EndsWith(TEXT("_C")))
		{
			AssetName.LeftChopInline(2, false);
		}
	}
	else
	{
		AssetName = FPackageName::GetShortName(PackageName);
		RawAssetName = AssetName;
	}

	if (!PackageName.StartsWith(TEXT("/")))
	{
		PackageName = TEXT("/Game/") + PackageName;
	}

	OutPath.PackageName = PackageName;
	OutPath.AssetName = AssetName;
	OutPath.RawAssetName = RawAssetName;
	OutPath.ObjectPath = PackageName + TEXT(".") + AssetName;
	OutPath.PackagePath = FPackageName::GetLongPackagePath(PackageName);
	return true;
}

namespace _Utils
{
	void Utils_CollectAssetSuggestions(IAssetRegistry& AssetRegistry, const FUnrealMCPAssetPath& Parsed, TArray<FString>& OutMatches)
	{
		if (!Parsed.PackageName.StartsWith(TEXT("/Game/")) || Parsed.AssetName.IsEmpty())
		{
			return;
		}

		auto CollectFrom = [&Parsed, &OutMatches](const TArray<FAssetData>& Assets)
		{
			for (const FAssetData& Asset : Assets)
			{
				if (OutMatches.Num() >= 5)
				{
					return;
				}
				if (Asset.AssetName.ToString().Equals(Parsed.AssetName, ESearchCase::IgnoreCase))
				{
					OutMatches.AddUnique(Asset.ObjectPath.ToString());
				}
			}
			if (OutMatches.Num() > 0)
			{
				return;
			}
			const FString Wanted = Parsed.AssetName.ToLower();
			for (const FAssetData& Asset : Assets)
			{
				if (OutMatches.Num() >= 5)
				{
					return;
				}
				const FString Name = Asset.AssetName.ToString().ToLower();
				if (Name.Contains(Wanted) || Wanted.Contains(Name))
				{
					OutMatches.AddUnique(Asset.ObjectPath.ToString());
				}
			}
		};

		// Look in the requested folder first; a typo is usually local. Fall back to all of /Game
		// only when the folder has no candidate, which keeps the common miss cheap.
		const FString Folder = Parsed.PackagePath.IsEmpty() ? TEXT("/Game") : Parsed.PackagePath;
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPath(FName(*Folder), Assets, true);
		CollectFrom(Assets);
		if (OutMatches.Num() > 0 || Folder == TEXT("/Game"))
		{
			return;
		}

		FARFilter Filter;
		Filter.PackagePaths.Add(TEXT("/Game"));
		Filter.bRecursivePaths = true;
		Assets.Reset();
		AssetRegistry.GetAssets(Filter, Assets);
		CollectFrom(Assets);
	}
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::AssetNotFoundDetails(const FString& InPath, const TArray<FString>& Candidates)
{
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetStringField(TEXT("requested"), InPath);
	if (Candidates.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Candidates.Num());
		for (const FString& Candidate : Candidates)
		{
			Values.Add(MakeShared<FJsonValueString>(Candidate));
		}
		Details->SetArrayField(TEXT("candidates"), Values);
	}
	return Details;
}

FAssetData FUnrealMCPUtils::FindAssetData(const FString& InPath, FString& OutError)
{
	TArray<FString> Unused;
	return FindAssetData(InPath, OutError, Unused);
}

FAssetData FUnrealMCPUtils::FindAssetData(
	const FString& InPath,
	FString& OutError,
	TArray<FString>& OutSuggestions,
	bool bCollectSuggestions)
{
	FUnrealMCPAssetPath Parsed;
	if (!ParseAssetPath(InPath, Parsed, OutError))
	{
		return FAssetData();
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FAssetData AssetData;
	if (!Parsed.RawAssetName.IsEmpty() && Parsed.RawAssetName != Parsed.AssetName)
	{
		const FString ExactObjectPath = Parsed.PackageName + TEXT(".") + Parsed.RawAssetName;
		AssetData = AssetRegistry.GetAssetByObjectPath(*ExactObjectPath);
	}
	if (!AssetData.IsValid())
	{
		AssetData = AssetRegistry.GetAssetByObjectPath(*Parsed.ObjectPath);
	}
	if (!AssetData.IsValid())
	{
		TArray<FAssetData> AssetsInPackage;
		AssetRegistry.GetAssetsByPackageName(*Parsed.PackageName, AssetsInPackage);
		if (AssetsInPackage.Num() == 1)
		{
			AssetData = AssetsInPackage[0];
		}
		else
		{
			for (const FAssetData& Candidate : AssetsInPackage)
			{
				if (Candidate.AssetName.ToString() == Parsed.AssetName)
				{
					AssetData = Candidate;
					break;
				}
			}
		}
	}

	if (!AssetData.IsValid())
	{
		OutError = FString::Printf(TEXT("Asset not found: %s"), *InPath);
		if (bCollectSuggestions)
		{
			_Utils::Utils_CollectAssetSuggestions(AssetRegistry, Parsed, OutSuggestions);
			if (OutSuggestions.Num() > 0)
			{
				OutError += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(OutSuggestions, TEXT(", ")));
			}
		}
	}
	return AssetData;
}

UObject* FUnrealMCPUtils::LoadAsset(const FString& InPath, FString& OutError, bool bFollowRedirectors)
{
	FAssetData AssetData = FindAssetData(InPath, OutError);
	if (!AssetData.IsValid())
	{
		return nullptr;
	}

	UObject* Asset = AssetData.GetAsset();
	if (!Asset)
	{
		OutError = FString::Printf(TEXT("Failed to load asset: %s"), *InPath);
		return nullptr;
	}
	if (!bFollowRedirectors)
	{
		return Asset;
	}

	TSet<UObject*> Visited;
	for (int32 Hop = 0; Hop < 8; ++Hop)
	{
		UObjectRedirector* Redirector = Cast<UObjectRedirector>(Asset);
		if (!Redirector)
		{
			return Asset;
		}
		if (Visited.Contains(Asset))
		{
			OutError = FString::Printf(TEXT("Redirector loop while resolving '%s'"), *InPath);
			return nullptr;
		}
		Visited.Add(Asset);

		UObject* Destination = Redirector->DestinationObject;
		if (!Destination)
		{
			TArray<FAssetData> PackageAssets;
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			AssetRegistry.GetAssetsByPackageName(Redirector->GetOutermost()->GetFName(), PackageAssets);
			for (const FAssetData& PackageAsset : PackageAssets)
			{
				if (PackageAsset.AssetClass != TEXT("ObjectRedirector"))
				{
					continue;
				}
				FString DestinationText;
				if (!PackageAsset.GetTagValue(FName(TEXT("DestinationObject")), DestinationText))
				{
					break;
				}
				FString ClassName;
				FString ObjectPath;
				if (FPackageName::ParseExportTextPath(DestinationText, &ClassName, &ObjectPath))
				{
					Destination = LoadObject<UObject>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
				}
				break;
			}
		}
		if (!Destination)
		{
			OutError = FString::Printf(TEXT("Redirector '%s' points to a missing object"), *InPath);
			return nullptr;
		}
		Asset = Destination;
	}

	OutError = FString::Printf(TEXT("Redirector chain is too deep: %s"), *InPath);
	return nullptr;
}

FString FUnrealMCPUtils::AssetPathOrEmpty(const UObject* Object)
{
	return Object ? Object->GetPathName() : FString();
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::AssetDataToJson(const FAssetData& AssetData, bool bIncludeTags, const FUnrealMCPJsonFieldSet* Fields)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Fields || Fields->Matches(TEXT("object_path")))
	{
		Json->SetStringField(TEXT("object_path"), AssetData.ObjectPath.ToString());
	}
	if (!Fields || Fields->Matches(TEXT("package_name")))
	{
		Json->SetStringField(TEXT("package_name"), AssetData.PackageName.ToString());
	}
	if (!Fields || Fields->Matches(TEXT("package_path")))
	{
		Json->SetStringField(TEXT("package_path"), AssetData.PackagePath.ToString());
	}
	if (!Fields || Fields->Matches(TEXT("asset_name")))
	{
		Json->SetStringField(TEXT("asset_name"), AssetData.AssetName.ToString());
	}
	if (!Fields || Fields->Matches(TEXT("class")))
	{
		Json->SetStringField(TEXT("class"), AssetData.AssetClass.ToString());
	}
	if (!Fields || Fields->Matches(TEXT("filesystem_path")))
	{
		Json->SetStringField(TEXT("filesystem_path"), GetAssetFilesystemPath(AssetData));
	}

	if (bIncludeTags)
	{
		TSharedPtr<FJsonObject> Tags = MakeShared<FJsonObject>();
		int32 TagCount = 0;
		int32 TagTotal = 0;
		AssetData.TagsAndValues.ForEach([&Tags, &TagCount, &TagTotal](const TPair<FName, FAssetTagValueRef>& Pair)
		{
			if (TagCount < _Utils::GMaxAssetTags)
			{
				Tags->SetStringField(Pair.Key.ToString(), Pair.Value.AsString());
				++TagCount;
			}
			++TagTotal;
		});
		Json->SetObjectField(TEXT("tags"), Tags);
		Json->SetNumberField(TEXT("tags_count"), TagCount);
		Json->SetBoolField(TEXT("tags_truncated"), TagTotal > TagCount);
	}
	return Json;
}

FString FUnrealMCPUtils::GetAssetFilesystemPath(const FAssetData& AssetData)
{
	FString Filename;
	if (FPackageName::DoesPackageExist(AssetData.PackageName.ToString(), nullptr, &Filename))
	{
		return FPaths::ConvertRelativePathToFull(Filename);
	}

	if (FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), Filename, FPackageName::GetAssetPackageExtension()))
	{
		return FPaths::ConvertRelativePathToFull(Filename);
	}
	return FString();
}

void FUnrealMCPUtils::CollectDirtyPackages(TArray<UPackage*>& OutPackages)
{
	OutPackages.Reset();

	TArray<UPackage*> Packages;
	FEditorFileUtils::GetDirtyWorldPackages(Packages);
	FEditorFileUtils::GetDirtyContentPackages(Packages);

	TSet<UPackage*> Seen;
	for (UPackage* Package : Packages)
	{
		if (!Package || Seen.Contains(Package) || !Package->IsDirty())
		{
			continue;
		}
		Seen.Add(Package);
		OutPackages.Add(Package);
	}
	OutPackages.Sort([](const UPackage& A, const UPackage& B)
	{
		return A.GetName() < B.GetName();
	});
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::DirtyPackagesToJson(
	const TArray<UPackage*>& Packages,
	const FUnrealMCPJsonFieldSet* Fields)
{
	TArray<TSharedPtr<FJsonValue>> Items;
	for (UPackage* Package : Packages)
	{
		if (!Package)
		{
			continue;
		}

		FString ObjectPath;
		FString ClassName;
		SummarizePackage(Package->GetFName(), ObjectPath, ClassName);
		if (ClassName.IsEmpty())
		{
			if (UObject* Asset = Package->FindAssetInPackage())
			{
				ClassName = Asset->GetClass()->GetName();
			}
		}

		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		if (!Fields || Fields->Matches(TEXT("package")))
		{
			Item->SetStringField(TEXT("package"), Package->GetName());
		}
		if (!Fields || Fields->Matches(TEXT("class")))
		{
			Item->SetStringField(TEXT("class"), ClassName);
		}
		if (!Fields || Fields->Matches(TEXT("is_map")))
		{
			Item->SetBoolField(TEXT("is_map"), Package->ContainsMap() || UWorld::FindWorldInPackage(Package) != nullptr);
		}
		if (!Fields || Fields->Matches(TEXT("filesystem_path")))
		{
			Item->SetStringField(TEXT("filesystem_path"), PackageFilesystemPath(Package));
		}
		Items.Add(MakeShareable(new FJsonValueObject(Item)));
	}
	return Items;
}

void FUnrealMCPUtils::SummarizePackage(FName PackageName, FString& OutObjectPath, FString& OutClass)
{
	OutObjectPath.Reset();
	OutClass.Reset();

	TArray<FAssetData> Assets;
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPackageName(PackageName, Assets);

	const FAssetData* Chosen = nullptr;
	const FString ShortName = FPackageName::GetShortName(PackageName.ToString());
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
	if (Chosen)
	{
		OutObjectPath = Chosen->ObjectPath.ToString();
		OutClass = Chosen->AssetClass.ToString();
	}
}

FString FUnrealMCPUtils::PackageFilesystemPath(const UPackage* Package)
{
	if (!Package)
	{
		return FString();
	}

	const FString PackageName = Package->GetName();
	FString Filename;
	if (FPackageName::DoesPackageExist(PackageName, nullptr, &Filename))
	{
		return FPaths::ConvertRelativePathToFull(Filename);
	}

	const FString& Extension = Package->ContainsMap()
		? FPackageName::GetMapPackageExtension()
		: FPackageName::GetAssetPackageExtension();
	if (FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, Extension))
	{
		return FPaths::ConvertRelativePathToFull(Filename);
	}
	return FString();
}

void FUnrealMCPUtils::PrepareTransactional(UObject* Object)
{
	if (Object)
	{
		Object->SetFlags(RF_Transactional);
		Object->Modify();
	}
}

bool FUnrealMCPUtils::CheckoutForEdit(UObject* Asset, FString& OutError, FUnrealMCPCheckoutGuard* Guard)
{
	if (!Asset)
	{
		return CheckoutPackage(nullptr, OutError);
	}
	UPackage* Package = Asset->GetOutermost();
	if (Guard)
	{
		Guard->Capture(Package);
	}
	if (!CheckoutPackage(Package, OutError))
	{
		return false;
	}
	PrepareTransactional(Asset);
	return true;
}

UPackage* FUnrealMCPUtils::CreateAssetPackage(const FString& Path, FUnrealMCPAssetPath& OutParsed, FString& OutCode, FString& OutError)
{
	if (Path.IsEmpty())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("path is required");
		return nullptr;
	}
	if (!ParseAssetPath(Path, OutParsed, OutError))
	{
		OutCode = TEXT("InvalidPath");
		return nullptr;
	}
	if (FPackageName::DoesPackageExist(OutParsed.PackageName))
	{
		OutCode = TEXT("AlreadyExists");
		OutError = FString::Printf(TEXT("Package already exists: %s"), *OutParsed.PackageName);
		return nullptr;
	}
	UPackage* Package = CreatePackage(*OutParsed.PackageName);
	if (!Package)
	{
		OutCode = TEXT("CreateFailed");
		OutError = TEXT("Failed to create package");
		return nullptr;
	}
	return Package;
}

void FUnrealMCPUtils::RegisterCreatedAsset(UObject* Asset)
{
	if (Asset)
	{
		FAssetRegistryModule::AssetCreated(Asset);
	}
}

bool FUnrealMCPUtils::CheckoutPackage(UPackage* Package, FString& OutError)
{
	if (!Package)
	{
		OutError = TEXT("Invalid package");
		return false;
	}

	FString Filename;
	const FString PackageName = Package->GetName();
	if (!FPackageName::DoesPackageExist(PackageName, nullptr, &Filename))
	{
		if (!FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, FPackageName::GetAssetPackageExtension()))
		{
			return true;
		}
	}

	ISourceControlModule& SourceControl = ISourceControlModule::Get();
	if (SourceControl.IsEnabled() && SourceControl.GetProvider().IsAvailable())
	{
		const bool bWasReadOnly = IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename);
		if (!USourceControlHelpers::CheckOutOrAddFile(Filename, true))
		{
			OutError = FString::Printf(TEXT("Source control checkout failed: %s"), *USourceControlHelpers::LastErrorMsg().ToString());
			return false;
		}
		RecordCheckout(Package, Filename, bWasReadOnly);
		return true;
	}

	if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
	{
		OutError = FString::Printf(TEXT("File is read-only and source control is unavailable: %s"), *Filename);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::CheckoutPackageForDelete(UPackage* Package, FString& OutError)
{
	if (!Package)
	{
		OutError = TEXT("Invalid package");
		return false;
	}

	FString Filename;
	if (!FPackageName::DoesPackageExist(Package->GetName(), nullptr, &Filename))
	{
		// New or in-memory asset: nothing to check out before deleting.
		return true;
	}

	ISourceControlModule& SourceControl = ISourceControlModule::Get();
	if (!SourceControl.IsEnabled() || !SourceControl.GetProvider().IsAvailable())
	{
		if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
		{
			OutError = FString::Printf(TEXT("File is read-only and source control is unavailable: %s"), *Filename);
			return false;
		}
		return true;
	}

	const FSourceControlState State = USourceControlHelpers::QueryFileState(Filename, true);
	if (!State.bIsValid)
	{
		if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
		{
			OutError = FString::Printf(TEXT("File is read-only and its source control state is unavailable: %s"), *Filename);
			return false;
		}
		return true;
	}
	if (State.bIsAdded || State.bIsDeleted)
	{
		return true;
	}
	if (!State.bIsSourceControlled)
	{
		return true;
	}
	if (State.bIsCheckedOutOther)
	{
		OutError = FString::Printf(TEXT("File is checked out by another user: %s"), *Filename);
		return false;
	}
	if (!USourceControlHelpers::CheckOutFile(Filename, true))
	{
		OutError = FString::Printf(TEXT("Source control checkout failed: %s"), *USourceControlHelpers::LastErrorMsg().ToString());
		return false;
	}
	RecordCheckout(Package, Filename, true);
	return true;
}

bool FUnrealMCPUtils::SavePackageForAsset(UObject* Asset, FString& OutError)
{
	if (!Asset)
	{
		OutError = TEXT("Invalid asset");
		return false;
	}

	UPackage* Package = Asset->GetOutermost();
	FString Filename;
	if (!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), Filename, FPackageName::GetAssetPackageExtension()))
	{
		OutError = FString::Printf(TEXT("Could not convert package '%s' to filename"), *Package->GetName());
		return false;
	}

	Package->MarkPackageDirty();
	if (!UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *Filename))
	{
		OutError = FString::Printf(TEXT("Failed to save package '%s'"), *Package->GetName());
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::CheckoutLevelPackages(
	ULevel* Level,
	bool bIncludeRelated,
	TArray<FString>& OutCheckedOut,
	TArray<FString>& OutRelated,
	FString& OutError)
{
	OutCheckedOut.Reset();
	OutRelated.Reset();
	if (!Level)
	{
		OutError = TEXT("Level is null");
		return false;
	}

	TArray<UPackage*> Packages;
	auto AddPackage = [&Packages](UPackage* Package)
	{
		if (Package && !Packages.Contains(Package))
		{
			Packages.Add(Package);
		}
	};
	AddPackage(Level->GetOutermost());

	if (bIncludeRelated)
	{
		auto AddRelated = [&Packages, &OutRelated](UMapBuildDataRegistry* BuildData)
		{
			if (!BuildData || BuildData->IsLegacyBuildData())
			{
				return;
			}
			UPackage* BuiltPackage = BuildData->GetOutermost();
			if (!BuiltPackage)
			{
				return;
			}
			if (!OutRelated.Contains(BuiltPackage->GetName()))
			{
				OutRelated.Add(BuiltPackage->GetName());
			}
			// Developer packages are disposable test content and cannot always be added to Perforce.
			if (BuiltPackage->GetName().StartsWith(TEXT("/Game/Developers/")))
			{
				return;
			}
			// SaveMapDataPackages only writes dirty packages; check out only what will change.
			if (BuiltPackage->IsDirty() && !Packages.Contains(BuiltPackage))
			{
				Packages.Add(BuiltPackage);
			}
		};
		AddRelated(Level->MapBuildData);
		if (UWorld* World = Level->GetWorld())
		{
			if (World->PersistentLevel && World->PersistentLevel != Level)
			{
				AddRelated(World->PersistentLevel->MapBuildData);
			}
		}
	}

	for (UPackage* Package : Packages)
	{
		FString CheckoutError;
		if (!CheckoutPackage(Package, CheckoutError))
		{
			OutError = FString::Printf(
				TEXT("Failed to check out '%s': %s"), *Package->GetName(), *CheckoutError);
			return false;
		}
		OutCheckedOut.Add(Package->GetName());
	}
	return true;
}

bool FUnrealMCPUtils::SaveLoadedLevel(
	ULevel* Level,
	FString& OutCode,
	FString& OutError,
	bool bCheckoutRelated,
	TArray<FString>* OutCheckedOut,
	TArray<FString>* OutRelated)
{
	if (!Level)
	{
		OutCode = TEXT("LevelNotFound");
		OutError = TEXT("Level is null");
		return false;
	}
	if (GLevelEditorModeTools().IsModeActive(FBuiltinEditorModes::EM_InterpEdit))
	{
		OutCode = TEXT("SaveFailed");
		OutError = TEXT("Close Matinee before saving a level");
		return false;
	}

	UPackage* Package = Level->GetOutermost();
	const FString PackageName = Package ? Package->GetName() : FString();
	const bool bOnDisk = Package
		&& FPackageName::IsValidLongPackageName(PackageName, false)
		&& FPackageName::DoesPackageExist(PackageName);
	if (!bOnDisk)
	{
		OutCode = TEXT("LevelNotOnDisk");
		OutError = FString::Printf(TEXT("Level '%s' has not been saved to disk"), *PackageName);
		return false;
	}
	TArray<FString> CheckedOut;
	TArray<FString> Related;
	if (!CheckoutLevelPackages(Level, bCheckoutRelated, CheckedOut, Related, OutError))
	{
		OutCode = TEXT("CheckoutFailed");
		return false;
	}
	if (OutCheckedOut)
	{
		*OutCheckedOut = CheckedOut;
	}
	if (OutRelated)
	{
		*OutRelated = Related;
	}

	FString Filename;
	if (!FPackageName::DoesPackageExist(Package->GetName(), nullptr, &Filename))
	{
		OutCode = TEXT("LevelNotOnDisk");
		OutError = FString::Printf(TEXT("Level '%s' has not been saved to disk"), *Package->GetName());
		return false;
	}

	// SavePackageForAsset always writes .uasset. Pass the existing .umap path so SaveLevel does not open a Save As dialog.
	if (!FEditorFileUtils::SaveLevel(Level, Filename))
	{
		OutCode = TEXT("SaveFailed");
		OutError = FString::Printf(TEXT("Failed to save level '%s'"), *Package->GetName());
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::CheckoutAndSave(UObject* Asset, bool bSave, FString& OutError, FString* OutCode)
{
	if (ULevelScriptBlueprint* LevelBlueprint = Cast<ULevelScriptBlueprint>(Asset))
	{
		ULevel* Level = LevelBlueprint->GetTypedOuter<ULevel>();
		if (!bSave)
		{
			UPackage* Package = Level ? Level->GetOutermost() : LevelBlueprint->GetOutermost();
			if (!CheckoutPackage(Package, OutError))
			{
				if (OutCode)
				{
					*OutCode = TEXT("CheckoutFailed");
				}
				return false;
			}
			if (Package)
			{
				Package->MarkPackageDirty();
			}
			return true;
		}

		FString Code;
		if (!SaveLoadedLevel(Level, Code, OutError))
		{
			if (OutCode)
			{
				*OutCode = Code;
			}
			return false;
		}
		return true;
	}

	UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
	if (!CheckoutPackage(Package, OutError))
	{
		return false;
	}
	if (bSave)
	{
		return SavePackageForAsset(Asset, OutError);
	}
	if (Package)
	{
		Package->MarkPackageDirty();
	}
	return true;
}

bool FUnrealMCPUtils::SaveNewAsset(UObject* Asset, bool bSave, FString& OutError)
{
	if (!Asset)
	{
		OutError = TEXT("Invalid asset");
		return false;
	}

	UPackage* Package = Asset->GetOutermost();
	if (!bSave)
	{
		if (Package)
		{
			Package->MarkPackageDirty();
		}
		return true;
	}

	// Perforce refuses to mark a file for add until it exists on disk.
	if (!SavePackageForAsset(Asset, OutError))
	{
		return false;
	}
	return CheckoutPackage(Package, OutError);
}

void FUnrealMCPUtils::DiscardNewAsset(UObject* Asset)
{
	if (!Asset)
	{
		return;
	}

	TArray<UObject*> Objects;
	Objects.Add(Asset);
	ObjectTools::ForceDeleteObjects(Objects, false);
}

FUnrealMCPResult FUnrealMCPUtils::FinishAssetWrite(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload, bool bNewAsset)
{
	const bool bSave = GetBoolParam(Params, TEXT("save"), true);
	FString Error;
	FString CauseCode;
	const bool bSaved = bNewAsset
		? SaveNewAsset(Asset, bSave, Error)
		: CheckoutAndSave(Asset, bSave, Error, &CauseCode);
	if (!bSaved)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		if (!CauseCode.IsEmpty())
		{
			Details->SetStringField(TEXT("cause_code"), CauseCode);
		}
		return FUnrealMCPResult::Error(
			TEXT("SaveFailed"),
			CauseCode.IsEmpty() ? Error : FString::Printf(TEXT("%s (%s)"), *Error, *CauseCode),
			Details);
	}
	AddWriteStateJson(Payload, Asset, bSave, bSave);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPUtils::DeleteAssetObject(UObject* Asset, bool bForce)
{
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), TEXT("Asset is null"));
	}

	const FString ObjectPath = Asset->GetPathName();

	TArray<UObject*> Assets;
	Assets.Add(Asset);
	const FUnrealMCPResult Result = DeleteAssetObjects(Assets, bForce);
	if (!Result.bOk)
	{
		return Result;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("deleted"), ObjectPath);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPUtils::EnsureAssetEditorsClosed(const TArray<UObject*>& Assets, bool bForce)
{
	UAssetEditorSubsystem* AssetEditor = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditor)
	{
		return FUnrealMCPResult::Ok();
	}

	TArray<TSharedPtr<FJsonValue>> OpenEditors;
	for (UObject* Asset : Assets)
	{
		if (!Asset)
		{
			continue;
		}
		if (AssetEditor->FindEditorsForAsset(Asset).Num() == 0)
		{
			continue;
		}
		if (!bForce)
		{
			OpenEditors.Add(MakeShared<FJsonValueString>(Asset->GetPathName()));
			continue;
		}
		UPackage* Package = Asset->GetOutermost();
		if (Package && Package->IsDirty())
		{
			return FUnrealMCPResult::Error(
				TEXT("PackageDirty"),
				FString::Printf(TEXT("Package has unsaved changes: %s"), *Package->GetName()));
		}
		AssetEditor->CloseAllEditorsForAsset(Asset);
	}

	if (OpenEditors.Num() == 0)
	{
		return FUnrealMCPResult::Ok();
	}
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetArrayField(TEXT("open_editors"), OpenEditors);
	Details->SetNumberField(TEXT("count"), OpenEditors.Num());
	Details->SetStringField(
		TEXT("hint"),
		TEXT("Call asset_close_editors first, or pass force=true to close clean editors before deleting."));
	return FUnrealMCPResult::Error(
		TEXT("AssetOpen"),
		FString::Printf(TEXT("%d asset(s) are open in an editor"), OpenEditors.Num()),
		Details);
}

TArray<UObject*> FUnrealMCPUtils::TransientReferencers(const TArray<UObject*>& Assets)
{
	TArray<UObject*> Result;
	if (Assets.Num() == 0)
	{
		return Result;
	}
	const TArray<UObject*> Referencers = FReferencerFinder::GetAllReferencers(Assets, nullptr);
	for (UObject* Referencer : Referencers)
	{
		if (!Referencer || Referencer->IsPendingKill())
		{
			continue;
		}
		const FString Name = Referencer->GetName();
		const FString ClassName =
			Referencer->GetClass() ? Referencer->GetClass()->GetName() : FString();
		if (ClassName == TEXT("GCObjectReferencer"))
		{
			// GC bookkeeping holds every object it has seen; it is not an editor reference.
			continue;
		}
		if (Referencer->GetOutermost() == GetTransientPackage()
			|| Name.StartsWith(TEXT("REINST_"))
			|| Name.StartsWith(TEXT("TRASHCLASS_")))
		{
			Result.AddUnique(Referencer);
		}
	}
	return Result;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::MemoryReferencerDetails(const TArray<UObject*>& Assets, int32 MaxItems)
{
	const TArray<UObject*> Referencers = TransientReferencers(Assets);
	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(FMath::Min(Referencers.Num(), FMath::Max(0, MaxItems)));
	for (int32 Index = 0; Index < Referencers.Num() && Index < MaxItems; ++Index)
	{
		UObject* Referencer = Referencers[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("object_path"), Referencer->GetPathName());
		Row->SetStringField(
			TEXT("class"), Referencer->GetClass() ? Referencer->GetClass()->GetName() : FString());
		Row->SetStringField(
			TEXT("outer"),
			Referencer->GetOutermost() ? Referencer->GetOutermost()->GetName() : FString());
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
	}
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetNumberField(TEXT("memory_referencers_total"), Referencers.Num());
	Details->SetBoolField(TEXT("memory_referencers_truncated"), Referencers.Num() > Rows.Num());
	Details->SetArrayField(TEXT("memory_referencers"), Rows);
	return Details;
}

FUnrealMCPResult FUnrealMCPUtils::DeleteAssetObjects(const TArray<UObject*>& Assets, bool bForce)
{
	if (Assets.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("No assets to delete"));
	}

	const FUnrealMCPResult Busy = RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}

	const FUnrealMCPResult EditorsResult = EnsureAssetEditorsClosed(Assets, bForce);
	if (!EditorsResult.bOk)
	{
		return EditorsResult;
	}

	bool bHasAnimBlueprint = false;
	for (UObject* Asset : Assets)
	{
		if (Asset && Asset->IsA<UAnimBlueprint>())
		{
			bHasAnimBlueprint = true;
			break;
		}
	}
	if (bForce && bHasAnimBlueprint)
	{
		TSharedPtr<FJsonObject> MemoryDetails = MemoryReferencerDetails(Assets, 10);
		const int32 MemoryTotal = static_cast<int32>(
			MemoryDetails->GetNumberField(TEXT("memory_referencers_total")));
		if (MemoryTotal > 0)
		{
			MemoryDetails->SetStringField(
				TEXT("hint"),
				TEXT("Transient objects still reference the asset. Restart the editor and delete without force; ")
				TEXT("force=true can hang in Force Deleting for a recently compiled Blueprint."));
			return FUnrealMCPResult::Error(
				TEXT("ForceUnsafe"),
				FString::Printf(
					TEXT("%d transient object(s) still reference the asset; restart the editor before force-deleting"),
					MemoryTotal),
				MemoryDetails);
		}
	}

	TArray<FString> ObjectPaths;
	TArray<FName> PackageNames;
	TArray<FString> PackageFilenames;
	TArray<FString> RevertOnFailure;
	TArray<UPackage*> Packages;
	TArray<UObject*> ObjectsToDelete;
	ObjectPaths.Reserve(Assets.Num());
	PackageNames.Reserve(Assets.Num());
	Packages.Reserve(Assets.Num());
	ObjectsToDelete.Reserve(Assets.Num());
	for (UObject* Asset : Assets)
	{
		if (!Asset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), TEXT("Asset is null"));
		}
		UPackage* Package = Asset->GetOutermost();
		FString CheckoutError;
		FString CheckoutFilename;
		const bool bWasReadOnly = Package
			&& FPackageName::DoesPackageExist(Package->GetName(), nullptr, &CheckoutFilename)
			&& IFileManager::Get().FileExists(*CheckoutFilename)
			&& IFileManager::Get().IsReadOnly(*CheckoutFilename);
		if (!CheckoutPackageForDelete(Package, CheckoutError))
		{
			if (bWasReadOnly)
			{
				USourceControlHelpers::RevertFiles({ CheckoutFilename }, true);
			}
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
		}
		if (bWasReadOnly)
		{
			RevertOnFailure.Add(CheckoutFilename);
		}
		FString Filename;
		if (Package && FPackageName::DoesPackageExist(Package->GetName(), nullptr, &Filename))
		{
			PackageFilenames.Add(Filename);
		}
		ObjectPaths.Add(Asset->GetPathName());
		PackageNames.Add(Package ? Package->GetFName() : NAME_None);
		Packages.Add(Package);
		ObjectsToDelete.Add(Asset);
	}

	const int32 Deleted = bForce
		? ObjectTools::ForceDeleteObjects(ObjectsToDelete, false)
		: ObjectTools::DeleteObjects(ObjectsToDelete, false);

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FString> Remaining;
	for (int32 Index = 0; Index < PackageNames.Num(); ++Index)
	{
		if (PackageNames[Index].IsNone())
		{
			Remaining.Add(ObjectPaths[Index]);
			continue;
		}

		TArray<FAssetData> Found;
		AssetRegistry.GetAssetsByPackageName(PackageNames[Index], Found);
		if (Found.Num() > 0)
		{
			Remaining.Add(ObjectPaths[Index]);
		}
	}

	if (Deleted <= 0 || Remaining.Num() > 0)
	{
		if (RevertOnFailure.Num() > 0)
		{
			USourceControlHelpers::RevertFiles(RevertOnFailure, true);
		}
		const TArray<FString>& FailedPaths = Remaining.Num() > 0 ? Remaining : ObjectPaths;
		return FUnrealMCPResult::Error(
			TEXT("DeleteFailed"),
			FString::Printf(TEXT("Failed to delete %d asset(s): %s"), FailedPaths.Num(), *FString::Join(FailedPaths, TEXT(", "))));
	}

	// ObjectTools already unloads empty packages. Only use the filenames captured before
	// deletion: the UPackage pointers may be stale once CleanupAfterSuccessfulDelete ran.
	for (const FString& Filename : PackageFilenames)
	{
		if (!IFileManager::Get().FileExists(*Filename))
		{
			continue;
		}
		IFileManager::Get().Delete(*Filename, false, true, true);
		if (IFileManager::Get().FileExists(*Filename))
		{
			if (RevertOnFailure.Num() > 0)
			{
				USourceControlHelpers::RevertFiles(RevertOnFailure, true);
			}
			return FUnrealMCPResult::Error(
				TEXT("DeleteFailed"),
				FString::Printf(TEXT("Asset was removed but the file still exists: %s"), *Filename));
		}
	}

	TArray<TSharedPtr<FJsonValue>> DeletedJson;
	DeletedJson.Reserve(ObjectPaths.Num());
	for (const FString& ObjectPath : ObjectPaths)
	{
		DeletedJson.Add(MakeShareable(new FJsonValueString(ObjectPath)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("deleted"), DeletedJson);
	Payload->SetNumberField(TEXT("count"), ObjectPaths.Num());
	return FUnrealMCPResult::Ok(Payload);
}

void FUnrealMCPUtils::ReleaseToTransient(UObject* Object)
{
	if (Object)
	{
		Object->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
	}
}

void FUnrealMCPUtils::DiscardPackageAssets(UPackage* Package)
{
	if (!Package)
	{
		return;
	}
	TArray<UObject*> Objects;
	GetObjectsWithOuter(Package, Objects, false);
	for (int32 Index = Objects.Num() - 1; Index >= 0; --Index)
	{
		if (IsValid(Objects[Index]))
		{
			DiscardNewAsset(Objects[Index]);
		}
	}
}
