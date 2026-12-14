FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleSetKeysMany(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("keys"), ItemValues) || !ItemValues || ItemValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys must be a non-empty array"));
	}
	if (ItemValues->Num() > _BlackboardHandler::MaxSetKeys)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("keys accepts at most %d entries"), _BlackboardHandler::MaxSetKeys));
	}

	TArray<_BlackboardHandler::FBlackboardHandlerPreparedSetKey> Prepared;
	Prepared.Reserve(ItemValues->Num());
	TSet<FName> TargetNames;
	int32 PreValid = 0;
	for (int32 ItemIndex = 0; ItemIndex < ItemValues->Num(); ++ItemIndex)
	{
		_BlackboardHandler::FBlackboardHandlerPreparedSetKey Entry;
		const TSharedPtr<FJsonObject> Item =
			(*ItemValues)[ItemIndex].IsValid() ? (*ItemValues)[ItemIndex]->AsObject() : nullptr;
		if (!Item.IsValid())
		{
			Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each key must be an object"));
			Prepared.Add(Entry);
			continue;
		}
		Entry.Spec.Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name")).TrimStartAndEnd();
		Entry.Result = _BlackboardHandler::ValidateKeyFields(
			Item, TEXT("item"), _BlackboardHandler::SetKeyFields(), ItemIndex);
		if (!Entry.Result.bOk)
		{
			Prepared.Add(Entry);
			continue;
		}

		const FString Name = Entry.Spec.Name;
		Entry.Spec.Name = Name;
		const FBlackboard::FKey KeyID = Data->GetKeyID(FName(*Name));
		if (Name.IsEmpty())
		{
			Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
		}
		else if (KeyID == FBlackboard::InvalidKey)
		{
			Entry.Result = FUnrealMCPResult::Error(
				TEXT("KeyNotFound"),
				FString::Printf(TEXT("Key '%s' not found"), *Name),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("key"), Name, FUnrealMCPUtils::SuggestNameMatches(_BlackboardHandler::KeyNames(Data), Name)));
		}
		else if (KeyID < Data->GetFirstKeyID())
		{
			Entry.Result = FUnrealMCPResult::Error(
				TEXT("InheritedKey"),
				FString::Printf(TEXT("Key '%s' is inherited from the parent blackboard and cannot be edited"), *Name));
		}
		else
		{
			Entry.KeyID = KeyID;
			const FBlackboardEntry* Existing = Data->GetKey(KeyID);
			Entry.NewName = Item->HasField(TEXT("new_name"))
				? FUnrealMCPUtils::GetStringParam(Item, TEXT("new_name")).TrimStartAndEnd()
				: FString();
			Entry.bRename = !Entry.NewName.IsEmpty() && Entry.NewName != Name;
			const FString TargetNameText = Entry.bRename ? Entry.NewName : Name;
			const FName TargetName(*TargetNameText);
			if (TargetNames.Contains(TargetName))
			{
				Entry.Result = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("Key target '%s' appears more than once in keys"), *TargetNameText));
			}
			else if (Entry.bRename && Data->GetKeyID(FName(*Entry.NewName)) != FBlackboard::InvalidKey)
			{
				Entry.Result = FUnrealMCPResult::Error(
					TEXT("KeyExists"),
					FString::Printf(TEXT("Key '%s' already exists"), *Entry.NewName));
			}
			else
			{
				TargetNames.Add(TargetName);
				Entry.Spec.Name = Entry.bRename ? Entry.NewName : Name;
				Entry.Spec.KeyType = FUnrealMCPUtils::GetStringParam(Item, TEXT("key_type")).TrimStartAndEnd();
				Entry.bTypeChange = !Entry.Spec.KeyType.IsEmpty();
				Entry.TargetClass = Existing && Existing->KeyType ? Existing->KeyType->GetClass() : nullptr;
				if (Entry.bTypeChange)
				{
					FString ResolveError;
					Entry.TargetClass = FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(Entry.Spec.KeyType, ResolveError);
					if (!Entry.TargetClass)
					{
						Entry.Result = _BlackboardHandler::UnknownKeyType(Entry.Spec.KeyType, ResolveError);
					}
				}
				if (Entry.Result.bOk)
				{
					if (!Entry.bTypeChange && Entry.TargetClass)
					{
						Entry.Spec.KeyType = Entry.TargetClass->GetName();
					}
					Entry.Spec.BaseClass = FUnrealMCPUtils::GetStringParam(Item, TEXT("base_class")).TrimStartAndEnd();
					Entry.Spec.EnumName = FUnrealMCPUtils::GetStringParam(Item, TEXT("enum_name")).TrimStartAndEnd();
					Entry.Spec.EnumAsset = FUnrealMCPUtils::GetStringParam(Item, TEXT("enum_asset")).TrimStartAndEnd();
					Entry.bParamsProvided = !Entry.Spec.BaseClass.IsEmpty()
						|| !Entry.Spec.EnumName.IsEmpty()
						|| !Entry.Spec.EnumAsset.IsEmpty();
					if (Entry.bParamsProvided)
					{
						FString ParamsError;
						if (!_BlackboardHandler::ValidateKeyTypeParams(Entry.TargetClass, Entry.Spec, ParamsError))
						{
							Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamsError);
						}
					}
				}
				if (Entry.Result.bOk && Entry.bTypeChange)
				{
					Entry.Result = _BlackboardHandler::CreateKeyType(Data, Entry.Spec, Entry.NewKeyType);
				}
				if (Entry.Result.bOk)
				{
					Entry.bHasDescription = Item->HasField(TEXT("description"));
					Entry.bHasCategory = Item->HasField(TEXT("category"));
					Entry.bHasInstanceSynced = Item->HasField(TEXT("instance_synced"));
					Entry.Spec.Description = FUnrealMCPUtils::GetStringParam(Item, TEXT("description"));
					Entry.Spec.Category = FUnrealMCPUtils::GetStringParam(Item, TEXT("category"));
					Entry.Spec.bInstanceSynced =
						FUnrealMCPUtils::GetBoolParam(Item, TEXT("instance_synced"), false);
				}
			}
		}
		if (Entry.Result.bOk)
		{
			++PreValid;
		}
		Prepared.Add(Entry);
	}

	if (PreValid > 0 && !FUnrealMCPUtils::CheckoutForEdit(Data, Error))
	{
		_BlackboardHandler::DiscardSetKeys(Prepared);
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (PreValid > 0)
	{
		Data->Modify();
	}

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Succeeded = 0;
	int32 Failed = 0;
	for (int32 ItemIndex = 0; ItemIndex < Prepared.Num(); ++ItemIndex)
	{
		_BlackboardHandler::FBlackboardHandlerPreparedSetKey& Entry = Prepared[ItemIndex];
		const FString InputName = Entry.Spec.Name;
		if (!Entry.Result.bOk)
		{
			++Failed;
			Results.Add(_BlackboardHandler::MakeErrorRow(ItemIndex, InputName, Entry.Result));
			continue;
		}

		FBlackboardEntry& BlackboardEntry =
			Data->Keys[static_cast<int32>(Entry.KeyID) - static_cast<int32>(Data->GetFirstKeyID())];
		FUnrealMCPResult ApplyResult = FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
		if (Entry.bTypeChange)
		{
			BlackboardEntry.KeyType = Entry.NewKeyType;
			Entry.NewKeyType = nullptr;
		}
		else if (Entry.bParamsProvided)
		{
			FString ParamsError;
			if (!_BlackboardHandler::ApplyKeyTypeParams(BlackboardEntry.KeyType, Entry.Spec, ParamsError))
			{
				ApplyResult = FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamsError);
			}
		}
		if (ApplyResult.bOk && Entry.bRename)
		{
			BlackboardEntry.EntryName = FName(*Entry.NewName);
		}
		if (ApplyResult.bOk && Entry.bHasDescription)
		{
#if WITH_EDITORONLY_DATA
			BlackboardEntry.EntryDescription = Entry.Spec.Description;
#endif
		}
		if (ApplyResult.bOk && Entry.bHasCategory)
		{
#if WITH_EDITORONLY_DATA
			BlackboardEntry.EntryCategory =
				Entry.Spec.Category.IsEmpty() ? NAME_None : FName(*Entry.Spec.Category);
#endif
		}
		if (ApplyResult.bOk && Entry.bHasInstanceSynced)
		{
			BlackboardEntry.bInstanceSynced = Entry.Spec.bInstanceSynced ? 1 : 0;
		}
		if (!ApplyResult.bOk)
		{
			++Failed;
			Results.Add(_BlackboardHandler::MakeErrorRow(ItemIndex, InputName, ApplyResult));
			continue;
		}

		++Succeeded;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), ItemIndex);
		Row->SetBoolField(TEXT("ok"), true);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("name"), InputName);
		Row->SetObjectField(TEXT("input"), Input);
		Row->SetObjectField(TEXT("key"), _BlackboardHandler::KeyJson(Data, Entry.KeyID));
		Row->SetBoolField(TEXT("renamed"), Entry.bRename);
		Row->SetBoolField(TEXT("type_changed"), Entry.bTypeChange);
		Row->SetBoolField(TEXT("type_params_changed"), Entry.bParamsProvided);
		Results.Add(MakeShared<FJsonValueObject>(Row));
	}

	if (Succeeded > 0)
	{
		_BlackboardHandler::NotifyKeysChanged(Data, false);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0);
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetNumberField(TEXT("total"), ItemValues->Num());
	Payload->SetNumberField(TEXT("count"), ItemValues->Num());
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetNumberField(TEXT("succeeded"), Succeeded);
	Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Failed > 0);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("inherited_key_count"), Data->GetNumKeys() - Data->Keys.Num());
	Payload->SetArrayField(TEXT("items"), Results);
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	if (Failed == 0)
	{
		return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
	}
	const UPackage* Package = Data->GetOutermost();
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleRemoveKeysMany(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<TSharedPtr<FJsonValue>>* NameValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("names"), NameValues) || !NameValues || NameValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("names must be a non-empty array"));
	}
	if (NameValues->Num() > _BlackboardHandler::MaxRemoveKeys)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("names accepts at most %d entries"), _BlackboardHandler::MaxRemoveKeys));
	}

	struct FBlackboardHandlerRemoveKey
	{
		FName Name;
		FBlackboard::FKey KeyID = FBlackboard::InvalidKey;
		int32 InputIndex = 0;
	};
	TArray<FBlackboardHandlerRemoveKey> Removals;
	Removals.Reserve(NameValues->Num());
	TSet<FName> SeenNames;
	for (int32 NameIndex = 0; NameIndex < NameValues->Num(); ++NameIndex)
	{
		const TSharedPtr<FJsonValue>& Value = (*NameValues)[NameIndex];
		const FString Name = Value.IsValid() ? Value->AsString().TrimStartAndEnd() : FString();
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("names entries must be non-empty strings"));
		}
		const FName KeyName(*Name);
		if (SeenNames.Contains(KeyName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Key '%s' appears more than once in names"), *Name));
		}
		SeenNames.Add(KeyName);
		const FBlackboard::FKey KeyID = Data->GetKeyID(KeyName);
		if (KeyID == FBlackboard::InvalidKey)
		{
			return FUnrealMCPResult::Error(
				TEXT("KeyNotFound"),
				FString::Printf(TEXT("Key '%s' not found"), *Name),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("key"), Name,
					FUnrealMCPUtils::SuggestNameMatches(_BlackboardHandler::KeyNames(Data), Name)));
		}
		if (KeyID < Data->GetFirstKeyID())
		{
			return FUnrealMCPResult::Error(
				TEXT("InheritedKey"),
				FString::Printf(TEXT("Key '%s' is inherited from the parent blackboard and cannot be removed"), *Name));
		}
		FBlackboardHandlerRemoveKey Removal;
		Removal.Name = KeyName;
		Removal.KeyID = KeyID;
		Removal.InputIndex = NameIndex;
		Removals.Add(Removal);
	}

	Removals.Sort([](const FBlackboardHandlerRemoveKey& A, const FBlackboardHandlerRemoveKey& B)
	{
		return A.KeyID > B.KeyID;
	});

	if (!FUnrealMCPUtils::CheckoutForEdit(Data, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Data->Modify();
	for (const FBlackboardHandlerRemoveKey& Removal : Removals)
	{
		Data->Keys.RemoveAt(
			static_cast<int32>(Removal.KeyID) - static_cast<int32>(Data->GetFirstKeyID()));
	}
	_BlackboardHandler::NotifyKeysChanged(Data, false);

	TArray<FBlackboardHandlerRemoveKey> RemovedOrder = Removals;
	RemovedOrder.Sort([](const FBlackboardHandlerRemoveKey& A, const FBlackboardHandlerRemoveKey& B)
	{
		return A.InputIndex < B.InputIndex;
	});
	TArray<TSharedPtr<FJsonValue>> RemovedRows;
	for (const FBlackboardHandlerRemoveKey& Removal : RemovedOrder)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Removal.Name.ToString());
		Row->SetNumberField(TEXT("id"), static_cast<int32>(Removal.KeyID));
		RemovedRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), true);
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetNumberField(TEXT("total"), Removals.Num());
	Payload->SetNumberField(TEXT("count"), Removals.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetNumberField(TEXT("succeeded"), Removals.Num());
	Payload->SetBoolField(TEXT("partial"), false);
	Payload->SetNumberField(TEXT("removed_count"), Removals.Num());
	Payload->SetArrayField(TEXT("removed"), RemovedRows);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("inherited_key_count"), Data->GetNumKeys() - Data->Keys.Num());
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleExport(
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bIncludeInherited = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_inherited"), false);
	int32 MaxKeys = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_keys"), 0, 0, 1000, MaxKeys, ParamReadError0))
	{
		return ParamReadError0;
	}
	const int32 FirstID = static_cast<int32>(Data->GetFirstKeyID());
	const int32 TotalIDs = Data->GetNumKeys();
	const int32 AvailableKeys = FMath::Max(0, bIncludeInherited ? TotalIDs : TotalIDs - FirstID);
	TArray<TSharedPtr<FJsonValue>> Keys;
	for (int32 KeyID = bIncludeInherited ? 0 : FirstID; KeyID < TotalIDs; ++KeyID)
	{
		if (MaxKeys > 0 && Keys.Num() >= MaxKeys)
		{
			break;
		}
		const FBlackboardEntry* Entry = Data->GetKey(static_cast<FBlackboard::FKey>(KeyID));
		if (Entry)
		{
			Keys.Add(MakeShared<FJsonValueObject>(
				_BlackboardHandler::ExportKeyJson(*Entry, KeyID < FirstID)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetNumberField(TEXT("schema_version"), 1);
	Payload->SetStringField(TEXT("parent"), Data->Parent ? Data->Parent->GetPathName() : FString());
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("keys_total"), AvailableKeys);
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	Payload->SetNumberField(TEXT("max_keys"), MaxKeys);
	Payload->SetBoolField(TEXT("truncated"), Keys.Num() < AvailableKeys);
	Payload->SetBoolField(TEXT("total_exact"), Keys.Num() >= AvailableKeys);
	Payload->SetArrayField(TEXT("keys"), Keys);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleBuild(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<TSharedPtr<FJsonValue>>* KeyValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("keys"), KeyValues) || !KeyValues || KeyValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys must be a non-empty array"));
	}
	if (KeyValues->Num() > _BlackboardHandler::MaxBuildKeys)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("keys accepts at most %d entries"), _BlackboardHandler::MaxBuildKeys));
	}
	const bool bReplace = FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), false);

	UBlackboardData* NewParent = Data->Parent;
	bool bParentChanged = false;
	if (Params->HasField(TEXT("parent")))
	{
		const FString ParentPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent")).TrimStartAndEnd();
		if (ParentPath.IsEmpty())
		{
			NewParent = nullptr;
		}
		else
		{
			NewParent = FUnrealMCPUtils::LoadAssetOfClass<UBlackboardData>(ParentPath, Error);
			if (!NewParent)
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
			}
			if (NewParent == Data)
			{
				return FUnrealMCPResult::Error(TEXT("ParentCycle"), TEXT("A blackboard cannot be its own parent"));
			}
			if (NewParent->IsChildOf(*Data))
			{
				return FUnrealMCPResult::Error(
					TEXT("ParentCycle"),
					FString::Printf(TEXT("Setting '%s' as parent would create a cycle"), *NewParent->GetPathName()));
			}
		}
		bParentChanged = NewParent != Data->Parent;
	}

	TArray<_BlackboardHandler::FBlackboardHandlerBuildKey> Prepared;
	Prepared.Reserve(KeyValues->Num());
	TSet<FName> BatchNames;
	bool bSpecHasSelfActor = false;
	for (int32 KeyIndex = 0; KeyIndex < KeyValues->Num(); ++KeyIndex)
	{
		const TSharedPtr<FJsonObject> KeyJson =
			(*KeyValues)[KeyIndex].IsValid() ? (*KeyValues)[KeyIndex]->AsObject() : nullptr;
		if (!KeyJson.IsValid())
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each key must be an object"));
		}
		const FUnrealMCPResult FieldResult = _BlackboardHandler::ValidateKeyFields(
			KeyJson, TEXT("key"), _BlackboardHandler::BuildKeyFields(), KeyIndex);
		if (!FieldResult.bOk)
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FieldResult;
		}
		if (FUnrealMCPUtils::GetBoolParam(KeyJson, TEXT("inherited"), false))
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("inherited keys cannot be built; export without include_inherited"));
		}
		_BlackboardHandler::FBlackboardHandlerBuildKey PreparedKey;
		FString SpecError;
		if (!_BlackboardHandler::ReadKeySpec(KeyJson, PreparedKey.Spec, SpecError))
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), SpecError);
		}
		if (PreparedKey.Spec.KeyType.IsEmpty())
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key_type is required"));
		}

		const FName KeyName(*PreparedKey.Spec.Name);
		if (BatchNames.Contains(KeyName))
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Key '%s' appears more than once in keys"), *PreparedKey.Spec.Name));
		}
		BatchNames.Add(KeyName);
		if (KeyName == FName(TEXT("SelfActor")))
		{
			bSpecHasSelfActor = true;
		}

		const FBlackboard::FKey ExistingID = Data->GetKeyID(KeyName);
		if (ExistingID != FBlackboard::InvalidKey)
		{
			if (ExistingID < Data->GetFirstKeyID())
			{
				_BlackboardHandler::DiscardBuildKeys(Prepared);
				return FUnrealMCPResult::Error(
					TEXT("InheritedKeyExists"),
					FString::Printf(TEXT("Key '%s' is already defined by the parent blackboard"), *PreparedKey.Spec.Name));
			}
			if (!bReplace)
			{
				_BlackboardHandler::DiscardBuildKeys(Prepared);
				return FUnrealMCPResult::Error(
					TEXT("KeyExists"),
					FString::Printf(TEXT("Key '%s' already exists; pass replace=true to rebuild"), *PreparedKey.Spec.Name));
			}
		}
		if (NewParent && NewParent->GetKeyID(KeyName) != FBlackboard::InvalidKey)
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(
				TEXT("InheritedKeyExists"),
				FString::Printf(TEXT("Key '%s' is already defined by the new parent blackboard"), *PreparedKey.Spec.Name));
		}

		FString ResolveError;
		UClass* KeyClass = FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(PreparedKey.Spec.KeyType, ResolveError);
		if (!KeyClass)
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return _BlackboardHandler::UnknownKeyType(PreparedKey.Spec.KeyType, ResolveError);
		}
		FString ParamsError;
		if (!_BlackboardHandler::ValidateKeyTypeParams(KeyClass, PreparedKey.Spec, ParamsError))
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamsError);
		}
		const FUnrealMCPResult Created = _BlackboardHandler::CreateKeyType(Data, PreparedKey.Spec, PreparedKey.KeyType);
		if (!Created.bOk)
		{
			_BlackboardHandler::DiscardBuildKeys(Prepared);
			return Created;
		}
		Prepared.Add(PreparedKey);
	}

	const FBlackboard::FKey SelfIDBefore = Data->GetKeyID(FName(TEXT("SelfActor")));
	const bool bOwnSelfBefore =
		SelfIDBefore != FBlackboard::InvalidKey && SelfIDBefore >= Data->GetFirstKeyID();

	if (!FUnrealMCPUtils::CheckoutForEdit(Data, Error))
	{
		_BlackboardHandler::DiscardBuildKeys(Prepared);
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Data->Modify();
	int32 RemovedCount = 0;
	if (bReplace)
	{
		RemovedCount = Data->Keys.Num();
		Data->Keys.Reset();
	}
	if (bParentChanged)
	{
		Data->Parent = NewParent;
	}

	int32 AddedCount = 0;
	for (const _BlackboardHandler::FBlackboardHandlerBuildKey& PreparedKey : Prepared)
	{
		int32 NewKeyID = 0;
		const FUnrealMCPResult AddResult =
			_BlackboardHandler::CommitKey(Data, PreparedKey.Spec, PreparedKey.KeyType, NewKeyID);
		if (!AddResult.bOk)
		{
			return AddResult;
		}
		++AddedCount;
	}

	_BlackboardHandler::NotifyKeysChanged(Data, bParentChanged);

	const bool bDesiredSelf = bSpecHasSelfActor || (!bReplace && bOwnSelfBefore);
	const FBlackboard::FKey SelfID = Data->GetKeyID(FName(TEXT("SelfActor")));
	if (SelfID != FBlackboard::InvalidKey && SelfID >= Data->GetFirstKeyID() && !bDesiredSelf)
	{
		Data->Keys.RemoveAt(SelfID - Data->GetFirstKeyID());
		Data->UpdateIfHasSynchronizedKeys();
		Data->PropagateKeyChangesToDerivedBlackboardAssets();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetStringField(TEXT("parent"), Data->Parent ? Data->Parent->GetPathName() : FString());
	Payload->SetBoolField(TEXT("replaced"), bReplace);
	Payload->SetNumberField(TEXT("keys_added"), AddedCount);
	Payload->SetNumberField(TEXT("keys_removed"), RemovedCount);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetBoolField(TEXT("valid"), Data->IsValid());
	Payload->SetBoolField(TEXT("synchronized"), Data->HasSynchronizedKeys());
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}
