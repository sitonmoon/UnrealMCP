// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

UWidget* FUnrealMCPUtils::FindWidgetInTree(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
{
	if (Name.IsEmpty() || !WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return nullptr;
	}
	UWidget* Widget = WidgetBlueprint->WidgetTree->FindWidget(*Name);
	if (!Widget || Widget->GetOuter() != WidgetBlueprint->WidgetTree)
	{
		return nullptr;
	}
	return Widget;
}

TArray<FString> FUnrealMCPUtils::WidgetTreeNames(UWidgetBlueprint* WidgetBlueprint)
{
	TArray<FString> Names;
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return Names;
	}
	TArray<UWidget*> Widgets;
	WidgetBlueprint->WidgetTree->GetAllWidgets(Widgets);
	Names.Reserve(Widgets.Num());
	for (const UWidget* Widget : Widgets)
	{
		if (Widget)
		{
			Names.Add(Widget->GetName());
		}
	}
	return Names;
}

bool FUnrealMCPUtils::WidgetBlueprintHasSourceWidgets(UWidgetBlueprint* WidgetBlueprint)
{
	return WidgetBlueprint && WidgetBlueprint->WidgetTree && WidgetBlueprint->GetAllSourceWidgets().Num() > 0;
}

UWidgetBlueprint* FUnrealMCPUtils::GetParentWidgetBlueprint(UWidgetBlueprint* WidgetBlueprint)
{
	if (!WidgetBlueprint || !WidgetBlueprint->ParentClass || !WidgetBlueprint->ParentClass->ClassGeneratedBy)
	{
		return nullptr;
	}
	return Cast<UWidgetBlueprint>(WidgetBlueprint->ParentClass->ClassGeneratedBy);
}

UWidgetBlueprint* FUnrealMCPUtils::FindOwningWidgetTree(UWidgetBlueprint* WidgetBlueprint, bool& bOutInherited)
{
	bOutInherited = false;
	if (!WidgetBlueprint)
	{
		return nullptr;
	}

	UWidgetBlueprint* Scan = WidgetBlueprint;
	TSet<const UWidgetBlueprint*> Seen;
	while (Scan && !Seen.Contains(Scan))
	{
		Seen.Add(Scan);
		if (WidgetBlueprintHasSourceWidgets(Scan))
		{
			bOutInherited = Scan != WidgetBlueprint;
			return Scan;
		}
		UWidgetBlueprint* Parent = GetParentWidgetBlueprint(Scan);
		if (!Parent)
		{
			break;
		}
		Scan = Parent;
	}
	return WidgetBlueprint;
}

UWidgetBlueprint* FUnrealMCPUtils::FindAncestorWidgetTree(UWidgetBlueprint* WidgetBlueprint)
{
	if (!WidgetBlueprintHasSourceWidgets(WidgetBlueprint))
	{
		return nullptr;
	}

	UWidgetBlueprint* Parent = GetParentWidgetBlueprint(WidgetBlueprint);
	if (!Parent)
	{
		return nullptr;
	}

	bool bInherited = false;
	UWidgetBlueprint* Owner = FindOwningWidgetTree(Parent, bInherited);
	return Owner && WidgetBlueprintHasSourceWidgets(Owner) ? Owner : nullptr;
}

UWidgetBlueprint* FUnrealMCPUtils::GetUserWidgetBlueprint(const UWidget* Widget)
{
	const UUserWidget* UserWidget = Cast<UUserWidget>(Widget);
	const UClass* Class = UserWidget ? UserWidget->GetClass() : nullptr;
	if (!Class || Class->GetName().StartsWith(TEXT("SKEL_")) || Class->GetName().StartsWith(TEXT("REINST_")))
	{
		return nullptr;
	}
	return Cast<UWidgetBlueprint>(Class->ClassGeneratedBy);
}

