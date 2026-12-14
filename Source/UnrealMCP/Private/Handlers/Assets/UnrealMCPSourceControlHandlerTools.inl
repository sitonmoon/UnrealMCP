// Split from UnrealMCPSourceControlHandler.cpp. Method definitions for Tools; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleCheckout(const TSharedPtr<FJsonObject>& Params) const
{
	FString PathError;
	const TArray<FString> Paths = CollectPaths(Params, PathError);
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PathError);
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	const bool bAddIfNew = FUnrealMCPUtils::GetBoolParam(Params, TEXT("add_if_new"), true);

	TArray<_SourceControlHandler::ResolvedPath> Resolved;
	_SourceControlHandler::ResolveAll(Paths, Resolved);
	FString OutsideError;
	if (_SourceControlHandler::FindOutsideProject(Resolved, OutsideError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OutsideError);
	}

	TArray<FString> QueryFiles;
	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (Item.Error.IsEmpty() && !Item.bIsDirectory && !Item.Filename.IsEmpty())
		{
			QueryFiles.AddUnique(Item.Filename);
		}
	}

	TArray<FSourceControlState> QueriedStates;
	QueriedStates.SetNum(QueryFiles.Num());
	FString QueryError;
	bool bQueried = true;
	for (int32 Start = 0; Start < QueryFiles.Num(); Start += _SourceControlHandler::SyncBatchCount)
	{
		const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, QueryFiles.Num());
		TArray<FString> Batch;
		Batch.Reserve(End - Start);
		for (int32 Index = Start; Index < End; ++Index)
		{
			Batch.Add(QueryFiles[Index]);
		}
		TArray<FSourceControlState> BatchStates;
		FString BatchError;
		if (!_SourceControlHandler::QueryStates(Batch, true, BatchStates, BatchError))
		{
			bQueried = false;
			QueryError = BatchError;
			break;
		}
		for (int32 Index = 0; Index < Batch.Num(); ++Index)
		{
			if (BatchStates.IsValidIndex(Index))
			{
				QueriedStates[Start + Index] = BatchStates[Index];
			}
		}
	}
	TMap<FString, FSourceControlState> StateByFilename;
	if (bQueried)
	{
		for (int32 Index = 0; Index < QueryFiles.Num(); ++Index)
		{
			StateByFilename.Add(QueryFiles[Index], QueriedStates[Index]);
		}
	}

	TArray<TSharedPtr<FJsonValue>> CheckedOut;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TArray<FString> ToCheckout;
	TArray<FString> ToAdd;
	TArray<FString> ToSyncThenCheckout;
	TArray<FString> CheckoutRequested;
	TArray<FString> AddRequested;
	TArray<FString> SyncThenCheckoutRequested;
	TSet<FString> SyncedBeforeCheckout;
	TMap<FString, FString> PrimaryRequestedByFilename;
	TMap<FString, TArray<FString>> AliasPaths;

	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (!Item.Error.IsEmpty())
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, Item.Error))));
			continue;
		}
		if (Item.bIsDirectory)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Directories are not supported")))));
			continue;
		}
		if (PrimaryRequestedByFilename.Contains(Item.Filename))
		{
			_SourceControlHandler::RememberAlias(Item.Filename, Item.Requested, PrimaryRequestedByFilename, AliasPaths);
			continue;
		}
		PrimaryRequestedByFilename.Add(Item.Filename, Item.Requested);

		const FSourceControlState* State = StateByFilename.Find(Item.Filename);
		if (!bQueried || !State || !State->bIsValid)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
				Item.Requested,
				QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError))));
			continue;
		}
		if (State->bIsCheckedOut || State->bIsAdded)
		{
			CheckedOut.Add(MakeShareable(new FJsonValueObject(StateToJson(Item.Requested, *State))));
			continue;
		}
		if (State->bCanCheckOut)
		{
			ToCheckout.Add(Item.Filename);
			CheckoutRequested.Add(Item.Requested);
			continue;
		}
		if (_SourceControlHandler::CanSyncBeforeCheckout(*State))
		{
			ToSyncThenCheckout.Add(Item.Filename);
			SyncThenCheckoutRequested.Add(Item.Requested);
			continue;
		}
		if (bAddIfNew && State->bCanAdd)
		{
			ToAdd.Add(Item.Filename);
			AddRequested.Add(Item.Requested);
			continue;
		}

		Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
			Item.Requested,
			_SourceControlHandler::CheckoutRejectReason(*State, bAddIfNew)))));
	}

	TArray<TSharedPtr<FJsonValue>> Reloaded;
	TArray<TSharedPtr<FJsonValue>> Unloaded;
	TArray<TSharedPtr<FJsonValue>> ReloadSkipped;
	if (ToSyncThenCheckout.Num() > 0)
	{
		TArray<FString> PackageLookupPaths = ToSyncThenCheckout;
		PackageLookupPaths.Append(SyncThenCheckoutRequested);
		TArray<UPackage*> LoadedPackages;
		CollectLoadedPackagesForPaths(PackageLookupPaths, LoadedPackages);
		PreparePackagesForRevert(LoadedPackages);

		TArray<FString> SyncFileErrors;
		_SourceControlHandler::SyncFiles(ToSyncThenCheckout, 0, _SourceControlHandler::SyncBatchCount, &SyncFileErrors);

		TArray<FSourceControlState> AfterSync;
		FString AfterSyncError;
		_SourceControlHandler::QueryStates(ToSyncThenCheckout, false, AfterSync, AfterSyncError);
		for (int32 Index = 0; Index < ToSyncThenCheckout.Num(); ++Index)
		{
			const FString FileError = SyncFileErrors.IsValidIndex(Index) ? SyncFileErrors[Index] : FString();
			const bool bReady = FileError.IsEmpty()
				&& AfterSync.IsValidIndex(Index)
				&& AfterSync[Index].bIsValid
				&& AfterSync[Index].bIsCurrent
				&& AfterSync[Index].bCanCheckOut;
			if (bReady)
			{
				ToCheckout.Add(ToSyncThenCheckout[Index]);
				CheckoutRequested.Add(SyncThenCheckoutRequested[Index]);
				SyncedBeforeCheckout.Add(ToSyncThenCheckout[Index]);
			}
			else
			{
				FString Message = FileError;
				if (Message.IsEmpty())
				{
					Message = AfterSync.IsValidIndex(Index)
						? _SourceControlHandler::CheckoutRejectReason(AfterSync[Index], bAddIfNew)
						: TEXT("Sync failed");
				}
				Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(SyncThenCheckoutRequested[Index], Message))));
			}
		}

		ReloadAndUnloadPackagesAfterRevert(LoadedPackages, Reloaded, Unloaded, ReloadSkipped);
	}

	auto FinishBatch = [&](const TArray<FString>& Filenames, const TArray<FString>& Requested, bool bAdd)
	{
		for (int32 Start = 0; Start < Filenames.Num(); Start += _SourceControlHandler::SyncBatchCount)
		{
			TArray<FString> BatchFiles;
			TArray<FString> BatchRequested;
			const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, Filenames.Num());
			BatchFiles.Reserve(End - Start);
			BatchRequested.Reserve(End - Start);
			for (int32 Index = Start; Index < End; ++Index)
			{
				BatchFiles.Add(Filenames[Index]);
				BatchRequested.Add(Requested[Index]);
			}

			const FString CommandError = bAdd
				? _SourceControlHandler::ExecuteOnFiles(ISourceControlOperation::Create<FMarkForAdd>(), BatchFiles)
				: _SourceControlHandler::ExecuteOnFiles(ISourceControlOperation::Create<FCheckOut>(), BatchFiles);
			TArray<FSourceControlState> After;
			_SourceControlHandler::ReadCachedStates(BatchFiles, After);
			for (int32 Index = 0; Index < BatchFiles.Num(); ++Index)
			{
				const bool bOpened = After.IsValidIndex(Index) && After[Index].bIsValid && (After[Index].bIsCheckedOut || After[Index].bIsAdded);
				if (bOpened)
				{
					TSharedPtr<FJsonObject> Json = StateToJson(BatchRequested[Index], After[Index]);
					if (SyncedBeforeCheckout.Contains(BatchFiles[Index]))
					{
						Json->SetBoolField(TEXT("synced"), true);
					}
					CheckedOut.Add(MakeShareable(new FJsonValueObject(Json)));
				}
				else
				{
					Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
						BatchRequested[Index],
						CommandError.IsEmpty() ? TEXT("Checkout failed") : CommandError))));
				}
			}
		}
	};

	FinishBatch(ToCheckout, CheckoutRequested, false);
	FinishBatch(ToAdd, AddRequested, true);
	_SourceControlHandler::ExpandAliases(CheckedOut, AliasPaths);
	_SourceControlHandler::ExpandAliases(Skipped, AliasPaths);
	_SourceControlHandler::ExpandAliases(Failed, AliasPaths);

	if (CheckedOut.Num() == 0 && Failed.Num() > 0 && Skipped.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), _SourceControlHandler::FirstArrayError(Failed, TEXT("Checkout failed")));
	}

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetBoolField(TEXT("add_if_new"), bAddIfNew);
	Payload->SetArrayField(TEXT("checked_out"), CheckedOut);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("total"), CheckedOut.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("count"), CheckedOut.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("succeeded"), CheckedOut.Num());
	Payload->SetNumberField(TEXT("skipped_count"), Skipped.Num());
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("partial"), CheckedOut.Num() > 0 && Failed.Num() > 0);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetArrayField(TEXT("reloaded"), Reloaded);
	Payload->SetArrayField(TEXT("unloaded"), Unloaded);
	Payload->SetArrayField(TEXT("reload_skipped"), ReloadSkipped);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleRevert(const TSharedPtr<FJsonObject>& Params) const
{
	FString PathError;
	const TArray<FString> Paths = CollectPaths(Params, PathError);
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PathError);
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	const bool bUnchangedOnly = FUnrealMCPUtils::GetBoolParam(Params, TEXT("unchanged_only"), false);

	TArray<_SourceControlHandler::ResolvedPath> Resolved;
	_SourceControlHandler::ResolveAll(Paths, Resolved);
	FString OutsideError;
	if (_SourceControlHandler::FindOutsideProject(Resolved, OutsideError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OutsideError);
	}

	TArray<FString> QueryFiles;
	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (Item.Error.IsEmpty() && !Item.bIsDirectory && !Item.Filename.IsEmpty())
		{
			QueryFiles.AddUnique(Item.Filename);
		}
	}

	TArray<FSourceControlState> QueriedStates;
	QueriedStates.SetNum(QueryFiles.Num());
	FString QueryError;
	bool bQueried = true;
	for (int32 Start = 0; Start < QueryFiles.Num(); Start += _SourceControlHandler::SyncBatchCount)
	{
		const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, QueryFiles.Num());
		TArray<FString> Batch;
		Batch.Reserve(End - Start);
		for (int32 Index = Start; Index < End; ++Index)
		{
			Batch.Add(QueryFiles[Index]);
		}
		TArray<FSourceControlState> BatchStates;
		FString BatchError;
		if (!_SourceControlHandler::QueryStates(Batch, true, BatchStates, BatchError))
		{
			bQueried = false;
			QueryError = BatchError;
			break;
		}
		for (int32 Index = 0; Index < Batch.Num(); ++Index)
		{
			if (BatchStates.IsValidIndex(Index))
			{
				QueriedStates[Start + Index] = BatchStates[Index];
			}
		}
	}
	TMap<FString, FSourceControlState> StateByFilename;
	if (bQueried)
	{
		for (int32 Index = 0; Index < QueryFiles.Num(); ++Index)
		{
			StateByFilename.Add(QueryFiles[Index], QueriedStates[Index]);
		}
	}

	TArray<FString> ToRevert;
	TArray<FString> ToRevertRequested;
	TArray<FString> PackageLookupPaths;
	TArray<TSharedPtr<FJsonValue>> Reverted;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TMap<FString, FString> PrimaryRequestedByFilename;
	TMap<FString, TArray<FString>> AliasPaths;

	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (!Item.Error.IsEmpty())
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, Item.Error))));
			continue;
		}
		if (Item.bIsDirectory)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Directories are not supported")))));
			continue;
		}
		if (PrimaryRequestedByFilename.Contains(Item.Filename))
		{
			_SourceControlHandler::RememberAlias(Item.Filename, Item.Requested, PrimaryRequestedByFilename, AliasPaths);
			continue;
		}
		PrimaryRequestedByFilename.Add(Item.Filename, Item.Requested);

		const FSourceControlState* State = StateByFilename.Find(Item.Filename);
		if (!bQueried || !State || !State->bIsValid)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
				Item.Requested,
				QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError))));
			continue;
		}

		if (!(State->bIsCheckedOut || State->bIsAdded || State->bCanRevert))
		{
			TSharedPtr<FJsonObject> Json = StateToJson(Item.Requested, *State);
			Json->SetStringField(TEXT("reason"), TEXT("Not checked out or marked for add"));
			Skipped.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}

		if (bUnchangedOnly && State->bIsModified)
		{
			TSharedPtr<FJsonObject> Json = StateToJson(Item.Requested, *State);
			Json->SetStringField(TEXT("reason"), TEXT("Has local modifications"));
			Skipped.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}

		ToRevert.Add(Item.Filename);
		ToRevertRequested.Add(Item.Requested);
		PackageLookupPaths.AddUnique(Item.Requested);
		PackageLookupPaths.AddUnique(Item.Filename);
	}

	// PIE/SIE 中资产包存在存活实例，revert 后 ReloadPackage 无法清掉旧类，
	// 会留下 REINST/DEADPACKAGE 残留，因此资产包一律拒绝；纯非 UE 文件不受此限制
	if (FUnrealMCPUtils::IsPlayActive())
	{
		const bool bHasAssetPackage = ToRevert.ContainsByPredicate([](const FString& InFile)
		{
			return InFile.EndsWith(TEXT(".uasset")) || InFile.EndsWith(TEXT(".umap"));
		});
		if (bHasAssetPackage)
		{
			return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress; stop it before reverting asset packages"));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Reloaded;
	TArray<TSharedPtr<FJsonValue>> Unloaded;
	TArray<TSharedPtr<FJsonValue>> ReloadSkipped;
	TArray<TSharedPtr<FJsonValue>> ClosedEditors;
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("dry_run"), false))
	{
		_SourceControlHandler::ExpandAliases(Skipped, AliasPaths);
		_SourceControlHandler::ExpandAliases(Failed, AliasPaths);

		TArray<UPackage*> LoadedPackages;
		CollectLoadedPackagesForPaths(PackageLookupPaths, LoadedPackages);
		TArray<TSharedPtr<FJsonValue>> WouldRevert;
		TArray<TSharedPtr<FJsonValue>> LoadedRows;
		for (int32 Index = 0; Index < ToRevert.Num(); ++Index)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"), ToRevertRequested[Index]);
			WouldRevert.Add(MakeShareable(new FJsonValueObject(Row)));
		}
		for (const UPackage* Package : LoadedPackages)
		{
			if (!IsValid(Package))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("package"), Package->GetName());
			LoadedRows.Add(MakeShareable(new FJsonValueObject(Row)));
		}

		TSharedPtr<FJsonObject> Payload = ProviderToJson();
		Payload->SetBoolField(TEXT("dry_run"), true);
		Payload->SetBoolField(TEXT("unchanged_only"), bUnchangedOnly);
		Payload->SetArrayField(TEXT("reverted"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetArrayField(TEXT("would_revert"), WouldRevert);
		Payload->SetArrayField(TEXT("skipped"), Skipped);
		Payload->SetArrayField(TEXT("failed"), Failed);
		Payload->SetArrayField(TEXT("loaded_packages"), LoadedRows);
		const int32 Total = WouldRevert.Num() + Skipped.Num() + Failed.Num();
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("count"), Total);
		Payload->SetNumberField(TEXT("succeeded"), 0);
		Payload->SetNumberField(TEXT("skipped_count"), Skipped.Num());
		Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
		Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
		Payload->SetBoolField(TEXT("partial"), false);
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		if (LoadedRows.Num() > 0)
		{
			Payload->SetStringField(
				TEXT("warning"),
				TEXT("These packages are loaded in memory; reverting them on disk does not change the open editor copy. ")
				TEXT("Save or reload them before the next save, or the reverted content is written back."));
		}
		return FUnrealMCPResult::Ok(Payload);
	}

	if (ToRevert.Num() > 0)
	{
		TArray<UPackage*> LoadedPackages;
		CollectLoadedPackagesForPaths(PackageLookupPaths, LoadedPackages);
		for (const FString& ObjectPath : _SourceControlHandler::CloseEditorsForPackages(LoadedPackages))
		{
			TSharedPtr<FJsonObject> Closed = MakeShared<FJsonObject>();
			Closed->SetStringField(TEXT("object_path"), ObjectPath);
			ClosedEditors.Add(MakeShareable(new FJsonValueObject(Closed)));
		}
		PreparePackagesForRevert(LoadedPackages);

		for (int32 Start = 0; Start < ToRevert.Num(); Start += _SourceControlHandler::SyncBatchCount)
		{
			TArray<FString> BatchFiles;
			TArray<FString> BatchRequested;
			const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, ToRevert.Num());
			BatchFiles.Reserve(End - Start);
			BatchRequested.Reserve(End - Start);
			for (int32 Index = Start; Index < End; ++Index)
			{
				BatchFiles.Add(ToRevert[Index]);
				BatchRequested.Add(ToRevertRequested[Index]);
			}

			const bool bOk = bUnchangedOnly
				? USourceControlHelpers::RevertUnchangedFiles(BatchFiles, true)
				: USourceControlHelpers::RevertFiles(BatchFiles, true);
			const FString LastError = USourceControlHelpers::LastErrorMsg().ToString();

			TArray<FSourceControlState> After;
			_SourceControlHandler::ReadCachedStates(BatchFiles, After);
			for (int32 Index = 0; Index < BatchFiles.Num(); ++Index)
			{
				const bool bStillPending = After.IsValidIndex(Index) && After[Index].bIsValid && (After[Index].bIsCheckedOut || After[Index].bIsAdded);
				if (!bStillPending && After.IsValidIndex(Index) && After[Index].bIsValid)
				{
					Reverted.Add(MakeShareable(new FJsonValueObject(StateToJson(BatchRequested[Index], After[Index]))));
				}
				else
				{
					Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
						BatchRequested[Index],
						!bOk && !LastError.IsEmpty() ? LastError : TEXT("Revert failed")))));
				}
			}
		}

		ReloadAndUnloadPackagesAfterRevert(LoadedPackages, Reloaded, Unloaded, ReloadSkipped);
	}

	_SourceControlHandler::ExpandAliases(Reverted, AliasPaths);
	_SourceControlHandler::ExpandAliases(Skipped, AliasPaths);
	_SourceControlHandler::ExpandAliases(Failed, AliasPaths);

	if (Reverted.Num() == 0 && Failed.Num() > 0 && Skipped.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("RevertFailed"), _SourceControlHandler::FirstArrayError(Failed, TEXT("Revert failed")));
	}

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetBoolField(TEXT("unchanged_only"), bUnchangedOnly);
	Payload->SetArrayField(TEXT("reverted"), Reverted);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("total"), Reverted.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("count"), Reverted.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("succeeded"), Reverted.Num());
	Payload->SetNumberField(TEXT("skipped_count"), Skipped.Num());
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("partial"), Reverted.Num() > 0 && Failed.Num() > 0);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetArrayField(TEXT("reloaded"), Reloaded);
	Payload->SetArrayField(TEXT("unloaded"), Unloaded);
	Payload->SetArrayField(TEXT("reload_skipped"), ReloadSkipped);
	Payload->SetArrayField(TEXT("closed_editors"), ClosedEditors);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleSubmit(const TSharedPtr<FJsonObject>& Params) const
{
	FString PathError;
	const TArray<FString> Paths = CollectPaths(Params, PathError);
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PathError);
	}

	FString Description = FUnrealMCPUtils::GetStringParam(Params, TEXT("description"));
	Description.TrimStartAndEndInline();
	if (Description.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("description is required"));
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	if (bSave && FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}

	TArray<_SourceControlHandler::ResolvedPath> Resolved;
	_SourceControlHandler::ResolveAll(Paths, Resolved);
	FString OutsideError;
	if (_SourceControlHandler::FindOutsideProject(Resolved, OutsideError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OutsideError);
	}

	TArray<TSharedPtr<FJsonValue>> Submitted;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TArray<_SourceControlHandler::ResolvedPath> Pending;
	TMap<FString, FString> PrimaryRequestedByFilename;
	TMap<FString, TArray<FString>> AliasPaths;

	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (!Item.Error.IsEmpty())
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, Item.Error))));
			continue;
		}
		if (Item.bIsDirectory)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Directories are not supported")))));
			continue;
		}
		if (PrimaryRequestedByFilename.Contains(Item.Filename))
		{
			_SourceControlHandler::RememberAlias(Item.Filename, Item.Requested, PrimaryRequestedByFilename, AliasPaths);
			continue;
		}
		PrimaryRequestedByFilename.Add(Item.Filename, Item.Requested);

		if (bSave && !Item.PackageName.IsEmpty())
		{
			FString LoadError;
			UObject* Asset = FUnrealMCPUtils::LoadAssetRaw(Item.PackageName, LoadError);
			if (!Asset)
			{
				TSharedPtr<FJsonObject> Row = _SourceControlHandler::MakePathError(
					Item.Requested,
					LoadError.IsEmpty() ? TEXT("Failed to load before submit") : LoadError);
				Row->SetStringField(TEXT("reason"), TEXT("save_failed"));
				Failed.Add(MakeShareable(new FJsonValueObject(Row)));
				continue;
			}
			FString SaveError;
			if (!FUnrealMCPUtils::CheckoutAndSave(Asset, true, SaveError))
			{
				TSharedPtr<FJsonObject> Row = _SourceControlHandler::MakePathError(
					Item.Requested,
					SaveError.IsEmpty() ? TEXT("Failed to save before submit") : SaveError);
				Row->SetStringField(TEXT("reason"), TEXT("save_failed"));
				Failed.Add(MakeShareable(new FJsonValueObject(Row)));
				continue;
			}
		}
		Pending.Add(Item);
	}

	TArray<FString> QueryFiles;
	for (const _SourceControlHandler::ResolvedPath& Item : Pending)
	{
		QueryFiles.AddUnique(Item.Filename);
	}

	TArray<FSourceControlState> QueriedStates;
	FString QueryError;
	const bool bQueried = _SourceControlHandler::QueryStates(QueryFiles, false, QueriedStates, QueryError);
	TMap<FString, FSourceControlState> StateByFilename;
	if (bQueried)
	{
		for (int32 Index = 0; Index < QueryFiles.Num(); ++Index)
		{
			StateByFilename.Add(QueryFiles[Index], QueriedStates[Index]);
		}
	}

	TArray<FString> ToSubmit;
	TArray<FString> ToSubmitRequested;
	for (const _SourceControlHandler::ResolvedPath& Item : Pending)
	{
		const FSourceControlState* State = StateByFilename.Find(Item.Filename);
		if (!bQueried || !State || !State->bIsValid)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
				Item.Requested,
				QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError))));
			continue;
		}

		if (!(State->bCanCheckIn || State->bIsCheckedOut || State->bIsAdded))
		{
			TSharedPtr<FJsonObject> Json = StateToJson(Item.Requested, *State);
			Json->SetStringField(TEXT("reason"), TEXT("Not checked out, added, or ready to submit"));
			Skipped.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}

		ToSubmit.Add(Item.Filename);
		ToSubmitRequested.Add(Item.Requested);
	}

	FString SuccessMessage;
	int32 SubmittedChangelist = 0;
	if (ToSubmit.Num() > 0)
	{
		const TSharedRef<FCheckIn, ESPMode::ThreadSafe> CheckInOp = ISourceControlOperation::Create<FCheckIn>();
		CheckInOp->SetDescription(FText::FromString(Description));
		const FString CommandError = _SourceControlHandler::ExecuteOnFiles(CheckInOp, ToSubmit);
		SuccessMessage = CheckInOp->GetSuccessMessage().ToString();
		const bool bOk = CommandError.IsEmpty();
		if (bOk)
		{
			SubmittedChangelist = _SourceControlHandler::ParseChangelistNumber(SuccessMessage);
		}

		TArray<FSourceControlState> After;
		_SourceControlHandler::ReadCachedStates(ToSubmit, After);
		for (int32 Index = 0; Index < ToSubmit.Num(); ++Index)
		{
			if (bOk)
			{
				FSourceControlState State = After.IsValidIndex(Index) ? After[Index] : FSourceControlState();
				if (!State.bIsValid)
				{
					State.bIsValid = true;
					State.Filename = ToSubmit[Index];
				}
				TSharedPtr<FJsonObject> Json = StateToJson(ToSubmitRequested[Index], State);
				Json->SetStringField(TEXT("filename"), ToSubmit[Index]);
				Submitted.Add(MakeShareable(new FJsonValueObject(Json)));
			}
			else
			{
				Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
					ToSubmitRequested[Index],
					CommandError.IsEmpty() ? TEXT("Submit failed") : CommandError))));
			}
		}
	}

	if (Submitted.Num() == 0 && Failed.Num() > 0 && Skipped.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("SubmitFailed"), _SourceControlHandler::FirstArrayError(Failed, TEXT("Submit failed")));
	}

	if (Submitted.Num() == 0 && Failed.Num() == 0 && Skipped.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("SubmitFailed"), TEXT("None of the specified assets are ready to submit"));
	}

	_SourceControlHandler::ExpandAliases(Submitted, AliasPaths);
	_SourceControlHandler::ExpandAliases(Skipped, AliasPaths);
	_SourceControlHandler::ExpandAliases(Failed, AliasPaths);

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetStringField(TEXT("description"), Description);
	Payload->SetStringField(TEXT("success_message"), SuccessMessage);
	Payload->SetNumberField(TEXT("changelist"), SubmittedChangelist);
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), bSave);
	Payload->SetArrayField(TEXT("submitted"), Submitted);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("total"), Submitted.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("count"), Submitted.Num() + Skipped.Num() + Failed.Num());
	Payload->SetNumberField(TEXT("succeeded"), Submitted.Num());
	Payload->SetNumberField(TEXT("skipped_count"), Skipped.Num());
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("partial"), Submitted.Num() > 0 && Failed.Num() > 0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleSync(const TSharedPtr<FJsonObject>& Params) const
{
	if (FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	FString PathError;
	const TArray<FString> Paths = CollectPaths(Params, PathError);
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PathError);
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	const int32 Changelist = FUnrealMCPUtils::GetIntParam(Params, TEXT("changelist"), 0);
	if (Changelist < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("changelist must be 0 for head, or a positive changelist number"));
	}
	const bool bSyncDependencies = FUnrealMCPUtils::GetBoolParam(Params, TEXT("sync_dependencies"), false);
	const double DependencyStartSeconds = FPlatformTime::Seconds();
	double MaxDependencySeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 30.0, MaxDependencySeconds, ParamReadError0))
	{
		return ParamReadError0;
	}

	TArray<_SourceControlHandler::ResolvedPath> Resolved;
	_SourceControlHandler::ResolveAll(Paths, Resolved);
	FString OutsideError;
	if (_SourceControlHandler::FindOutsideProject(Resolved, OutsideError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OutsideError);
	}

	TArray<FString> QueryFiles;
	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (Item.Error.IsEmpty() && !Item.bIsDirectory && !Item.Filename.IsEmpty())
		{
			QueryFiles.AddUnique(Item.Filename);
		}
	}

	TArray<FSourceControlState> QueriedStates;
	QueriedStates.SetNum(QueryFiles.Num());
	FString QueryError;
	bool bQueried = true;
	for (int32 Start = 0; Start < QueryFiles.Num(); Start += _SourceControlHandler::SyncBatchCount)
	{
		const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, QueryFiles.Num());
		TArray<FString> Batch;
		Batch.Reserve(End - Start);
		for (int32 Index = Start; Index < End; ++Index)
		{
			Batch.Add(QueryFiles[Index]);
		}
		TArray<FSourceControlState> BatchStates;
		FString BatchError;
		if (!_SourceControlHandler::QueryStates(Batch, true, BatchStates, BatchError))
		{
			bQueried = false;
			QueryError = BatchError;
			break;
		}
		for (int32 Index = 0; Index < Batch.Num(); ++Index)
		{
			if (BatchStates.IsValidIndex(Index))
			{
				QueriedStates[Start + Index] = BatchStates[Index];
			}
		}
	}
	TMap<FString, FSourceControlState> StateByFilename;
	if (bQueried)
	{
		for (int32 Index = 0; Index < QueryFiles.Num(); ++Index)
		{
			StateByFilename.Add(QueryFiles[Index], QueriedStates[Index]);
		}
	}

	TArray<FString> ToSync;
	TArray<FString> ToSyncRequested;
	TArray<FString> PackageLookupPaths;
	TSet<FString> DependencyRoots;
	TArray<TSharedPtr<FJsonValue>> Updated;
	TArray<TSharedPtr<FJsonValue>> Unchanged;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TMap<FString, FString> PrimaryRequestedByFilename;
	TMap<FString, TArray<FString>> AliasPaths;

	for (const _SourceControlHandler::ResolvedPath& Item : Resolved)
	{
		if (!Item.Error.IsEmpty())
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, Item.Error))));
			continue;
		}
		if (Item.bIsDirectory)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Directories are not supported")))));
			continue;
		}
		if (PrimaryRequestedByFilename.Contains(Item.Filename))
		{
			_SourceControlHandler::RememberAlias(Item.Filename, Item.Requested, PrimaryRequestedByFilename, AliasPaths);
			continue;
		}
		PrimaryRequestedByFilename.Add(Item.Filename, Item.Requested);

		const FSourceControlState* FoundState = StateByFilename.Find(Item.Filename);
		if (!bQueried || !FoundState || !FoundState->bIsValid)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
				Item.Requested,
				QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError))));
			continue;
		}
		const FSourceControlState& State = *FoundState;

		if (State.bIsAdded || State.bIsCheckedOut || State.bIsModified)
		{
			TSharedPtr<FJsonObject> Json = StateToJson(Item.Requested, State);
			const TCHAR* Reason = TEXT("Has local modifications");
			if (State.bIsAdded)
			{
				Reason = TEXT("Marked for add");
			}
			else if (State.bIsCheckedOut)
			{
				Reason = TEXT("Checked out locally");
			}
			Json->SetStringField(TEXT("reason"), Reason);
			Skipped.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}

		if (State.bIsUnknown || !State.bIsSourceControlled)
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(
				Item.Requested,
				State.bIsUnknown ? TEXT("Source control state is unknown") : TEXT("File is not under source control")))));
			continue;
		}

		if (!Item.PackageName.IsEmpty())
		{
			DependencyRoots.Add(Item.PackageName);
		}

		if (Changelist == 0 && State.bIsCurrent)
		{
			Unchanged.Add(MakeShareable(new FJsonValueObject(StateToJson(Item.Requested, State))));
			continue;
		}

		if (Item.Filename.IsEmpty())
		{
			Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Could not resolve path to a source control filename")))));
			continue;
		}

		ToSync.Add(Item.Filename);
		ToSyncRequested.Add(Item.Requested);
		PackageLookupPaths.AddUnique(Item.Requested);
		PackageLookupPaths.AddUnique(Item.Filename);
	}

	_SourceControlHandler::DependencyPlan DependencyPlanValue;
	if (bSyncDependencies)
	{
		_SourceControlHandler::PlanDependencies(
			DependencyRoots,
			Changelist,
			DependencyPlanValue,
			DependencyStartSeconds + MaxDependencySeconds);
		for (int32 Index = 0; Index < DependencyPlanValue.Filenames.Num(); ++Index)
		{
			PackageLookupPaths.AddUnique(DependencyPlanValue.PackageNames[Index]);
			PackageLookupPaths.AddUnique(DependencyPlanValue.Filenames[Index]);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Reloaded;
	TArray<TSharedPtr<FJsonValue>> Unloaded;
	TArray<TSharedPtr<FJsonValue>> ReloadSkipped;
	TArray<TSharedPtr<FJsonValue>> Dependencies = DependencyPlanValue.Skipped;
	const bool bWillSync = ToSync.Num() > 0 || DependencyPlanValue.Filenames.Num() > 0;
	if (bWillSync)
	{
		TArray<UPackage*> LoadedPackages;
		CollectLoadedPackagesForPaths(PackageLookupPaths, LoadedPackages);
		PreparePackagesForRevert(LoadedPackages);

		FString SyncError;
		TArray<FString> SyncFileErrors;
		if (ToSync.Num() > 0)
		{
			SyncError = _SourceControlHandler::SyncFiles(ToSync, Changelist, _SourceControlHandler::SyncBatchCount, &SyncFileErrors);
		}
		FString DependencyError;
		TArray<FString> DependencyFileErrors;
		if (DependencyPlanValue.Filenames.Num() > 0)
		{
			DependencyError = _SourceControlHandler::SyncFiles(DependencyPlanValue.Filenames, Changelist, _SourceControlHandler::SyncBatchCount, &DependencyFileErrors);
		}

		TArray<FSourceControlState> After;
		FString AfterError;
		if (Changelist == 0)
		{
			_SourceControlHandler::QueryStates(ToSync, false, After, AfterError);
		}
		else
		{
			_SourceControlHandler::ReadCachedStates(ToSync, After);
		}
		for (int32 Index = 0; Index < ToSync.Num(); ++Index)
		{
			const FString& FileError = SyncFileErrors.IsValidIndex(Index) ? SyncFileErrors[Index] : SyncError;
			const bool bAtHead = After.IsValidIndex(Index) && After[Index].bIsValid && After[Index].bIsSourceControlled && After[Index].bIsCurrent;
			if ((Changelist > 0 && FileError.IsEmpty()) || (Changelist == 0 && bAtHead))
			{
				FSourceControlState Reported = After.IsValidIndex(Index) ? After[Index] : FSourceControlState();
				if (!Reported.bIsValid)
				{
					Reported.bIsValid = true;
					Reported.Filename = ToSync[Index];
				}
				Updated.Add(MakeShareable(new FJsonValueObject(StateToJson(ToSyncRequested[Index], Reported))));
			}
			else
			{
				FString Message = FileError;
				if (Message.IsEmpty())
				{
					Message = TEXT("File is not at head after sync");
				}
				Failed.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(ToSyncRequested[Index], Message))));
			}
		}

		if (DependencyPlanValue.Filenames.Num() > 0)
		{
			TArray<FSourceControlState> DependencyStates;
			FString DependencyStateError;
			if (Changelist == 0)
			{
				_SourceControlHandler::QueryStates(DependencyPlanValue.Filenames, false, DependencyStates, DependencyStateError);
			}
			else
			{
				_SourceControlHandler::ReadCachedStates(DependencyPlanValue.Filenames, DependencyStates);
			}
			for (int32 Index = 0; Index < DependencyPlanValue.Filenames.Num(); ++Index)
			{
				const FString FileError = DependencyFileErrors.IsValidIndex(Index) ? DependencyFileErrors[Index] : DependencyError;
				const bool bAtHead = DependencyStates.IsValidIndex(Index) && DependencyStates[Index].bIsValid && DependencyStates[Index].bIsCurrent;
				const bool bUpdated = (Changelist > 0 && FileError.IsEmpty()) || (Changelist == 0 && bAtHead);
				FSourceControlState Reported = DependencyStates.IsValidIndex(Index) ? DependencyStates[Index] : FSourceControlState();
				if (!Reported.bIsValid)
				{
					Reported.bIsValid = true;
					Reported.Filename = DependencyPlanValue.Filenames[Index];
				}
				TSharedPtr<FJsonObject> Json = StateToJson(DependencyPlanValue.PackageNames[Index], Reported);
				Json->SetBoolField(TEXT("updated"), bUpdated);
				if (!bUpdated)
				{
					Json->SetStringField(TEXT("error"), FileError.IsEmpty() ? TEXT("Sync failed") : FileError);
				}
				Dependencies.Add(MakeShareable(new FJsonValueObject(Json)));
			}
		}

		ReloadAndUnloadPackagesAfterRevert(LoadedPackages, Reloaded, Unloaded, ReloadSkipped);
	}

	if (Updated.Num() == 0 && Unchanged.Num() == 0 && Failed.Num() > 0 && Skipped.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("SyncFailed"), _SourceControlHandler::FirstArrayError(Failed, TEXT("Sync failed")));
	}

	_SourceControlHandler::ExpandAliases(Updated, AliasPaths);
	_SourceControlHandler::ExpandAliases(Unchanged, AliasPaths);
	_SourceControlHandler::ExpandAliases(Skipped, AliasPaths);
	_SourceControlHandler::ExpandAliases(Failed, AliasPaths);

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetNumberField(TEXT("changelist"), Changelist);
	Payload->SetBoolField(TEXT("sync_dependencies"), bSyncDependencies);
	Payload->SetBoolField(TEXT("dependencies_truncated"), DependencyPlanValue.bTruncated);
	Payload->SetNumberField(TEXT("scanned_packages"), DependencyPlanValue.ScannedPackages);
	Payload->SetBoolField(TEXT("total_exact"), !DependencyPlanValue.bTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), DependencyPlanValue.StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"),
		bSyncDependencies ? (FPlatformTime::Seconds() - DependencyStartSeconds) * 1000.0 : 0.0);
	Payload->SetArrayField(TEXT("updated"), Updated);
	Payload->SetArrayField(TEXT("unchanged"), Unchanged);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetArrayField(TEXT("dependencies"), Dependencies);
	Payload->SetArrayField(TEXT("reloaded"), Reloaded);
	Payload->SetArrayField(TEXT("unloaded"), Unloaded);
	Payload->SetArrayField(TEXT("reload_skipped"), ReloadSkipped);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("updated"), Updated);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("unchanged"), Unchanged);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("skipped"), Skipped);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("failed"), Failed);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("reloaded"), Reloaded);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("unloaded"), Unloaded);
	_SourceControlHandler::AddArrayCounts(Payload, TEXT("reload_skipped"), ReloadSkipped);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleSyncDirectory(const TSharedPtr<FJsonObject>& Params) const
{
	if (FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	Path.TrimStartAndEndInline();
	Path.RemoveFromEnd(TEXT("/"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}
	if (!Path.StartsWith(TEXT("/Game")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path must be a /Game directory"));
	}

	FString Directory;
	if (!FPackageName::TryConvertLongPackageNameToFilename(Path / TEXT(""), Directory) || !FPaths::DirectoryExists(Directory))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is not an existing /Game directory"));
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	const int32 Changelist = FUnrealMCPUtils::GetIntParam(Params, TEXT("changelist"), 0);
	if (Changelist < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("changelist must be 0 for head, or a positive changelist number"));
	}
	const bool bSyncDependencies = FUnrealMCPUtils::GetBoolParam(Params, TEXT("sync_dependencies"), false);
	const double DependencyStartSeconds = FPlatformTime::Seconds();
	double MaxDependencySeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 30.0, MaxDependencySeconds, ParamReadError0))
	{
		return ParamReadError0;
	}

	TSet<FString> DirectoryPackages;
	_SourceControlHandler::CollectPackageNamesUnderDirectory(Path, DirectoryPackages);
	int32 MaxPackages = 5000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_packages"), 5000, 1, 50000, MaxPackages, ParamReadError1))
	{
		return ParamReadError1;
	}
	bool bDirectoryTruncated = false;
	if (DirectoryPackages.Num() > MaxPackages)
	{
		TArray<FString> Sorted = DirectoryPackages.Array();
		Sorted.Sort();
		DirectoryPackages.Reset();
		for (int32 Index = 0; Index < MaxPackages; ++Index)
		{
			DirectoryPackages.Add(Sorted[Index]);
		}
		bDirectoryTruncated = true;
	}
	const int32 ScannedPackages = DirectoryPackages.Num();
	TArray<FString> PackageNames;
	TArray<FString> PackageFilenames;
	PackageNames.Reserve(DirectoryPackages.Num());
	PackageFilenames.Reserve(DirectoryPackages.Num());
	for (const FString& PackageName : DirectoryPackages)
	{
		FString Filename;
		if (!FPackageName::DoesPackageExist(PackageName, nullptr, &Filename))
		{
			continue;
		}
		Filename = FPaths::ConvertRelativePathToFull(Filename);
		FPaths::NormalizeFilename(Filename);
		PackageNames.Add(PackageName);
		PackageFilenames.Add(Filename);
	}

	TArray<FSourceControlState> BeforeStates;
	BeforeStates.SetNum(PackageFilenames.Num());
	for (int32 Start = 0; Start < PackageFilenames.Num(); Start += _SourceControlHandler::SyncBatchCount)
	{
		TArray<FString> Batch;
		const int32 End = FMath::Min(Start + _SourceControlHandler::SyncBatchCount, PackageFilenames.Num());
		for (int32 Index = Start; Index < End; ++Index)
		{
			Batch.Add(PackageFilenames[Index]);
		}
		TArray<FSourceControlState> BatchStates;
		FString BatchError;
		_SourceControlHandler::QueryStates(Batch, true, BatchStates, BatchError);
		for (int32 Offset = 0; Offset < Batch.Num(); ++Offset)
		{
			if (BatchStates.IsValidIndex(Offset))
			{
				BeforeStates[Start + Offset] = BatchStates[Offset];
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> DirectorySkipped;
	TArray<TSharedPtr<FJsonValue>> DirectoryUnchanged;
	for (int32 Index = 0; Index < PackageFilenames.Num(); ++Index)
	{
		const FSourceControlState& State = BeforeStates[Index];
		if (!State.bIsValid || !State.bIsSourceControlled)
		{
			continue;
		}
		const FString SkipReason = _SourceControlHandler::DependencySkipReason(State);
		if (!SkipReason.IsEmpty())
		{
			TSharedPtr<FJsonObject> Json = StateToJson(PackageNames[Index], State);
			Json->SetStringField(TEXT("reason"), SkipReason);
			DirectorySkipped.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}
		if (Changelist == 0 && State.bIsCurrent)
		{
			DirectoryUnchanged.Add(MakeShareable(new FJsonValueObject(StateToJson(PackageNames[Index], State))));
		}
	}

	TArray<UPackage*> LoadedPackages;
	for (const FString& PackageName : DirectoryPackages)
	{
		if (UPackage* Package = FindPackage(nullptr, *PackageName))
		{
			LoadedPackages.AddUnique(Package);
		}
	}

	_SourceControlHandler::DependencyPlan DependencyPlanValue;
	if (bSyncDependencies)
	{
		_SourceControlHandler::PlanDependencies(
			DirectoryPackages,
			Changelist,
			DependencyPlanValue,
			DependencyStartSeconds + MaxDependencySeconds);
		for (const FString& PackageName : DependencyPlanValue.PackageNames)
		{
			if (UPackage* Package = FindPackage(nullptr, *PackageName))
			{
				LoadedPackages.AddUnique(Package);
			}
		}
	}

	PreparePackagesForRevert(LoadedPackages);

	FString SyncDirectory = Directory;
	FPaths::NormalizeFilename(SyncDirectory);
	if (!SyncDirectory.EndsWith(TEXT("/")))
	{
		SyncDirectory += TEXT("/");
	}

	TArray<FString> DirectoryFiles;
	DirectoryFiles.Add(SyncDirectory);
	const FDateTime Started = FDateTime::Now();
	const FString SyncError = _SourceControlHandler::SyncFiles(DirectoryFiles, Changelist, 1);
	FString DependencyError;
	if (DependencyPlanValue.Filenames.Num() > 0)
	{
		DependencyError = _SourceControlHandler::SyncFiles(DependencyPlanValue.Filenames, Changelist, _SourceControlHandler::SyncBatchCount);
	}
	const bool bSynced = SyncError.IsEmpty();

	TSet<FString> UpdatedFilenames;
	TArray<TSharedPtr<FJsonValue>> DirectoryUpdated;
	ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
	const TArray<FSourceControlStateRef> UpdatedStates = Provider.GetCachedStateByPredicate([&](const FSourceControlStateRef& State)
	{
		if (State->GetTimeStamp() < Started)
		{
			return false;
		}
		FString Normalized = State->GetFilename();
		FPaths::NormalizeFilename(Normalized);
		return Normalized.StartsWith(SyncDirectory);
	});
	for (const FSourceControlStateRef& State : UpdatedStates)
	{
		FSourceControlState Copied;
		_SourceControlHandler::CopyState(State.Get(), Copied);
		FString PackageName;
		FPackageName::TryConvertFilenameToLongPackageName(Copied.Filename, PackageName);
		TSharedPtr<FJsonObject> Json = StateToJson(PackageName.IsEmpty() ? Copied.Filename : PackageName, Copied);
		DirectoryUpdated.Add(MakeShareable(new FJsonValueObject(Json)));
		FString Normalized = Copied.Filename;
		FPaths::NormalizeFilename(Normalized);
		UpdatedFilenames.Add(Normalized);
	}

	TArray<TSharedPtr<FJsonValue>> DirectoryUnchangedKept;
	for (const TSharedPtr<FJsonValue>& Item : DirectoryUnchanged)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Item.IsValid() || !Item->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			continue;
		}
		FString Normalized = (*Object)->GetStringField(TEXT("filename"));
		FPaths::NormalizeFilename(Normalized);
		if (!UpdatedFilenames.Contains(Normalized))
		{
			DirectoryUnchangedKept.Add(Item);
		}
	}
	DirectoryUnchanged = MoveTemp(DirectoryUnchangedKept);

	TArray<TSharedPtr<FJsonValue>> Dependencies = DependencyPlanValue.Skipped;
	if (DependencyPlanValue.Filenames.Num() > 0)
	{
		TArray<FSourceControlState> DependencyStates;
		FString DependencyStateError;
		if (Changelist == 0)
		{
			_SourceControlHandler::QueryStates(DependencyPlanValue.Filenames, false, DependencyStates, DependencyStateError);
		}
		else
		{
			_SourceControlHandler::ReadCachedStates(DependencyPlanValue.Filenames, DependencyStates);
		}
		for (int32 Index = 0; Index < DependencyPlanValue.Filenames.Num(); ++Index)
		{
			const bool bAtHead = DependencyStates.IsValidIndex(Index) && DependencyStates[Index].bIsValid && DependencyStates[Index].bIsCurrent;
			const bool bUpdated = (Changelist > 0 && DependencyError.IsEmpty()) || (Changelist == 0 && bAtHead);
			FSourceControlState Reported = DependencyStates.IsValidIndex(Index) ? DependencyStates[Index] : FSourceControlState();
			if (!Reported.bIsValid)
			{
				Reported.bIsValid = true;
				Reported.Filename = DependencyPlanValue.Filenames[Index];
			}
			TSharedPtr<FJsonObject> Json = StateToJson(DependencyPlanValue.PackageNames[Index], Reported);
			Json->SetBoolField(TEXT("updated"), bUpdated);
			if (!bUpdated)
			{
				Json->SetStringField(TEXT("error"), DependencyError.IsEmpty() ? TEXT("Sync failed") : DependencyError);
			}
			Dependencies.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Reloaded;
	TArray<TSharedPtr<FJsonValue>> Unloaded;
	TArray<TSharedPtr<FJsonValue>> ReloadSkipped;
	ReloadAndUnloadPackagesAfterRevert(LoadedPackages, Reloaded, Unloaded, ReloadSkipped);

	TSharedPtr<FJsonObject> DirectoryPayload = ProviderToJson();
	DirectoryPayload->SetStringField(TEXT("path"), Path);
	DirectoryPayload->SetStringField(TEXT("directory"), SyncDirectory);
	DirectoryPayload->SetNumberField(TEXT("changelist"), Changelist);
	DirectoryPayload->SetBoolField(TEXT("sync_dependencies"), bSyncDependencies);
	DirectoryPayload->SetNumberField(TEXT("scanned_packages"), ScannedPackages);
	DirectoryPayload->SetNumberField(TEXT("max_packages"), MaxPackages);
	DirectoryPayload->SetBoolField(TEXT("directory_truncated"), bDirectoryTruncated);
	DirectoryPayload->SetBoolField(TEXT("total_exact"), !bDirectoryTruncated);
	DirectoryPayload->SetBoolField(TEXT("dependencies_truncated"), DependencyPlanValue.bTruncated);
	DirectoryPayload->SetNumberField(
		TEXT("dependencies_scanned_packages"), DependencyPlanValue.ScannedPackages);
	DirectoryPayload->SetBoolField(
		TEXT("dependencies_total_exact"), !DependencyPlanValue.bTruncated);
	DirectoryPayload->SetStringField(TEXT("stopped_reason"), DependencyPlanValue.StoppedReason);
	DirectoryPayload->SetNumberField(
		TEXT("elapsed_ms"),
		bSyncDependencies ? (FPlatformTime::Seconds() - DependencyStartSeconds) * 1000.0 : 0.0);
	DirectoryPayload->SetBoolField(TEXT("synced"), bSynced);
	DirectoryPayload->SetStringField(TEXT("error"), bSynced ? TEXT("") : (SyncError.IsEmpty() ? TEXT("Sync failed") : SyncError));
	DirectoryPayload->SetArrayField(TEXT("updated"), DirectoryUpdated);
	DirectoryPayload->SetArrayField(TEXT("unchanged"), DirectoryUnchanged);
	DirectoryPayload->SetArrayField(TEXT("skipped"), DirectorySkipped);
	DirectoryPayload->SetArrayField(TEXT("dependencies"), Dependencies);
	DirectoryPayload->SetArrayField(TEXT("reloaded"), Reloaded);
	DirectoryPayload->SetArrayField(TEXT("unloaded"), Unloaded);
	DirectoryPayload->SetArrayField(TEXT("reload_skipped"), ReloadSkipped);
	_SourceControlHandler::AddArrayCounts(DirectoryPayload, TEXT("updated"), DirectoryUpdated);
	_SourceControlHandler::AddArrayCounts(
		DirectoryPayload, TEXT("unchanged"), DirectoryUnchanged);
	_SourceControlHandler::AddArrayCounts(DirectoryPayload, TEXT("skipped"), DirectorySkipped);
	_SourceControlHandler::AddArrayCounts(DirectoryPayload, TEXT("reloaded"), Reloaded);
	_SourceControlHandler::AddArrayCounts(DirectoryPayload, TEXT("unloaded"), Unloaded);
	_SourceControlHandler::AddArrayCounts(
		DirectoryPayload, TEXT("reload_skipped"), ReloadSkipped);
	return FUnrealMCPResult::Ok(DirectoryPayload);
}
