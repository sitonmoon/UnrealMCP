// Split from UnrealMCPUtils.cpp. Asset import helpers; included at the end of that translation unit.

TSet<FString> FUnrealMCPUtils::SnapshotFolderAssets(const FString& FolderPath)
{
	TSet<FString> Paths;
	IAssetRegistry& AssetRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Assets;
	AssetRegistry.GetAssetsByPath(FName(*FolderPath), Assets, false);
	for (const FAssetData& Asset : Assets)
	{
		Paths.Add(Asset.ObjectPath.ToString());
	}
	return Paths;
}

bool FUnrealMCPUtils::ImportAssetFile(
	const FString& File,
	const FString& DestinationPath,
	const FString& DestinationName,
	UFactory* Factory,
	UObject* Options,
	bool bReplace,
	FUnrealMCPImportResult& OutResult,
	FString& OutCode,
	FString& OutError)
{
	OutResult = FUnrealMCPImportResult();
	const FString FullFile = FPaths::ConvertRelativePathToFull(File);
	if (!FPaths::FileExists(FullFile))
	{
		OutCode = TEXT("SourceFileMissing");
		OutError = FString::Printf(TEXT("Source file does not exist: %s"), *FullFile);
		return false;
	}

	UAssetImportTask* Task = NewObject<UAssetImportTask>();
	Task->Filename = FullFile;
	Task->DestinationPath = DestinationPath;
	Task->DestinationName = DestinationName;
	Task->bAutomated = true;
	// Save=false: saving through AssetTools can prompt for source control. The caller saves via SaveImportedObject.
	Task->bSave = false;
	Task->bReplaceExisting = bReplace;
	Task->bReplaceExistingSettings = bReplace;
	Task->Factory = Factory;
	Task->Options = Options;

	TArray<UAssetImportTask*> Tasks;
	Tasks.Add(Task);
	FAssetToolsModule& AssetTools =
		FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	AssetTools.Get().ImportAssetTasks(Tasks);

	for (const FString& ObjectPath : Task->ImportedObjectPaths)
	{
		OutResult.ImportedObjectPaths.AddUnique(ObjectPath);
	}
	if (OutResult.ImportedObjectPaths.Num() == 0)
	{
		OutCode = TEXT("ImportFailed");
		OutError = FString::Printf(
			TEXT("No importer produced an asset for '%s' in '%s'. Check the file extension, that an editor factory accepts it, and that the destination folder exists (create it with asset_create_folder)."),
			*FullFile,
			*DestinationPath);
		return false;
	}
	OutResult.PrimaryObjectPath = OutResult.ImportedObjectPaths[0];
	return true;
}

bool FUnrealMCPUtils::SaveImportedObject(
	const FString& ObjectPath,
	bool bSave,
	bool bWasExisting,
	FString& OutCode,
	FString& OutError)
{
	UObject* Asset = LoadObject<UObject>(nullptr, *ObjectPath);
	if (!Asset)
	{
		OutCode = TEXT("ImportFailed");
		OutError = FString::Printf(TEXT("Imported object could not be loaded: %s"), *ObjectPath);
		return false;
	}

	const bool bSaved = bWasExisting
		? CheckoutAndSave(Asset, bSave, OutError, &OutCode)
		: SaveNewAsset(Asset, bSave, OutError);
	if (!bSaved && OutCode.IsEmpty())
	{
		OutCode = TEXT("SaveFailed");
	}
	return bSaved;
}
