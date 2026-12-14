// Split from UnrealMCPLevelHandlerWorld.cpp. Method definitions for World; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPLevelHandler::HandleAddStreaming(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}
	if (World->WorldComposition)
	{
		return _LevelHandler::AddCompositionTile(World, Params);
	}

	FString ClassError;
	UClass* StreamingClass = _LevelHandler::ResolveStreamingClass(FUnrealMCPUtils::GetStringParam(Params, TEXT("streaming")), ClassError);
	if (!StreamingClass)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ClassError);
	}

	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString ParseError;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, ParseError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParseError);
	}
	if (!Parsed.PackageName.StartsWith(TEXT("/Game/")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Level path must be under /Game"));
	}
	if (_LevelHandler::HasStreamingPackage(World, Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("StreamingExists"), FString::Printf(TEXT("'%s' is already in this world"), *Parsed.PackageName));
	}

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	FString TransformError;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, TransformError)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, TransformError)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, TransformError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TransformError);
	}
	const bool bHasTransform = bLocation || bRotation || bScale;
	const FTransform LevelTransform(Rotation, Location, Scale);

	bool bCreatePresent = false;
	bool bCreate = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("create"), bCreatePresent, bCreate, TransformError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TransformError);
	}

	ULevelStreaming* StreamingLevel = nullptr;
	if (bCreate)
	{
		if (FPackageName::DoesPackageExist(Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
		}
		FString ExistingError;
		const FAssetData Existing = FUnrealMCPUtils::FindAssetData(Path, ExistingError);
		if (Existing.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
		}

		const FString Filename = FPackageName::LongPackageNameToFilename(Parsed.PackageName, FPackageName::GetMapPackageExtension());
		FUnrealMCPDirtyGuard Guard(World);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		StreamingLevel = UEditorLevelUtils::CreateNewStreamingLevelForWorld(*World, StreamingClass, Filename, false, nullptr);
		if (!StreamingLevel)
		{
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to create streaming level '%s'"), *Parsed.PackageName));
		}
		if (bHasTransform)
		{
			StreamingLevel->Modify();
			StreamingLevel->LevelTransform = LevelTransform;
		}

		// The engine saves the new map before it can be added to source control; undo that
		// write when the checkout fails so no orphan map is left behind.
		auto RollbackNewStreamingLevel = [&]()
		{
			ULevel* CreatedLevel = StreamingLevel->GetLoadedLevel();
			UWorld* CreatedWorld = CreatedLevel ? CreatedLevel->GetWorld() : nullptr;
			if (CreatedLevel && !CreatedLevel->IsPersistentLevel())
			{
				UEditorLevelUtils::RemoveLevelFromWorld(CreatedLevel);
			}
			else
			{
				StreamingLevel->MarkPendingKill();
				World->RemoveStreamingLevel(StreamingLevel);
				World->RefreshStreamingLevels(TArray<ULevelStreaming*>());
			}
			if (CreatedWorld)
			{
				FAssetRegistryModule::AssetDeleted(CreatedWorld);
			}
			if (UPackage* CreatedPackage = FindPackage(nullptr, *Parsed.PackageName))
			{
				ResetLoaders(CreatedPackage);
				CreatedPackage->SetDirtyFlag(false);
				CreatedPackage->MarkPendingKill();
			}
			IFileManager::Get().Delete(*Filename, false, true, true);
			Guard.Restore();
			World->BroadcastLevelsChanged();
			FEditorDelegates::RefreshLevelBrowser.Broadcast();
			_LevelHandler::RedrawEditorViewports();
		};

		UPackage* NewPackage = StreamingLevel->GetLoadedLevel() ? StreamingLevel->GetLoadedLevel()->GetOutermost() : FindPackage(nullptr, *Parsed.PackageName);
		if (!NewPackage)
		{
			RollbackNewStreamingLevel();
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("path"));
			Details->SetBoolField(TEXT("rolled_back"), true);
			Details->SetStringField(TEXT("file"), Filename);
			return FUnrealMCPResult::Error(
				TEXT("CheckoutFailed"),
				FString::Printf(TEXT("Streaming level '%s' was created but its package was not found; the new map was removed"), *Parsed.PackageName),
				Details);
		}
		FString CheckoutError;
		if (!FUnrealMCPUtils::CheckoutPackage(NewPackage, CheckoutError))
		{
			RollbackNewStreamingLevel();
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("path"));
			Details->SetBoolField(TEXT("rolled_back"), true);
			Details->SetStringField(TEXT("file"), Filename);
			return FUnrealMCPResult::Error(
				TEXT("CheckoutFailed"),
				FString::Printf(TEXT("Streaming level '%s' could not be added to source control: %s; the new map was removed"), *Parsed.PackageName, *CheckoutError),
				Details);
		}
	}
	else
	{
		FString AssetError;
		const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, AssetError);
		if (!AssetData.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), AssetError.IsEmpty() ? TEXT("Map was not found") : AssetError);
		}
		if (AssetData.AssetClass != UWorld::StaticClass()->GetFName())
		{
			return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a World"), *Path));
		}
		StreamingLevel = UEditorLevelUtils::AddLevelToWorld(World, *Parsed.PackageName, StreamingClass, bHasTransform ? LevelTransform : FTransform::Identity);
		if (!StreamingLevel)
		{
			return FUnrealMCPResult::Error(TEXT("AddFailed"), FString::Printf(TEXT("Failed to add '%s'"), *Parsed.PackageName));
		}
	}

	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::StreamingToJson(World, StreamingLevel);
	Payload->SetBoolField(TEXT("created"), bCreate);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLandscapeLayer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	int32 X = 0;
	int32 Y = 0;
	int32 Width = 0;
	int32 Height = 0;
	FString Error;
	if (!_LevelHandler::ReadLandscapeRect(Params, X, Y, Width, Height, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString LayerName = FUnrealMCPUtils::GetStringParam(Params, TEXT("layer"));
	if (LayerName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer is required"));
	}
	const bool bWeight = Params.IsValid() && Params->HasField(TEXT("weight"));
	const bool bRaw = Params.IsValid() && Params->HasField(TEXT("raw"));
	if (bWeight == bRaw)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("provide either weight or raw"));
	}
	TArray<uint8> Weights;
	Weights.SetNumUninitialized(Width * Height);
	if (bWeight)
	{
		double WeightValue = 0.0;
		if (!Params->TryGetNumberField(TEXT("weight"), WeightValue) || WeightValue < 0.0 || WeightValue > 255.0 || FMath::Frac(WeightValue) != 0.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("weight must be an integer from 0 to 255"));
		}
		for (uint8& Weight : Weights)
		{
			Weight = static_cast<uint8>(WeightValue);
		}
	}
	else
	{
		FString RawPath;
		if (!Params->TryGetStringField(TEXT("raw"), RawPath) || RawPath.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("raw must be a file path"));
		}
		if (!FFileHelper::LoadFileToArray(Weights, *RawPath) || Weights.Num() != Width * Height)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("raw file must be %d bytes"), Width * Height));
		}
	}

	FString Code;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(Landscape))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The landscape level is locked"));
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("LandscapeNotFound"), TEXT("The landscape has no info"));
	}
	ULandscapeLayerInfoObject* LayerInfo = nullptr;
	for (const FLandscapeInfoLayerSettings& Layer : Info->Layers)
	{
		if (Layer.LayerName.ToString().Equals(LayerName, ESearchCase::IgnoreCase)
			|| (Layer.LayerInfoObj && Layer.LayerInfoObj->LayerName.ToString().Equals(LayerName, ESearchCase::IgnoreCase)))
		{
			LayerInfo = Layer.LayerInfoObj;
			break;
		}
	}
	if (!LayerInfo)
	{
		return FUnrealMCPResult::Error(TEXT("LayerNotFound"), FString::Printf(TEXT("Landscape layer '%s' was not found"), *LayerName));
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetLandscapeLayer", "Set Landscape Layer"));
	Landscape->Modify();
	FLandscapeEditDataInterface Editor(Info);
	Editor.SetAlphaData(LayerInfo, X, Y, X + Width - 1, Y + Height - 1, Weights.GetData(), Width);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::LandscapeToJson(Landscape);
	Payload->SetStringField(TEXT("layer"), LayerInfo->LayerName.ToString());
	Payload->SetNumberField(TEXT("count"), Weights.Num());
	return FUnrealMCPResult::Ok(Payload);
}