FUnrealMCPWidgetLookup FUnrealMCPUtils::ResolveWidgetForRead(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
{
	return _Utils::WidgetLookup_Resolve(WidgetBlueprint, Name);
}

FUnrealMCPWidgetLookup FUnrealMCPUtils::ResolveWidgetForWrite(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
{
	FUnrealMCPWidgetLookup Lookup = _Utils::WidgetLookup_Resolve(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return Lookup;
	}
	if (Lookup.bNested)
	{
		const FString OwnerPath = Lookup.Owner ? Lookup.Owner->GetPathName() : FString();
		Lookup.Widget = nullptr;
		Lookup.Code = TEXT("NestedWidget");
		Lookup.Message = FString::Printf(TEXT("Widget '%s' belongs to nested Widget Blueprint %s"), *Name, *OwnerPath);
		return Lookup;
	}
	if (Lookup.bInherited)
	{
		const FString OwnerPath = Lookup.Owner ? Lookup.Owner->GetPathName() : FString();
		Lookup.Widget = nullptr;
		Lookup.Code = TEXT("InheritedWidget");
		Lookup.Message = FString::Printf(TEXT("Widget '%s' is inherited from %s"), *Name, *OwnerPath);
		return Lookup;
	}
	return Lookup;
}

TArray<FString> FUnrealMCPUtils::WidgetAnimationNames(UWidgetBlueprint* WidgetBlueprint)
{
	TArray<FString> Names;
	if (!WidgetBlueprint)
	{
		return Names;
	}
	Names.Reserve(WidgetBlueprint->Animations.Num());
	for (const UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (Animation)
		{
			Names.Add(Animation->GetName());
		}
	}
	return Names;
}

FString FUnrealMCPUtils::WidgetAnimationNotFoundMessage(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
{
	return FString::Printf(TEXT("Animation '%s' was not found"), *Name)
		+ SuggestNames(WidgetAnimationNames(WidgetBlueprint), Name);
}

FUnrealMCPResult FUnrealMCPUtils::WidgetAnimationNotFoundError(
	UWidgetBlueprint* WidgetBlueprint,
	const FString& Name)
{
	return FUnrealMCPResult::Error(
		TEXT("AnimationNotFound"),
		WidgetAnimationNotFoundMessage(WidgetBlueprint, Name),
		NotFoundDetails(
			TEXT("animation"),
			Name,
			SuggestNameMatches(WidgetAnimationNames(WidgetBlueprint), Name, 5)));
}

UWidgetAnimation* FUnrealMCPUtils::FindWidgetAnimationByName(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
{
	if (!WidgetBlueprint)
	{
		return nullptr;
	}

	UWidgetAnimation* ByLabel = nullptr;
	for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (!Animation)
		{
			continue;
		}
		if (Animation->GetName() == Name)
		{
			return Animation;
		}
		if (!ByLabel && Animation->GetDisplayLabel() == Name)
		{
			ByLabel = Animation;
		}
	}
	return ByLabel;
}

UWidget* FUnrealMCPUtils::FindNamedSlotHost(UWidgetTree* WidgetTree, UWidget* Content, FName& OutSlotName)
{
	UWidget* FoundHost = nullptr;
	OutSlotName = NAME_None;
	if (!WidgetTree || !Content)
	{
		return nullptr;
	}

	WidgetTree->ForEachWidget([&](UWidget* Host)
	{
		if (FoundHost || !Host)
		{
			return;
		}
		if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Host))
		{
			TArray<FName> SlotNames;
			NamedSlotHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (NamedSlotHost->GetContentForSlot(SlotName) == Content)
				{
					FoundHost = Host;
					OutSlotName = SlotName;
					return;
				}
			}
		}
	});
	return FoundHost;
}

bool FUnrealMCPUtils::IsInstantiableWidgetClass(UClass* WidgetClass, FString& OutError)
{
	if (!WidgetClass || !WidgetClass->IsChildOf(UWidget::StaticClass()))
	{
		OutError = FString::Printf(TEXT("%s is not a Widget class"), WidgetClass ? *WidgetClass->GetName() : TEXT("(null)"));
		return false;
	}
	if (WidgetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		OutError = FString::Printf(TEXT("Widget class %s cannot be instantiated"), *WidgetClass->GetPathName());
		return false;
	}
	if (WidgetClass->GetName().StartsWith(TEXT("SKEL_")) || WidgetClass->GetName().StartsWith(TEXT("REINST_"))
		|| (WidgetClass->HasAnyFlags(RF_Transient) && WidgetClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint)))
	{
		OutError = FString::Printf(TEXT("Widget class %s is a skeleton class"), *WidgetClass->GetPathName());
		return false;
	}
	return true;
}

FUnrealMCPStatus FUnrealMCPUtils::ValidateWidgetName(UWidgetBlueprint* WidgetBlueprint, const FString& Name, const FName ExistingName)
{
	if (Name.IsEmpty())
	{
		return FUnrealMCPStatus::Ok();
	}
	if (!FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS))
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("Widget name '%s' contains invalid characters"), *Name));
	}

	const FName NewName(*Name);
	if (ExistingName != NewName && WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->FindWidget(NewName))
	{
		return FUnrealMCPStatus::Fail(TEXT("NameConflict"), FString::Printf(TEXT("Widget '%s' already exists"), *Name));
	}

	FKismetNameValidator Validator(WidgetBlueprint, ExistingName);
	const EValidatorResult Result = Validator.IsValid(NewName);
	if (Result != EValidatorResult::Ok)
	{
		// A widget named after an inherited BindWidget property is the binding itself, not a
		// conflicting variable; the designer allows it and UMG resolves the property by name.
		bool bBindWidgetProperty = false;
		if (UClass* ParentClass = WidgetBlueprint->ParentClass)
		{
			if (FObjectPropertyBase* Property =
					FindFProperty<FObjectPropertyBase>(ParentClass, NewName))
			{
				bBindWidgetProperty =
					Property->PropertyClass
					&& Property->PropertyClass->IsChildOf(UWidget::StaticClass())
					&& Property->HasMetaData(TEXT("BindWidget"));
			}
		}
		if (!bBindWidgetProperty)
		{
			return FUnrealMCPStatus::Fail(TEXT("NameConflict"), INameValidatorInterface::GetErrorText(Name, Result).ToString());
		}
	}
	return FUnrealMCPStatus::Ok();
}

