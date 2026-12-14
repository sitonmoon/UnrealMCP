// Read-only Widget Blueprint health check (widget.validate).
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Algo/Sort.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/IUserListEntry.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ListViewBase.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Engine/Blueprint.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleValidate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 MaxIssues = 500;
	int32 Offset = 0;
	int32 Limit = 100;
	{
		struct FIntRange
		{
			const TCHAR* Name;
			int32 Min;
			int32 Max;
			int32 Default;
			int32* Value;
		};
		const FIntRange Ranges[] = {
			{TEXT("max_issues"), 1, 5000, 500, &MaxIssues},
			{TEXT("offset"), 0, MAX_int32, 0, &Offset},
			{TEXT("limit"), 0, 2000, 100, &Limit}};
		for (const FIntRange& Range : Ranges)
		{
			*Range.Value = Range.Default;
			if (!Params.IsValid() || !Params->HasField(Range.Name))
			{
				continue;
			}
			double Number = 0.0;
			if (!Params->TryGetNumberField(Range.Name, Number)
				|| !FMath::IsFinite(Number)
				|| Number != FMath::TruncToDouble(Number))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), Range.Name);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s must be an integer"), Range.Name),
					Details);
			}
			if (Number < Range.Min || Number > Range.Max)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), Range.Name);
				Details->SetNumberField(TEXT("min"), Range.Min);
				Details->SetNumberField(TEXT("max"), Range.Max);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(
						TEXT("%s must be from %d to %d"), Range.Name, Range.Min, Range.Max),
					Details);
			}
			*Range.Value = static_cast<int32>(Number);
		}
	}

	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	int32 InfoCount = 0;
	bool bTextChecks = false;
	int32 MaxTextDepth = 1;
	bool bListChecks = false;
	{
		FUnrealMCPResult TextError;
		if (!FUnrealMCPUtils::ReadBoolParam(
				Params, TEXT("text_checks"), false, bTextChecks, TextError)
			|| !FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_text_depth"), 1, 1, 4, MaxTextDepth, TextError)
			|| !FUnrealMCPUtils::ReadBoolParam(
				Params, TEXT("list_checks"), false, bListChecks, TextError))
		{
			return TextError;
		}
	}
	int32 Collected = 0;
	bool bScanTruncated = false;
	TArray<TSharedPtr<FJsonValue>> Issues;

	auto AddIssue = [&](
		const TCHAR* Severity,
		const TCHAR* IssueCode,
		const FString& WidgetName,
		const FString& AnimationName,
		const FString& PropertyName,
		const FString& Message,
		const TSharedPtr<FJsonObject>& Extra = nullptr)
	{
		if (Collected >= MaxIssues)
		{
			bScanTruncated = true;
			return;
		}
		++Collected;
		if (FCString::Strcmp(Severity, TEXT("error")) == 0)
		{
			++ErrorCount;
		}
		else if (FCString::Strcmp(Severity, TEXT("warning")) == 0)
		{
			++WarningCount;
		}
		else
		{
			++InfoCount;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("severity"), Severity);
		Row->SetStringField(TEXT("code"), IssueCode);
		if (!WidgetName.IsEmpty())
		{
			Row->SetStringField(TEXT("widget"), WidgetName);
		}
		if (!AnimationName.IsEmpty())
		{
			Row->SetStringField(TEXT("animation"), AnimationName);
		}
		if (!PropertyName.IsEmpty())
		{
			Row->SetStringField(TEXT("property"), PropertyName);
		}
		Row->SetStringField(TEXT("message"), Message);
		if (Extra.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Extra->Values)
			{
				Row->SetField(Pair.Key, Pair.Value);
			}
		}
		Issues.Add(MakeShareable(new FJsonValueObject(Row)));
	};

	bool bInheritedTree = false;
	UWidgetBlueprint* OwnerBlueprint =
		FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInheritedTree);
	UWidgetBlueprint* TreeOwner = OwnerBlueprint ? OwnerBlueprint : WidgetBlueprint;
	UWidgetTree* Tree = TreeOwner ? TreeOwner->WidgetTree : nullptr;
	UClass* GeneratedClass = WidgetBlueprint->GeneratedClass;

	TArray<UWidget*> TreeWidgets;
	if (Tree && Tree->RootWidget)
	{
		TFunction<void(UWidget*)> Visit = [&](UWidget* Widget)
		{
			if (!Widget)
			{
				return;
			}
			TreeWidgets.Add(Widget);
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
				{
					Visit(Panel->GetChildAt(Index));
				}
			}
		};
		Visit(Tree->RootWidget);
	}
	else
	{
		AddIssue(
			TEXT("warning"),
			TEXT("EmptyTree"),
			FString(),
			FString(),
			FString(),
			TEXT("The WidgetTree has no root widget"));
	}

	UClass* ParentClass = WidgetBlueprint->ParentClass;
	if (ParentClass)
	{
		for (TFieldIterator<FObjectPropertyBase> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FObjectPropertyBase* Property = *It;
			const bool bBindWidget = Property->HasMetaData(TEXT("BindWidget"))
				|| Property->HasMetaData(TEXT("BindWidgetOptional"));
			if (!bBindWidget || !Property->PropertyClass
				|| !Property->PropertyClass->IsChildOf(UWidget::StaticClass()))
			{
				continue;
			}
			const bool bOptional = Property->HasMetaData(TEXT("BindWidgetOptional"))
				|| Property->HasMetaData(TEXT("OptionalWidget"))
				|| Property->GetBoolMetaData(TEXT("OptionalWidget"));
			UWidget* Found = FUnrealMCPUtils::FindWidgetInTree(TreeOwner, Property->GetName());
			if (!Found)
			{
				if (!bOptional)
				{
					AddIssue(
						TEXT("error"),
						TEXT("MissingRequiredWidget"),
						Property->GetName(),
						FString(),
						FString(),
						FString::Printf(
							TEXT("BindWidget property '%s' has no matching widget in the tree"),
							*Property->GetName()));
				}
				continue;
			}
			if (!Found->IsA(Property->PropertyClass))
			{
				AddIssue(
					TEXT("error"),
					TEXT("RequiredWidgetTypeMismatch"),
					Property->GetName(),
					FString(),
					FString(),
					FString::Printf(
						TEXT("BindWidget property '%s' expects %s but the widget is %s"),
						*Property->GetName(),
						*Property->PropertyClass->GetName(),
						*Found->GetClass()->GetName()));
			}
		}

		for (TFieldIterator<FObjectPropertyBase> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FObjectPropertyBase* Property = *It;
			const bool bBindAnim = Property->HasMetaData(TEXT("BindWidgetAnim"))
				|| Property->HasMetaData(TEXT("BindWidgetAnimOptional"));
			if (!bBindAnim || !Property->PropertyClass
				|| !Property->PropertyClass->IsChildOf(UWidgetAnimation::StaticClass()))
			{
				continue;
			}
			bool bPresent = false;
			for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
			{
				if (Animation && Animation->GetFName() == Property->GetFName())
				{
					bPresent = true;
					break;
				}
			}
			if (!bPresent && !Property->HasMetaData(TEXT("BindWidgetAnimOptional")))
			{
				AddIssue(
					TEXT("error"),
					TEXT("MissingRequiredAnimation"),
					FString(),
					Property->GetName(),
					FString(),
					FString::Printf(
						TEXT("BindWidgetAnim property '%s' has no matching animation"),
						*Property->GetName()));
			}
		}
	}

	if (GeneratedClass)
	{
		for (UWidget* Widget : TreeWidgets)
		{
			if (Widget->bIsVariable && !GeneratedClass->FindPropertyByName(Widget->GetFName()))
			{
				AddIssue(
					TEXT("warning"),
					TEXT("WidgetVariableMissing"),
					Widget->GetName(),
					FString(),
					FString(),
					FString::Printf(
						TEXT("Widget '%s' is a variable but the generated class has no matching property; compile the Widget Blueprint"),
						*Widget->GetName()));
			}
		}
	}
	else
	{
		AddIssue(
			TEXT("info"),
			TEXT("NoGeneratedClass"),
			FString(),
			FString(),
			FString(),
			TEXT("The Widget Blueprint has no generated class; function and variable checks were skipped"));
	}

	for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
	{
		const FString WidgetName = Binding.ObjectName;
		const FString PropertyName = Binding.PropertyName.ToString();
		UWidget* TargetWidget = FUnrealMCPUtils::FindWidgetInTree(TreeOwner, WidgetName);
		if (!TargetWidget)
		{
			AddIssue(
				TEXT("error"),
				TEXT("BindingWidgetMissing"),
				WidgetName,
				FString(),
				PropertyName,
				FString::Printf(TEXT("Binding target widget '%s' is not in the tree"), *WidgetName));
			continue;
		}

		const FName DelegateName(*(PropertyName + TEXT("Delegate")));
		FDelegateProperty* BindableProperty =
			FindFProperty<FDelegateProperty>(TargetWidget->GetClass(), DelegateName);
		FDelegateProperty* EventProperty =
			FindFProperty<FDelegateProperty>(TargetWidget->GetClass(), Binding.PropertyName);
		FDelegateProperty* DelegateProperty = BindableProperty ? BindableProperty : EventProperty;
		if (!DelegateProperty)
		{
			AddIssue(
				TEXT("error"),
				TEXT("BindingPropertyMissing"),
				WidgetName,
				FString(),
				PropertyName,
				FString::Printf(
					TEXT("Widget '%s' has no bindable delegate '%s'"),
					*WidgetName,
					*PropertyName));
			continue;
		}

		if (!Binding.SourcePath.IsEmpty())
		{
			FText ValidationError;
			if (!Binding.SourcePath.Validate(DelegateProperty, ValidationError))
			{
				AddIssue(
					TEXT("error"),
					TEXT("BindingSourceInvalid"),
					WidgetName,
					FString(),
					PropertyName,
					ValidationError.ToString());
			}
			continue;
		}

		FName FunctionName = Binding.FunctionName;
		if (Binding.Kind == EBindingKind::Function && Binding.MemberGuid.IsValid()
			&& WidgetBlueprint->SkeletonGeneratedClass)
		{
			const FName Resolved =
				WidgetBlueprint->GetFieldNameFromClassByGuid<UFunction>(
					WidgetBlueprint->SkeletonGeneratedClass, Binding.MemberGuid);
			if (!Resolved.IsNone())
			{
				FunctionName = Resolved;
			}
		}
		if (!GeneratedClass)
		{
			continue;
		}
		UFunction* Function = FunctionName.IsNone()
			? nullptr
			: GeneratedClass->FindFunctionByName(FunctionName, EIncludeSuperFlag::IncludeSuper);
		if (!Function)
		{
			AddIssue(
				TEXT("error"),
				TEXT("BindingFunctionMissing"),
				WidgetName,
				FString(),
				PropertyName,
				FString::Printf(
					TEXT("Binding function '%s' for widget '%s' does not exist"),
					*FunctionName.ToString(),
					*WidgetName));
			continue;
		}
		if (!Function->IsSignatureCompatibleWith(
				DelegateProperty->SignatureFunction,
				UFunction::GetDefaultIgnoredSignatureCompatibilityFlags() | CPF_ReturnParm))
		{
			AddIssue(
				TEXT("error"),
				TEXT("BindingSignatureMismatch"),
				WidgetName,
				FString(),
				PropertyName,
				FString::Printf(
					TEXT("Binding function '%s' does not match the delegate '%s' signature"),
					*FunctionName.ToString(),
					*PropertyName));
			continue;
		}
		if (BindableProperty && !Function->HasAnyFunctionFlags(FUNC_Const | FUNC_BlueprintPure))
		{
			AddIssue(
				TEXT("error"),
				TEXT("BindingFunctionNotPure"),
				WidgetName,
				FString(),
				PropertyName,
				FString::Printf(
					TEXT("Property binding function '%s' is not pure"),
					*FunctionName.ToString()));
		}
	}

	for (const UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (!Animation)
		{
			continue;
		}
		const TArray<FWidgetAnimationBinding>& AnimationBindings = Animation->GetBindings();
		if (AnimationBindings.Num() == 0)
		{
			AddIssue(
				TEXT("info"),
				TEXT("AnimationEmpty"),
				FString(),
				Animation->GetName(),
				FString(),
				TEXT("Animation has no widget bindings"));
			continue;
		}
		for (const FWidgetAnimationBinding& Binding : AnimationBindings)
		{
			UWidget* BoundWidget = nullptr;
			if (Binding.bIsRootWidget)
			{
				BoundWidget = Tree ? Tree->RootWidget : nullptr;
				if (BoundWidget && !Binding.WidgetName.IsNone()
					&& BoundWidget->GetFName() != Binding.WidgetName)
				{
					BoundWidget = nullptr;
				}
			}
			else
			{
				BoundWidget = FUnrealMCPUtils::FindWidgetInTree(
					TreeOwner, Binding.WidgetName.ToString());
			}
			if (!BoundWidget)
			{
				AddIssue(
					TEXT("error"),
					TEXT("AnimationWidgetMissing"),
					Binding.WidgetName.ToString(),
					Animation->GetName(),
					FString(),
					FString::Printf(
						TEXT("Animation '%s' binds missing widget '%s'"),
						*Animation->GetName(),
						*Binding.WidgetName.ToString()));
				continue;
			}
			if (!Binding.SlotWidgetName.IsNone() && !BoundWidget->Slot)
			{
				AddIssue(
					TEXT("warning"),
					TEXT("AnimationSlotMissing"),
					BoundWidget->GetName(),
					Animation->GetName(),
					FString(),
					FString::Printf(
						TEXT("Animation '%s' animates slot '%s' but widget '%s' has no panel slot"),
						*Animation->GetName(),
						*Binding.SlotWidgetName.ToString(),
						*BoundWidget->GetName()));
			}
		}
	}

	if (bTextChecks)
	{
		struct FTextSeen
		{
			FString Source;
			FString Owner;
		};
		TMap<FString, FTextSeen> SeenKeys;
		int32 TextWidgets = 0;
		TFunction<void(UWidgetBlueprint*, UWidget*, int32, const FString&)> VisitTexts;
		VisitTexts = [&](UWidgetBlueprint* OwnerBp, UWidget* Widget, int32 Depth,
			const FString& ParentPath)
		{
			if (!Widget || Collected >= MaxIssues || TextWidgets >= 2000)
			{
				return;
			}
			const FString Path = ParentPath.IsEmpty()
				? Widget->GetName()
				: ParentPath + TEXT("/") + Widget->GetName();
			FText Value;
			bool bIsText = false;
			if (UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
			{
				Value = TextBlock->GetText();
				bIsText = true;
			}
			else if (URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
			{
				Value = RichText->GetText();
				bIsText = true;
			}
			if (bIsText)
			{
				++TextWidgets;
				const FString Source = Value.ToString();
				const TSharedPtr<FJsonObject> Identity =
					FUnrealMCPUtils::TextIdentityToJson(Value);
				FString Namespace;
				FString Key;
				FString Table;
				bool bLocalized = false;
				bool bInvariant = false;
				if (Identity.IsValid())
				{
					Identity->TryGetStringField(TEXT("namespace"), Namespace);
					Identity->TryGetStringField(TEXT("key"), Key);
					Identity->TryGetStringField(TEXT("string_table"), Table);
					bLocalized = Identity->GetBoolField(TEXT("is_localized"));
					bInvariant = Identity->GetBoolField(TEXT("is_culture_invariant"));
				}
				bool bBound = false;
				if (OwnerBp)
				{
					for (const FDelegateEditorBinding& Binding : OwnerBp->Bindings)
					{
						if (Binding.ObjectName == Widget->GetName()
							&& Binding.PropertyName == FName(TEXT("Text")))
						{
							bBound = true;
							break;
						}
					}
				}
				TSharedPtr<FJsonObject> Extra = MakeShared<FJsonObject>();
				Extra->SetStringField(
					TEXT("owner"), OwnerBp ? OwnerBp->GetPathName() : FString());
				Extra->SetStringField(TEXT("widget_path"), Path);
				Extra->SetStringField(TEXT("text_namespace"), Namespace);
				Extra->SetStringField(TEXT("text_key"), Key);
				Extra->SetStringField(TEXT("string_table"), Table);
				Extra->SetBoolField(TEXT("is_localized"), bLocalized);
				if (Source.IsEmpty() && !bBound)
				{
					AddIssue(
						TEXT("warning"),
						TEXT("EmptyText"),
						Widget->GetName(),
						FString(),
						FString(),
						TEXT("Text widget has empty text"),
						Extra);
				}
				if (!Source.IsEmpty() && !bBound && !bLocalized && !bInvariant)
				{
					AddIssue(
						TEXT("warning"),
						TEXT("TextUnlocalized"),
						Widget->GetName(),
						FString(),
						FString(),
						TEXT("Text is not localized (no namespace/key or string table)"),
						Extra);
				}
				if (!Table.IsEmpty() && !Key.IsEmpty())
				{
					const UStringTable* TableAsset =
						LoadObject<UStringTable>(nullptr, *Table);
					FString SourceString;
					if (!TableAsset
						|| !TableAsset->GetStringTable()->GetSourceString(
							Key, SourceString))
					{
						AddIssue(
							TEXT("error"),
							TEXT("TextKeyNotFound"),
							Widget->GetName(),
							FString(),
							FString(),
							FString::Printf(
								TEXT("String table '%s' has no key '%s'"),
								*Table,
								*Key),
							Extra);
					}
				}
				if (!Key.IsEmpty())
				{
					const FString IdentityKey =
						Table + TEXT("|") + Namespace + TEXT("|") + Key;
					if (const FTextSeen* Existing = SeenKeys.Find(IdentityKey))
					{
						if (Existing->Source != Source)
						{
							AddIssue(
								TEXT("error"),
								TEXT("TextKeyConflict"),
								Widget->GetName(),
								FString(),
								FString(),
								FString::Printf(
									TEXT("Key '%s' is used with different source texts"),
									*Key),
								Extra);
						}
						else
						{
							AddIssue(
								TEXT("info"),
								TEXT("TextKeyShared"),
								Widget->GetName(),
								FString(),
								FString(),
								FString::Printf(TEXT("Key '%s' is reused"), *Key),
								Extra);
						}
					}
					else
					{
						FTextSeen Seen;
						Seen.Source = Source;
						Seen.Owner = OwnerBp ? OwnerBp->GetPathName() : FString();
						SeenKeys.Add(IdentityKey, Seen);
					}
				}
			}
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
				{
					VisitTexts(OwnerBp, Panel->GetChildAt(Index), Depth, Path);
				}
			}
			if (UUserWidget* Nested = Cast<UUserWidget>(Widget))
			{
				UWidgetBlueprint* NestedBp =
					FUnrealMCPUtils::GetUserWidgetBlueprint(Nested);
				if (NestedBp && NestedBp != OwnerBp && NestedBp->WidgetTree
					&& Depth < MaxTextDepth)
				{
					VisitTexts(
						NestedBp,
						NestedBp->WidgetTree->RootWidget,
						Depth + 1,
						Path);
				}
			}
		};
		if (Tree && Tree->RootWidget)
		{
			VisitTexts(TreeOwner, Tree->RootWidget, 0, FString());
		}
	}

	if (bListChecks && Tree && Tree->RootWidget)
	{
		TFunction<void(UWidget*)> VisitLists = [&](UWidget* Widget)
		{
			if (!Widget || Collected >= MaxIssues)
			{
				return;
			}
			if (UListViewBase* ListBase = Cast<UListViewBase>(Widget))
			{
				UClass* EntryClass = ListBase->GetEntryWidgetClass().Get();
				if (!EntryClass)
				{
					AddIssue(
						TEXT("warning"),
						TEXT("ListEntryClassMissing"),
						Widget->GetName(),
						FString(),
						FString(),
						FString::Printf(
							TEXT("List '%s' has no entry widget class"), *Widget->GetName()));
				}
				else if (!EntryClass->ImplementsInterface(UUserListEntry::StaticClass()))
				{
					TSharedPtr<FJsonObject> Extra = MakeShared<FJsonObject>();
					Extra->SetStringField(TEXT("entry_widget_class"), EntryClass->GetPathName());
					Extra->SetStringField(
						TEXT("required_interface"), TEXT("/Script/UMG.UserListEntry"));
					AddIssue(
						TEXT("error"),
						TEXT("ListEntryClassInvalid"),
						Widget->GetName(),
						FString(),
						FString(),
						FString::Printf(
							TEXT("Entry widget class '%s' does not implement UserListEntry"),
							*EntryClass->GetName()),
						Extra);
				}
			}
			if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
			{
				TArray<FName> SlotNames;
				NamedSlotHost->GetSlotNames(SlotNames);
				for (const FName& SlotName : SlotNames)
				{
					VisitLists(NamedSlotHost->GetContentForSlot(SlotName));
				}
			}
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
				{
					VisitLists(Panel->GetChildAt(Index));
				}
			}
		};
		VisitLists(Tree->RootWidget);
	}

	static const TMap<FString, int32> SeverityRank = {
		{TEXT("error"), 0}, {TEXT("warning"), 1}, {TEXT("info"), 2}};
	Algo::Sort(Issues, [](const TSharedPtr<FJsonValue>& Left, const TSharedPtr<FJsonValue>& Right)
	{
		const TSharedPtr<FJsonObject> A = Left->AsObject();
		const TSharedPtr<FJsonObject> B = Right->AsObject();
		const int32 RankA = SeverityRank.FindRef(A->GetStringField(TEXT("severity")));
		const int32 RankB = SeverityRank.FindRef(B->GetStringField(TEXT("severity")));
		if (RankA != RankB)
		{
			return RankA < RankB;
		}
		const FString CodeA = A->GetStringField(TEXT("code"));
		const FString CodeB = B->GetStringField(TEXT("code"));
		if (CodeA != CodeB)
		{
			return CodeA < CodeB;
		}
		const FString WidgetA = A->GetStringField(TEXT("widget"));
		const FString WidgetB = B->GetStringField(TEXT("widget"));
		if (WidgetA != WidgetB)
		{
			return WidgetA < WidgetB;
		}
		return A->GetStringField(TEXT("message")) < B->GetStringField(TEXT("message"));
	});

	const int32 Total = Issues.Num();
	const TArray<TSharedPtr<FJsonValue>> Page =
		FUnrealMCPUtils::PageJsonValues(Issues, Offset, Limit, nullptr);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(
		TEXT("parent_class"), ParentClass ? ParentClass->GetPathName() : FString());
	Payload->SetStringField(
		TEXT("generated_class"), GeneratedClass ? GeneratedClass->GetPathName() : FString());
	Payload->SetBoolField(TEXT("inherited_tree"), bInheritedTree);
	Payload->SetNumberField(TEXT("widget_count"), TreeWidgets.Num());
	Payload->SetArrayField(TEXT("issues"), Page);
	Payload->SetNumberField(TEXT("issues_total"), Total);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	Payload->SetNumberField(TEXT("errors"), ErrorCount);
	Payload->SetNumberField(TEXT("warnings"), WarningCount);
	Payload->SetNumberField(TEXT("infos"), InfoCount);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), bScanTruncated ? TEXT("issues") : FString());
	return FUnrealMCPResult::Ok(Payload);
}
