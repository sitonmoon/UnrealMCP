FUnrealMCPResult FUnrealMCPGasHandler::HandleListAbilities(const TSharedPtr<FJsonObject>& Params) const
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
	if (!_GasHandler::ParseFields(Params, _GasHandler::AbilityFields(), Fields, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	const bool bIncludeActivation = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_activation"), false);
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (int32 Index = 0; Index < Component->GetActivatableAbilities().Num(); ++Index)
	{
		const FGameplayAbilitySpec& Spec = Component->GetActivatableAbilities()[Index];
		Rows.Add(MakeShared<FJsonValueObject>(
			_GasHandler::AbilityRow(Component, Spec, Index, bIncludeActivation, &Fields)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("abilities"), Rows);
	Payload->SetBoolField(TEXT("has_actor_info"), _GasHandler::HasActorInfo(Component));
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("abilities"), Params);
	Payload->SetStringField(TEXT("target"), FUnrealMCPUtils::GetStringParam(Params, TEXT("target")));
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleGiveAbility(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("ability"));
	if (ClassName.IsEmpty())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("ability"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("ability is required"), Details);
	}
	const int32 AbilityLevel = FUnrealMCPUtils::GetIntParam(Params, TEXT("ability_level"), 1);
	if (AbilityLevel < 1)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("ability_level"));
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("ability_level must be at least 1"), Details);
	}
	const int32 InputId = FUnrealMCPUtils::GetIntParam(Params, TEXT("input_id"), INDEX_NONE);
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	FString ClassError;
	UClass* AbilityClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
	if (!AbilityClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
	}
	if (!AbilityClass->IsChildOf(UGameplayAbility::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("'%s' is not a GameplayAbility class"), *ClassName));
	}
	if (AbilityClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is abstract"), *ClassName));
	}
	if (!_GasHandler::RequireAuthority(Component, Error))
	{
		return Error;
	}

	const int32 Before = Component->GetActivatableAbilities().Num();

	FGameplayAbilitySpec Spec(AbilityClass, AbilityLevel, InputId);
	const FGameplayAbilitySpecHandle Handle = Component->GiveAbility(Spec);
	if (!Handle.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("GrantFailed"), TEXT("GiveAbility returned an invalid handle"));
	}

	FGameplayAbilitySpec* Granted = _GasHandler::FindAbilitySpecByHandle(Component, _GasHandler::AbilityHandleValue(Handle));
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("granted"), true);
	Payload->SetNumberField(TEXT("handle"), _GasHandler::AbilityHandleValue(Handle));
	if (Granted)
	{
		int32 Index = INDEX_NONE;
		for (int32 i = 0; i < Component->GetActivatableAbilities().Num(); ++i)
		{
			if (&Component->GetActivatableAbilities()[i] == Granted)
			{
				Index = i;
				break;
			}
		}
		Payload->SetObjectField(
			TEXT("ability"), _GasHandler::AbilityRow(Component, *Granted, Index, false, nullptr));
	}
	Payload->SetNumberField(TEXT("abilities_before"), Before);
	Payload->SetNumberField(TEXT("abilities_after"), Component->GetActivatableAbilities().Num());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleClearAbility(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	if (!_GasHandler::ValidateHandleSelector(Params, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}
	if (!_GasHandler::RequireAuthority(Component, Error))
	{
		return Error;
	}

	FGameplayAbilitySpec* Spec = nullptr;
	int32 Index = INDEX_NONE;
	if (!_GasHandler::ResolveAbilitySpec(Component, Params, Spec, Index, Error))
	{
		return Error;
	}
	const FGameplayAbilitySpecHandle Handle = Spec->Handle;
	TSharedPtr<FJsonObject> Cleared = _GasHandler::AbilityRow(Component, *Spec, Index, false, nullptr);
	const int32 Before = Component->GetActivatableAbilities().Num();
	Component->ClearAbility(Handle);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("cleared"), true);
	Payload->SetObjectField(TEXT("cleared_ability"), Cleared);
	Payload->SetNumberField(TEXT("abilities_before"), Before);
	Payload->SetNumberField(TEXT("abilities_after"), Component->GetActivatableAbilities().Num());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleClearAllAbilities(const TSharedPtr<FJsonObject>& Params) const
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
	if (!_GasHandler::RequireAuthority(Component, Error))
	{
		return Error;
	}

	const int32 Cleared = Component->GetActivatableAbilities().Num();
	Component->ClearAllAbilities();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("cleared_count"), Cleared);
	Payload->SetNumberField(TEXT("abilities_after"), Component->GetActivatableAbilities().Num());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleActivateAbility(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	if (!_GasHandler::ValidateHandleSelector(Params, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}
	FGameplayAbilitySpec* Spec = nullptr;
	int32 Index = INDEX_NONE;
	if (!_GasHandler::ResolveAbilitySpec(Component, Params, Spec, Index, Error))
	{
		return Error;
	}
	if (!_GasHandler::HasActorInfo(Component))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(
			TEXT("hint"), TEXT("call gas_init_actor_info with owner and avatar before activating"));
		return FUnrealMCPResult::Error(
			TEXT("NotInitialized"), TEXT("AbilityActorInfo has no owner or avatar"), Details);
	}

	const bool bAllowRemote = FUnrealMCPUtils::GetBoolParam(Params, TEXT("allow_remote"), false);
	const int32 ActiveBefore = static_cast<int32>(Spec->ActiveCount);
	const FGameplayAbilitySpecHandle Handle = Spec->Handle;
	const bool bActivated = Component->TryActivateAbility(Handle, bAllowRemote);
	const FGameplayAbilitySpec* After = _GasHandler::FindAbilitySpecByHandle(Component, _GasHandler::AbilityHandleValue(Handle));

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("activated"), bActivated);
	Payload->SetNumberField(TEXT("active_count_before"), ActiveBefore);
	Payload->SetNumberField(
		TEXT("active_count_after"),
		After ? static_cast<int32>(After->ActiveCount) : 0);
	if (After)
	{
		Payload->SetObjectField(
			TEXT("ability"), _GasHandler::AbilityRow(Component, *After, Index, true, nullptr));
	}
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleCancelAbility(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	if (!_GasHandler::ValidateHandleSelector(Params, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}
	FGameplayAbilitySpec* Spec = nullptr;
	int32 Index = INDEX_NONE;
	if (!_GasHandler::ResolveAbilitySpec(Component, Params, Spec, Index, Error))
	{
		return Error;
	}

	const FGameplayAbilitySpecHandle SpecHandle = Spec->Handle;
	const bool bWasActive = Spec->IsActive();
	Component->CancelAbilityHandle(SpecHandle);
	const FGameplayAbilitySpec* After = _GasHandler::FindAbilitySpecByHandle(Component, _GasHandler::AbilityHandleValue(SpecHandle));

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("was_active"), bWasActive);
	Payload->SetBoolField(TEXT("cancelled"), bWasActive);
	if (After)
	{
		Payload->SetObjectField(
			TEXT("ability"), _GasHandler::AbilityRow(Component, *After, Index, false, nullptr));
	}
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPGasHandler::HandleListEffects(const TSharedPtr<FJsonObject>& Params) const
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
	if (!_GasHandler::ParseFields(Params, _GasHandler::EffectFields(), Fields, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	const bool bIncludeModifiers = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_modifiers"), false);
	const float WorldTime = World->GetTimeSeconds();
	const TArray<FActiveGameplayEffectHandle> Handles =
		Component->GetActiveEffects(FGameplayEffectQuery());
	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(Handles.Num());
	for (int32 Index = 0; Index < Handles.Num(); ++Index)
	{
		const FActiveGameplayEffect* Effect = Component->GetActiveGameplayEffect(Handles[Index]);
		if (!Effect)
		{
			continue;
		}
		Rows.Add(MakeShared<FJsonValueObject>(
			_GasHandler::EffectRow(*Effect, Index, WorldTime, bIncludeModifiers, &Fields)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("effects"), Rows);
	Payload->SetNumberField(TEXT("world_time"), WorldTime);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("effects"), Params);
	Payload->SetStringField(TEXT("target"), FUnrealMCPUtils::GetStringParam(Params, TEXT("target")));
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleApplyEffect(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("effect"));
	if (ClassName.IsEmpty())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("effect"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("effect is required"), Details);
	}
	const int32 Stacks = FUnrealMCPUtils::GetIntParam(Params, TEXT("stacks"), 1);
	if (Stacks < 1)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("stacks"));
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("stacks must be at least 1"), Details);
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	FString ClassError;
	UClass* EffectClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
	if (!EffectClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
	}
	if (!EffectClass->IsChildOf(UGameplayEffect::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("'%s' is not a GameplayEffect class"), *ClassName));
	}

	const float Level = static_cast<float>(
		FUnrealMCPUtils::GetNumberParam(Params, TEXT("effect_level"), 1.0));

	bool bDurationPresent = false;
	double Duration = 0.0;
	FString DurationError;
	if (!FUnrealMCPUtils::TryReadPresentNumber(
			Params, TEXT("duration"), bDurationPresent, Duration, DurationError))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("duration"));
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), DurationError, Details);
	}
	if (bDurationPresent && Duration <= 0.0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("duration"));
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("duration must be greater than zero"), Details);
	}
	if (!Component->AbilityActorInfo.IsValid())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("hint"), TEXT("call gas_init_actor_info before applying effects"));
		return FUnrealMCPResult::Error(
			TEXT("NotInitialized"), TEXT("AbilityActorInfo is not available"), Details);
	}

	const UGameplayEffect* Def = Cast<UGameplayEffect>(EffectClass->GetDefaultObject());
	bool bTransientDefinition = false;
	if (bDurationPresent)
	{
		// Instant effects never enter the active list, so a transient HasDuration definition is the
		// only way to produce a temporary debug effect without authoring an asset.
		UGameplayEffect* Transient = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
		Transient->DurationPolicy = EGameplayEffectDurationType::HasDuration;
		Transient->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(static_cast<float>(Duration)));
		Def = Transient;
		bTransientDefinition = true;
	}

	const int32 EffectsBefore = Component->GetNumActiveGameplayEffects();
	const FGameplayEffectContextHandle Context = Component->MakeEffectContext();
	FGameplayEffectSpec Spec(Def, Context, Level);
	Spec.StackCount = Stacks;
	const FActiveGameplayEffectHandle Handle = Component->ApplyGameplayEffectSpecToSelf(Spec);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("applied"), Handle.WasSuccessfullyApplied());
	Payload->SetBoolField(
		TEXT("instant"), Def && Def->DurationPolicy == EGameplayEffectDurationType::Instant);
	Payload->SetBoolField(TEXT("transient_definition"), bTransientDefinition);
	if (Handle.IsValid())
	{
		Payload->SetNumberField(TEXT("handle"), _GasHandler::EffectHandleValue(Handle));
		const FActiveGameplayEffect* Active = Component->GetActiveGameplayEffect(Handle);
		if (Active)
		{
			Payload->SetObjectField(
				TEXT("effect"),
				_GasHandler::EffectRow(*Active, INDEX_NONE, World->GetTimeSeconds(), true, nullptr));
		}
	}
	else
	{
		Payload->SetField(TEXT("handle"), MakeShared<FJsonValueNull>());
	}
	Payload->SetNumberField(TEXT("effects_before"), EffectsBefore);
	Payload->SetNumberField(TEXT("effects_after"), Component->GetNumActiveGameplayEffects());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleRemoveEffects(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, true, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	const bool bHasHandle = Params.IsValid() && Params->HasField(TEXT("handle"));
	const bool bHasHandles = Params.IsValid() && Params->HasField(TEXT("handles"));
	const bool bHasEffect = Params.IsValid() && Params->HasField(TEXT("effect"));
	const bool bRemoveAll = FUnrealMCPUtils::GetBoolParam(Params, TEXT("all"), false);
	const int32 SelectorCount =
		(bHasHandle ? 1 : 0) + (bHasHandles ? 1 : 0) + (bHasEffect ? 1 : 0) + (bRemoveAll ? 1 : 0);
	if (SelectorCount != 1)
	{
		TArray<TSharedPtr<FJsonValue>> Allowed;
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("handle")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("handles")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("effect")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("all")));
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetArrayField(TEXT("allowed"), Allowed);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("pass exactly one of handle, handles, effect, or all=true"),
			Details);
	}

	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	const int32 StacksToRemove = FUnrealMCPUtils::GetIntParam(Params, TEXT("stacks_to_remove"), -1);
	const int32 EffectsBefore = Component->GetNumActiveGameplayEffects();

	TArray<FActiveGameplayEffectHandle> Targets;
	TArray<int32> Missing;
	if (bHasHandle)
	{
		const int32 HandleValue = FUnrealMCPUtils::GetIntParam(Params, TEXT("handle"), INDEX_NONE);
		const FActiveGameplayEffect* Found = nullptr;
		if (!_GasHandler::ResolveEffectHandle(Component, HandleValue, Found, Error))
		{
			return Error;
		}
		Targets.Add(FActiveGameplayEffectHandle(HandleValue));
	}
	else if (bHasHandles)
	{
		const TArray<TSharedPtr<FJsonValue>>* Handles = nullptr;
		if (!Params->TryGetArrayField(TEXT("handles"), Handles) || !Handles)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("handles must be an array of integers"));
		}
		for (int32 EntryIndex = 0; EntryIndex < Handles->Num(); ++EntryIndex)
		{
			const TSharedPtr<FJsonValue>& Value = (*Handles)[EntryIndex];
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("handles"));
				Details->SetNumberField(TEXT("index"), EntryIndex);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("handles entries must be integers"), Details);
			}
			const int32 HandleValue = static_cast<int32>(Value->AsNumber());
			if (_GasHandler::FindActiveEffect(Component, HandleValue))
			{
				Targets.Add(FActiveGameplayEffectHandle(HandleValue));
			}
			else
			{
				Missing.Add(HandleValue);
			}
		}
	}
	else
	{
		UClass* EffectClass = nullptr;
		if (bHasEffect)
		{
			const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("effect"));
			FString ClassError;
			EffectClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
			if (!EffectClass)
			{
				return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
			}
			if (!EffectClass->IsChildOf(UGameplayEffect::StaticClass()))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("'%s' is not a GameplayEffect class"), *ClassName));
			}
		}
		for (const FActiveGameplayEffectHandle& Handle : Component->GetActiveEffects(FGameplayEffectQuery()))
		{
			const FActiveGameplayEffect* Active = Component->GetActiveGameplayEffect(Handle);
			if (!EffectClass || (Active && Active->Spec.Def && Active->Spec.Def->GetClass()->IsChildOf(EffectClass)))
			{
				Targets.Add(Handle);
			}
		}
	}

	int32 Removed = 0;
	for (const FActiveGameplayEffectHandle& Handle : Targets)
	{
		if (Component->RemoveActiveGameplayEffect(Handle, StacksToRemove))
		{
			++Removed;
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("removed"), Removed);
	TArray<TSharedPtr<FJsonValue>> MissingValues;
	for (const int32 HandleValue : Missing)
	{
		MissingValues.Add(MakeShared<FJsonValueNumber>(HandleValue));
	}
	Payload->SetArrayField(TEXT("missing"), MissingValues);
	Payload->SetNumberField(TEXT("effects_before"), EffectsBefore);
	Payload->SetNumberField(TEXT("effects_after"), Component->GetNumActiveGameplayEffects());
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}