FUnrealMCPStatus FUnrealMCPUtils::CheckWidgetCircularReference(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
{
	if (UUserWidget* UserWidget = Cast<UUserWidget>(Widget))
	{
		if (!WidgetBlueprint->IsWidgetFreeFromCircularReferences(UserWidget))
		{
			return FUnrealMCPStatus::Fail(TEXT("CircularReference"), FString::Printf(TEXT("Widget class %s would create a circular reference"), *Widget->GetClass()->GetPathName()));
		}
	}
	return FUnrealMCPStatus::Ok();
}

FUnrealMCPStatus FUnrealMCPUtils::AttachWidgetToParent(
	UWidgetBlueprint* WidgetBlueprint,
	UWidget* Widget,
	UWidget* Parent,
	bool bHasIndex,
	int32 Index,
	const FString& SlotName)
{
	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!Parent)
	{
		if (WidgetTree->RootWidget)
		{
			return FUnrealMCPStatus::Fail(TEXT("ParentRequired"), TEXT("parent is required when the WidgetTree already has a root"));
		}
		PrepareTransactional(WidgetTree);
		WidgetTree->RootWidget = Widget;
		return FUnrealMCPStatus::Ok();
	}

	if (!SlotName.IsEmpty())
	{
		INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Parent);
		if (!NamedSlotHost)
		{
			return FUnrealMCPStatus::Fail(TEXT("NotANamedSlot"), FString::Printf(TEXT("Widget '%s' has no named slots"), *Parent->GetName()));
		}

		const FName SlotFName(*SlotName);
		TArray<FName> SlotNames;
		NamedSlotHost->GetSlotNames(SlotNames);
		if (!SlotNames.Contains(SlotFName))
		{
			return FUnrealMCPStatus::Fail(TEXT("SlotNotFound"), FString::Printf(TEXT("Named slot '%s' was not found on '%s'"), *SlotName, *Parent->GetName()));
		}

		if (UWidget* Existing = NamedSlotHost->GetContentForSlot(SlotFName))
		{
			if (Existing != Widget)
			{
				return FUnrealMCPStatus::Fail(TEXT("SlotOccupied"), FString::Printf(TEXT("Named slot '%s' already has content"), *SlotName));
			}
			return FUnrealMCPStatus::Ok();
		}

		PrepareTransactional(Parent);
		NamedSlotHost->SetContentForSlot(SlotFName, Widget);
		return FUnrealMCPStatus::Ok();
	}

	if (UPanelWidget* Panel = Cast<UPanelWidget>(Parent))
	{
		if (Widget->GetParent() == Panel)
		{
			if (!bHasIndex)
			{
				return FUnrealMCPStatus::Ok();
			}
			const int32 CurrentIndex = Panel->GetChildIndex(Widget);
			const int32 ClampedIndex = FMath::Clamp(Index, 0, FMath::Max(0, Panel->GetChildrenCount() - 1));
			if (CurrentIndex == ClampedIndex)
			{
				return FUnrealMCPStatus::Ok();
			}
			PrepareTransactional(Panel);
			Panel->ShiftChild(Index, Widget);
			return FUnrealMCPStatus::Ok();
		}

		if (!Panel->CanAddMoreChildren())
		{
			return FUnrealMCPStatus::Fail(TEXT("SlotOccupied"), FString::Printf(TEXT("Panel '%s' cannot accept another child"), *Panel->GetName()));
		}

		PrepareTransactional(Panel);
		UPanelSlot* NewSlot = bHasIndex ? Panel->InsertChildAt(Index, Widget) : Panel->AddChild(Widget);
		if (!NewSlot)
		{
			return FUnrealMCPStatus::Fail(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to add widget to panel '%s'"), *Panel->GetName()));
		}
		return FUnrealMCPStatus::Ok();
	}

	if (Cast<INamedSlotInterface>(Parent))
	{
		return FUnrealMCPStatus::Fail(TEXT("SlotRequired"), FString::Printf(TEXT("parent '%s' requires a slot name"), *Parent->GetName()));
	}
	return FUnrealMCPStatus::Fail(TEXT("NotAPanel"), FString::Printf(TEXT("Widget '%s' cannot host children"), *Parent->GetName()));
}
