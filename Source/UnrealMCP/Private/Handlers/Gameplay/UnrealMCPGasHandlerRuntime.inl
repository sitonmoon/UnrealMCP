// Split from UnrealMCPGasHandler.cpp. Method definitions for State; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPGasHandler::HandleGetAttributes(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, false, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	FUnrealMCPJsonFieldSet Fields;
	if (!_GasHandler::ParseFields(Params, _GasHandler::AttributeFields(), Fields, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	const FString SetFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute_set"));
	const FString AttributeFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute"));

	TArray<TSharedPtr<FJsonValue>> Sets;
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (UAttributeSet* Set : Component->GetSpawnedAttributes())
	{
		if (!Set || !Set->GetClass())
		{
			continue;
		}
		const FString SetName = Set->GetClass()->GetName();
		if (!SetFilter.IsEmpty() && !FUnrealMCPUtils::MatchesNameFilter(SetName, SetFilter))
		{
			continue;
		}
		int32 AttributeCount = 0;
		for (TFieldIterator<FProperty> It(Set->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (!_GasHandler::IsAttributeProperty(Property))
			{
				continue;
			}
			++AttributeCount;
			if (!AttributeFilter.IsEmpty()
				&& !FUnrealMCPUtils::MatchesNameFilter(Property->GetName(), AttributeFilter))
			{
				continue;
			}
			const FGameplayAttribute Attribute(Property);
			Rows.Add(MakeShared<FJsonValueObject>(
				_GasHandler::AttributeRow(Component, Set, Attribute, &Fields)));
		}
		TSharedPtr<FJsonObject> SetJson = MakeShared<FJsonObject>();
		SetJson->SetStringField(TEXT("name"), SetName);
		SetJson->SetStringField(TEXT("class"), Set->GetClass()->GetPathName());
		SetJson->SetNumberField(TEXT("attribute_count"), AttributeCount);
		Sets.Add(MakeShared<FJsonValueObject>(SetJson));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("attributes"), Rows);
	Payload->SetArrayField(TEXT("sets"), Sets);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("attributes"), Params);
	Payload->SetStringField(TEXT("target"), FUnrealMCPUtils::GetStringParam(Params, TEXT("target")));
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleSetAttribute(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	const FString AttributeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute"));
	if (AttributeName.IsEmpty())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("attribute"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attribute is required"), Details);
	}
	bool bValuePresent = false;
	double Value = 0.0;
	FString ValueError;
	if (!FUnrealMCPUtils::TryReadPresentNumber(
			Params, TEXT("value"), bValuePresent, Value, ValueError))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("value"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ValueError, Details);
	}
	if (!bValuePresent)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("value"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"), Details);
	}
	if (!FMath::IsFinite(Value))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("value"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value must be finite"), Details);
	}

	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	FGameplayAttribute Attribute;
	UAttributeSet* Set = nullptr;
	if (!_GasHandler::ResolveAttribute(
			Component,
			AttributeName,
			FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute_set")),
			Attribute,
			Set,
			Error))
	{
		return Error;
	}

	const float BaseBefore = Component->GetNumericAttributeBase(Attribute);
	const float CurrentBefore = Component->GetNumericAttribute(Attribute);
	Component->SetNumericAttributeBase(Attribute, static_cast<float>(Value));
	const float BaseAfter = Component->GetNumericAttributeBase(Attribute);
	const float CurrentAfter = Component->GetNumericAttribute(Attribute);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(
		TEXT("attribute"), _GasHandler::AttributeRow(Component, Set, Attribute, nullptr));
	Payload->SetNumberField(TEXT("base_before"), BaseBefore);
	Payload->SetNumberField(TEXT("base_after"), BaseAfter);
	Payload->SetNumberField(TEXT("current_before"), CurrentBefore);
	Payload->SetNumberField(TEXT("current_after"), CurrentAfter);
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleGetTags(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, false, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	FUnrealMCPJsonFieldSet Fields;
	if (!_GasHandler::ParseFields(Params, _GasHandler::TagFields(), Fields, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	const FString TagFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	FGameplayTagContainer Owned;
	Component->GetOwnedGameplayTags(Owned);
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FGameplayTag& Tag : Owned)
	{
		if (!TagFilter.IsEmpty() && !FUnrealMCPUtils::MatchesNameFilter(Tag.ToString(), TagFilter))
		{
			continue;
		}
		Rows.Add(MakeShared<FJsonValueObject>(
			_GasHandler::TagRow(Tag, Component->GetTagCount(Tag), &Fields)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("tags"), Rows);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("tags"), Params);
	Payload->SetBoolField(TEXT("total_exact"), true);
	Payload->SetStringField(TEXT("target"), FUnrealMCPUtils::GetStringParam(Params, TEXT("target")));
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleSetTags(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	const TArray<FString> AddTags = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("add"));
	const TArray<FString> RemoveTags = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("remove"));
	TArray<_GasHandler::TagAction> Actions;
	if (!_GasHandler::ReadTagCounts(Params, Actions, Error))
	{
		return Error;
	}
	if (Actions.Num() == 0 && AddTags.Num() == 0 && RemoveTags.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("pass at least one of add, remove, or counts"));
	}
	const int32 CountMode = FUnrealMCPUtils::GetIntParam(Params, TEXT("count"), 1);
	if (CountMode < 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("count"));
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("count must not be negative"), Details);
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	TArray<_GasHandler::TagAction> Pending;
	for (const FString& Text : AddTags)
	{
		_GasHandler::TagAction Action;
		Action.Text = Text;
		Action.Action = TEXT("add");
		Action.Count = CountMode;
		if (!_GasHandler::ResolveTag(Text, Action.Tag, Error))
		{
			return Error;
		}
		Pending.Add(Action);
	}
	for (const FString& Text : RemoveTags)
	{
		_GasHandler::TagAction Action;
		Action.Text = Text;
		Action.Action = TEXT("remove");
		Action.Count = CountMode;
		if (!_GasHandler::ResolveTag(Text, Action.Tag, Error))
		{
			return Error;
		}
		Pending.Add(Action);
	}
	Actions.Append(Pending);

	TArray<TSharedPtr<FJsonValue>> Applied;
	for (const _GasHandler::TagAction& Action : Actions)
	{
		const int32 Before = Component->GetTagCount(Action.Tag);
		if (Action.Action == TEXT("set"))
		{
			Component->SetLooseGameplayTagCount(Action.Tag, Action.Count);
		}
		else if (Action.Action == TEXT("remove"))
		{
			Component->RemoveLooseGameplayTag(Action.Tag, Action.Count);
		}
		else
		{
			Component->AddLooseGameplayTag(Action.Tag, Action.Count);
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("tag"), Action.Tag.ToString());
		Row->SetStringField(TEXT("action"), Action.Action);
		Row->SetNumberField(TEXT("count_before"), Before);
		Row->SetNumberField(TEXT("count_after"), Component->GetTagCount(Action.Tag));
		Applied.Add(MakeShared<FJsonValueObject>(Row));
	}

	FGameplayTagContainer Owned;
	Component->GetOwnedGameplayTags(Owned);
	TArray<TSharedPtr<FJsonValue>> Tags;
	for (const FGameplayTag& Tag : Owned)
	{
		Tags.Add(MakeShared<FJsonValueObject>(_GasHandler::TagRow(Tag, Component->GetTagCount(Tag), nullptr)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("applied"), Applied);
	Payload->SetArrayField(TEXT("tags"), Tags);
	Payload->SetNumberField(TEXT("tags_count"), Tags.Num());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleInitActorInfo(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}
	if (!Component->AbilityActorInfo.IsValid())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("hint"), TEXT("the component was created without AbilityActorInfo"));
		return FUnrealMCPResult::Error(
			TEXT("NotInitialized"), TEXT("AbilityActorInfo is not available"), Details);
	}

	AActor* PreviousOwner = Component->AbilityActorInfo->OwnerActor.Get();
	AActor* PreviousAvatar = Component->AbilityActorInfo->AvatarActor.Get();
	AActor* NewOwner = PreviousOwner ? PreviousOwner : Component->GetOwner();
	AActor* NewAvatar = PreviousAvatar ? PreviousAvatar : Component->GetOwner();

	const FString OwnerName = FUnrealMCPUtils::GetStringParam(Params, TEXT("owner"));
	if (!OwnerName.IsEmpty())
	{
		const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
		FString Code;
		FString Message;
		NewOwner = FUnrealMCPUtils::FindActorByIdentity(World, OwnerName, LevelPath, Code, Message);
		if (!NewOwner)
		{
			if (Code == TEXT("ActorNotFound"))
			{
				return FUnrealMCPUtils::ActorNotFoundError(World, OwnerName, LevelPath, Message);
			}
			return FUnrealMCPResult::Error(Code, Message);
		}
	}
	const FString AvatarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("avatar"));
	if (!AvatarName.IsEmpty())
	{
		const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
		FString Code;
		FString Message;
		NewAvatar = FUnrealMCPUtils::FindActorByIdentity(World, AvatarName, LevelPath, Code, Message);
		if (!NewAvatar)
		{
			if (Code == TEXT("ActorNotFound"))
			{
				return FUnrealMCPUtils::ActorNotFoundError(World, AvatarName, LevelPath, Message);
			}
			return FUnrealMCPResult::Error(Code, Message);
		}
	}
	if (!NewOwner)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("owner is required: the component has no owning actor"));
	}
	if (!NewAvatar)
	{
		NewAvatar = NewOwner;
	}

	Component->InitAbilityActorInfo(NewOwner, NewAvatar);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("owner_actor"), NewOwner->GetName());
	Payload->SetStringField(TEXT("avatar_actor"), NewAvatar->GetName());
	Payload->SetStringField(TEXT("previous_owner"), PreviousOwner ? PreviousOwner->GetName() : FString());
	Payload->SetStringField(TEXT("previous_avatar"), PreviousAvatar ? PreviousAvatar->GetName() : FString());
	Payload->SetBoolField(TEXT("has_actor_info"), _GasHandler::HasActorInfo(Component));
	Payload->SetBoolField(
		TEXT("changed"), PreviousOwner != NewOwner || PreviousAvatar != NewAvatar);
	Payload->SetObjectField(TEXT("actor_info"), _GasHandler::ActorInfo(Component));
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}