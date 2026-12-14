#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/IUserListEntry.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/BackgroundBlur.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/ExpandableArea.h"
#include "Components/InputKeySelector.h"
#include "Components/ListView.h"
#include "Components/ListViewBase.h"
#include "Components/MenuAnchor.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/RichTextBlockDecorator.h"
#include "Components/TextBlock.h"
#include "Components/Throbber.h"
#include "Components/TileView.h"
#include "Components/TreeView.h"
#include "Components/Widget.h"
#include "Components/SlateWrapperTypes.h"
#include "Engine/DataTable.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "RenderingThread.h"
#include "ScopedTransaction.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/SlateBrush.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

namespace _WidgetHandler
{
	const int32 MaxNestedDepth = 8;

#if WITH_EDITORONLY_DATA
	void SynchronizeWidgetAccessibleData(UWidget* Widget)
	{
		if (!Widget)
		{
			return;
		}
		const FObjectProperty* DataProperty = FindFProperty<FObjectProperty>(
			UWidget::StaticClass(), TEXT("AccessibleWidgetData"));
		if (!DataProperty || !DataProperty->PropertyClass)
		{
			return;
		}
		UObject* DataObject = DataProperty->GetObjectPropertyValue_InContainer(Widget);
		if (!Widget->bOverrideAccessibleDefaults)
		{
			DataProperty->SetObjectPropertyValue_InContainer(Widget, nullptr);
			return;
		}
		if (!DataObject || DataObject->GetClass() != DataProperty->PropertyClass)
		{
			DataObject = NewObject<UObject>(Widget, DataProperty->PropertyClass);
		}
		USlateAccessibleWidgetData* Data = static_cast<USlateAccessibleWidgetData*>(DataObject);
		Data->bCanChildrenBeAccessible = Widget->bCanChildrenBeAccessible;
		Data->AccessibleBehavior = Widget->AccessibleBehavior;
		Data->AccessibleText = Widget->AccessibleText;
		Data->AccessibleTextDelegate = Widget->AccessibleTextDelegate;
		Data->AccessibleSummaryBehavior = Widget->AccessibleSummaryBehavior;
		Data->AccessibleSummaryText = Widget->AccessibleSummaryText;
		Data->AccessibleSummaryTextDelegate = Widget->AccessibleSummaryTextDelegate;
		DataProperty->SetObjectPropertyValue_InContainer(Widget, Data);
	}
#endif

	bool ReadSafeAreaOverride(
		const TSharedPtr<FJsonObject>& Params,
		int32 Width,
		int32 Height,
		FMargin& OutMargin,
		bool& bOutHasOverride,
		FString& OutError)
	{
		bOutHasOverride = false;
		if (!Params.IsValid() || !Params->HasField(TEXT("safe_area")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> Object =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("safe_area"));
		auto ReadRatio = [&](const TCHAR* Key, double& OutValue) -> bool
		{
			if (!Object.IsValid() || !Object->TryGetNumberField(Key, OutValue)
				|| !FMath::IsFinite(OutValue) || OutValue < 0.0 || OutValue > 1.0)
			{
				OutError = FString::Printf(TEXT("safe_area.%s must be a finite number from 0 to 1"), Key);
				return false;
			}
			return true;
		};
		double Left = 0.0;
		double Top = 0.0;
		double Right = 0.0;
		double Bottom = 0.0;
		if (!ReadRatio(TEXT("left"), Left) || !ReadRatio(TEXT("top"), Top)
			|| !ReadRatio(TEXT("right"), Right) || !ReadRatio(TEXT("bottom"), Bottom))
		{
			return false;
		}
		OutMargin = FMargin(
			Left * Width,
			Top * Height,
			Right * Width,
			Bottom * Height);
		bOutHasOverride = true;
		return true;
	}

	// Stock UE 4.27 exposes CustomSafeZone on FSlateApplicationBase.
	// Some source forks add a separate UserCustomSafeZone API; use the stock one.
	struct FUserSafeZoneGuard
	{
		bool bActive = false;
		bool bHadPrevious = false;
		FMargin Previous;

		explicit FUserSafeZoneGuard(const FMargin* Override)
		{
			if (!Override || !FSlateApplication::IsInitialized())
			{
				return;
			}
			bActive = true;
			bHadPrevious = FSlateApplication::Get().IsCustomSafeZoneSet();
			if (bHadPrevious)
			{
				Previous = FSlateApplication::Get().GetCustomSafeZone();
			}
			FSlateApplication::Get().SetCustomSafeZone(*Override);
			FCoreDelegates::OnSafeFrameChangedEvent.Broadcast();
		}

		~FUserSafeZoneGuard()
		{
			if (!bActive || !FSlateApplication::IsInitialized())
			{
				return;
			}
			if (bHadPrevious)
			{
				FSlateApplication::Get().SetCustomSafeZone(Previous);
			}
			else
			{
				FSlateApplication::Get().ResetCustomSafeZone();
			}
			FCoreDelegates::OnSafeFrameChangedEvent.Broadcast();
		}
	};

	void CollectArrangedGeometry(
		const TSharedRef<SWidget>& Root,
		const FGeometry& RootGeometry,
		TMap<const SWidget*, FGeometry>& OutGeometry)
	{
		TFunction<void(const TSharedRef<SWidget>&, const FGeometry&)> Visit =
			[&](const TSharedRef<SWidget>& Widget, const FGeometry& Geometry)
		{
			OutGeometry.Add(&Widget.Get(), Geometry);
			FArrangedChildren Children(EVisibility::All);
			Widget->ArrangeChildren(Geometry, Children);
			for (int32 Index = 0; Index < Children.Num(); ++Index)
			{
				const FArrangedWidget& Child = Children[Index];
				Visit(Child.Widget, Child.Geometry);
			}
		};
		Visit(Root, RootGeometry);
	}

	struct FDesignerRow
	{
		UWidget* Widget = nullptr;
		UWidget* Parent = nullptr;
		FString TreePath;
		FString Owner;
		int32 Depth = 0;
		bool bNested = false;
		FString ListEntryOf;
		int32 ListEntryIndex = INDEX_NONE;
		int32 ListItemIndex = INDEX_NONE;
	};

	void WalkDesignerWidgetsFrom(
		UWidget* StartWidget,
		UWidget* StartParent,
		const FString& StartPrefix,
		int32 StartDepth,
		bool bExpandNested,
		int32 MaxNesting,
		int32 MaxWidgets,
		const FString& RootOwner,
		TArray<FDesignerRow>& OutRows,
		int32& InOutCount,
		bool& bOutTruncated,
		FString& OutStoppedReason,
		double DeadlineSeconds = 0.0)
	{
		TSet<UUserWidget*> Stack;

		TFunction<void(UWidget*, UWidget*, const FString&, int32, int32, bool, const FString&)> Visit =
			[&](UWidget* Widget, UWidget* Parent, const FString& Prefix, int32 Depth, int32 Nesting,
				bool bNested, const FString& Owner)
		{
			if (!Widget || bOutTruncated)
			{
				return;
			}
			if (DeadlineSeconds > 0.0 && FPlatformTime::Seconds() >= DeadlineSeconds)
			{
				bOutTruncated = true;
				OutStoppedReason = TEXT("time");
				return;
			}
			if (InOutCount >= MaxWidgets)
			{
				bOutTruncated = true;
				OutStoppedReason = TEXT("max_widgets");
				return;
			}
			const FString TreePath = Prefix.IsEmpty()
				? Widget->GetName()
				: Prefix + TEXT("/") + Widget->GetName();
			FDesignerRow& Row = OutRows.AddDefaulted_GetRef();
			Row.Widget = Widget;
			Row.Parent = Parent;
			Row.TreePath = TreePath;
			Row.Owner = Owner;
			Row.Depth = Depth;
			Row.bNested = bNested;
			++InOutCount;

			if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
			{
				TArray<FName> SlotNames;
				NamedSlotHost->GetSlotNames(SlotNames);
				for (const FName& SlotName : SlotNames)
				{
					if (UWidget* SlotContent = NamedSlotHost->GetContentForSlot(SlotName))
					{
						Visit(SlotContent, Widget, TreePath, Depth + 1, Nesting, bNested, Owner);
					}
				}
			}

			if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 ChildIndex = 0; ChildIndex < Panel->GetChildrenCount(); ++ChildIndex)
				{
					Visit(Panel->GetChildAt(ChildIndex), Widget, TreePath, Depth + 1, Nesting, bNested, Owner);
				}
			}

			if (bExpandNested && Nesting < MaxNesting)
			{
				UUserWidget* NestedUser = Cast<UUserWidget>(Widget);
				if (NestedUser && NestedUser->WidgetTree && NestedUser->WidgetTree->RootWidget
					&& !Stack.Contains(NestedUser))
				{
					UWidgetBlueprint* NestedBlueprint = FUnrealMCPUtils::GetUserWidgetBlueprint(NestedUser);
					const FString NestedOwner = NestedBlueprint
						? NestedBlueprint->GetPathName()
						: (NestedUser->GetClass() ? NestedUser->GetClass()->GetPathName() : Owner);
					Stack.Add(NestedUser);
					Visit(
						NestedUser->WidgetTree->RootWidget,
						NestedUser,
						TreePath,
						Depth + 1,
						Nesting + 1,
						true,
						NestedOwner);
					Stack.Remove(NestedUser);
				}
			}
		};

		Visit(StartWidget, StartParent, StartPrefix, StartDepth, 0, false, RootOwner);
	}

	void WalkDesignerWidgets(
		UUserWidget* RootUserWidget,
		bool bExpandNested,
		int32 MaxNesting,
		int32 MaxWidgets,
		TArray<FDesignerRow>& OutRows,
		bool& bOutTruncated,
		FString& OutStoppedReason,
		double DeadlineSeconds = 0.0)
	{
		OutRows.Reset();
		bOutTruncated = false;
		OutStoppedReason.Reset();
		if (!RootUserWidget || !RootUserWidget->WidgetTree)
		{
			return;
		}
		const FString RootOwner = RootUserWidget->GetClass()
			? RootUserWidget->GetClass()->GetPathName()
			: FString();
		int32 Count = 0;
		WalkDesignerWidgetsFrom(
			RootUserWidget->WidgetTree->RootWidget,
			nullptr,
			FString(),
			0,
			bExpandNested,
			MaxNesting,
			MaxWidgets,
			RootOwner,
			OutRows,
			Count,
			bOutTruncated,
			OutStoppedReason,
			DeadlineSeconds);
	}

	bool ResolveDesignerTreePath(
		UUserWidget* RootUserWidget,
		const FString& Requested,
		FDesignerRow& OutRow,
		bool& bOutFound)
	{
		bOutFound = false;
		if (Requested.IsEmpty() || !RootUserWidget)
		{
			return false;
		}
		TArray<FDesignerRow> Rows;
		bool bTruncated = false;
		FString StoppedReason;
		WalkDesignerWidgets(RootUserWidget, true, MaxNestedDepth, 5000, Rows, bTruncated, StoppedReason);
		for (const FDesignerRow& Row : Rows)
		{
			if (!Row.Widget)
			{
				continue;
			}
			if (Row.TreePath.Equals(Requested, ESearchCase::IgnoreCase)
				|| Row.Widget->GetPathName().Equals(Requested, ESearchCase::IgnoreCase))
			{
				OutRow = Row;
				bOutFound = true;
				return true;
			}
		}
		for (const FDesignerRow& Row : Rows)
		{
			if (Row.Widget && Row.Widget->GetName().Equals(Requested, ESearchCase::IgnoreCase))
			{
				OutRow = Row;
				bOutFound = true;
				return true;
			}
		}
		return false;
	}

	const TArray<FString>& WidgetFieldNames()
	{
		static const TArray<FString> Names = {
			TEXT("name"),
			TEXT("class"),
			TEXT("parent"),
			TEXT("index"),
			TEXT("slot_class"),
			TEXT("slot_name"),
			TEXT("is_variable"),
			TEXT("is_root"),
			TEXT("inherited"),
			TEXT("owner"),
			TEXT("nested"),
			TEXT("tree_path"),
			TEXT("locked"),
			TEXT("hidden"),
			TEXT("visibility"),
			TEXT("circular"),
		};
		return Names;
	}

	const TArray<FString>& LayoutReportFieldNames()
	{
		static const TArray<FString> Names = {
			TEXT("name"),
			TEXT("class"),
			TEXT("path"),
			TEXT("tree_path"),
			TEXT("parent"),
			TEXT("owner"),
			TEXT("nested"),
			TEXT("depth"),
			TEXT("is_enabled"),
			TEXT("visibility"),
			TEXT("position"),
			TEXT("desired_size"),
			TEXT("actual_size"),
			TEXT("overflow"),
			TEXT("geometry_source"),
			TEXT("text"),
			TEXT("hint"),
			TEXT("text_kind"),
			TEXT("text_overflow"),
			TEXT("slot_class"),
			TEXT("slot_layout"),
			TEXT("list"),
			TEXT("dynamic_entry_box"),
			TEXT("list_entry_of"),
			TEXT("list_entry_index"),
			TEXT("list_item_index"),
		};
		return Names;
	}

	TSharedPtr<FJsonObject> DynamicEntryBoxInfoToJson(UWidget* Widget)
	{
		UDynamicEntryBox* EntryBox = Cast<UDynamicEntryBox>(Widget);
		if (!EntryBox)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(
			TEXT("entry_widget_class"),
			EntryBox->GetEntryWidgetClass() ? EntryBox->GetEntryWidgetClass()->GetPathName() : FString());
		int32 PreviewEntries = 0;
#if WITH_EDITORONLY_DATA
		if (FIntProperty* PreviewProperty = FindFProperty<FIntProperty>(
				UDynamicEntryBox::StaticClass(), TEXT("NumDesignerPreviewEntries")))
		{
			PreviewEntries = PreviewProperty->GetPropertyValue_InContainer(EntryBox);
		}
#endif
		Json->SetNumberField(TEXT("num_designer_preview_entries"), PreviewEntries);
		Json->SetNumberField(TEXT("num_entries"), EntryBox->GetNumEntries());
		return Json;
	}

	TSharedPtr<FJsonObject> ListViewInfoToJson(UWidget* Widget)
	{
		UListViewBase* ListBase = Cast<UListViewBase>(Widget);
		if (!ListBase)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const FString Kind = Cast<UTreeView>(Widget)
			? TEXT("tree")
			: (Cast<UTileView>(Widget)
				? TEXT("tile")
				: (Cast<UListView>(Widget) ? TEXT("list") : TEXT("list_base")));
		Json->SetStringField(TEXT("kind"), Kind);
		UClass* EntryClass = ListBase->GetEntryWidgetClass().Get();
		Json->SetStringField(
			TEXT("entry_widget_class"),
			EntryClass ? EntryClass->GetPathName() : FString());
		Json->SetBoolField(
			TEXT("entry_implements_user_list_entry"),
			EntryClass && EntryClass->ImplementsInterface(UUserListEntry::StaticClass()));
		int32 PreviewEntries = 0;
#if WITH_EDITORONLY_DATA
		if (FIntProperty* PreviewProperty = FindFProperty<FIntProperty>(
				UListViewBase::StaticClass(), TEXT("NumDesignerPreviewEntries")))
		{
			PreviewEntries = PreviewProperty->GetPropertyValue_InContainer(ListBase);
		}
#endif
		Json->SetNumberField(TEXT("num_designer_preview_entries"), PreviewEntries);
		if (const UListView* List = Cast<UListView>(Widget))
		{
			Json->SetNumberField(TEXT("num_items"), List->GetNumItems());
			Json->SetNumberField(
				TEXT("selected_index"),
				List->GetSelectedItem()
					? List->GetListItems().IndexOfByKey(List->GetSelectedItem())
					: INDEX_NONE);
		}
		Json->SetNumberField(
			TEXT("displayed_entries"), ListBase->GetDisplayedEntryWidgets().Num());
		Json->SetBoolField(
			TEXT("entries_generated"), ListBase->GetDisplayedEntryWidgets().Num() > 0);
		return Json;
	}

	FUnrealMCPResult FailProperty(const FString& Error, const TCHAR* FallbackCode)
	{
		if (Error.Contains(TEXT("not editable")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotEditable"), Error);
		}
		if (Error.Contains(TEXT("ambiguous")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (Error.Contains(TEXT("not found")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
		if (Error.Contains(TEXT("cannot be null")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		return FUnrealMCPResult::Error(FallbackCode, Error);
	}

	bool EditableProperties(const UObject* Object, TSharedPtr<FJsonObject>& OutJson, FString& OutError)
	{
		if (!Object)
		{
			OutJson = MakeShared<FJsonObject>();
			return true;
		}
		return FUnrealMCPUtils::EditableObjectToJson(Object, OutJson, OutError);
	}

	struct ListCursor
	{
		int32 Offset = 0;
		int32 Limit = 0;
		int32 Index = 0;
	};

	struct ListState
	{
		bool bExpandNested = false;
		bool bInherited = false;
		bool bDetail = false;
		FString NameFilter;
		FString ClassFilter;
		FString VisibilityFilter;
		FString OwnerPath;
		FString PathPrefix;
		bool bNested = false;
		int32 Depth = 0;
		TSet<FString>* VisitedAssets = nullptr;
		TSet<UWidget*>* VisitedWidgets = nullptr;
		ListCursor* Cursor = nullptr;
		double Deadline = 0.0;
		bool* bStopped = nullptr;
	};

	const TCHAR* VisibilityName(ESlateVisibility Visibility)
	{
		switch (Visibility)
		{
		case ESlateVisibility::Collapsed: return TEXT("collapsed");
		case ESlateVisibility::Hidden: return TEXT("hidden");
		case ESlateVisibility::HitTestInvisible: return TEXT("hit_test_invisible");
		case ESlateVisibility::SelfHitTestInvisible: return TEXT("self_hit_test_invisible");
		default: return TEXT("visible");
		}
	}

	TSharedPtr<FJsonObject> WidgetToJson(
		UWidget* Widget,
		UWidget* Parent,
		int32 Index,
		const FString& SlotName,
		bool bRoot,
		const ListState& State,
		bool bCircular,
		const FUnrealMCPJsonFieldSet* Fields = nullptr)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Widget)
		{
			return Json;
		}

		auto SetString = [&Json, Fields](const TCHAR* Key, const FString& Value)
		{
			if (!Fields || Fields->Matches(Key))
			{
				Json->SetStringField(Key, Value);
			}
		};
		auto SetNumber = [&Json, Fields](const TCHAR* Key, double Value)
		{
			if (!Fields || Fields->Matches(Key))
			{
				Json->SetNumberField(Key, Value);
			}
		};
		auto SetBool = [&Json, Fields](const TCHAR* Key, bool bValue)
		{
			if (!Fields || Fields->Matches(Key))
			{
				Json->SetBoolField(Key, bValue);
			}
		};

		const FString TreePath = State.PathPrefix.IsEmpty() ? Widget->GetName() : State.PathPrefix + TEXT("/") + Widget->GetName();
		SetString(TEXT("name"), Widget->GetName());
		SetString(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
		SetString(TEXT("parent"), Parent ? Parent->GetName() : FString());
		SetNumber(TEXT("index"), Index);
		SetString(TEXT("slot_class"), Widget->Slot && Widget->Slot->GetClass() ? Widget->Slot->GetClass()->GetPathName() : FString());
		SetString(TEXT("slot_name"), SlotName);
		SetBool(TEXT("is_variable"), Widget->bIsVariable != 0);
		SetBool(TEXT("is_root"), bRoot);
		SetBool(TEXT("inherited"), State.bInherited);
		SetString(TEXT("owner"), State.OwnerPath);
		SetBool(TEXT("nested"), State.bNested);
		SetString(TEXT("tree_path"), TreePath);
		SetBool(TEXT("locked"), Widget->IsLockedInDesigner());
		SetBool(TEXT("hidden"), Widget->bHiddenInDesigner != 0);
		SetString(TEXT("visibility"), VisibilityName(Widget->GetVisibility()));
		if (State.bDetail)
		{
			TSharedPtr<FJsonObject> SlotJson;
			FString SlotError;
			if (Widget->Slot && !FUnrealMCPUtils::EditableObjectToJson(Widget->Slot, SlotJson, SlotError))
			{
				Json->SetStringField(TEXT("slot_error"), SlotError);
			}
			Json->SetObjectField(
				TEXT("slot"), SlotJson.IsValid() ? SlotJson : MakeShared<FJsonObject>());
		}
		if (bCircular)
		{
			SetBool(TEXT("circular"), true);
		}
		return Json;
	}

	bool MatchesListFilters(UWidget* Widget, const ListState& State, const FString& TreePath)
	{
		if (!Widget)
		{
			return false;
		}
		if (!State.NameFilter.IsEmpty()
			&& !Widget->GetName().Contains(State.NameFilter, ESearchCase::IgnoreCase)
			&& !TreePath.Contains(State.NameFilter, ESearchCase::IgnoreCase))
		{
			return false;
		}
		if (!State.ClassFilter.IsEmpty())
		{
			const FString ClassName = Widget->GetClass() ? Widget->GetClass()->GetName() : FString();
			const FString ClassPath = Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString();
			if (!ClassName.Contains(State.ClassFilter, ESearchCase::IgnoreCase)
				&& !ClassPath.Contains(State.ClassFilter, ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		if (!State.VisibilityFilter.IsEmpty()
			&& !FString(VisibilityName(Widget->GetVisibility()))
				.Equals(State.VisibilityFilter, ESearchCase::IgnoreCase))
		{
			return false;
		}
		return true;
	}

	void AppendWidgetTree(
		UWidget* Widget,
		UWidget* Parent,
		int32 Index,
		const FString& SlotName,
		bool bRoot,
		ListState State,
		TArray<TSharedPtr<FJsonValue>>& OutWidgets,
		const FUnrealMCPJsonFieldSet* Fields = nullptr)
	{
		if (!Widget || !State.VisitedWidgets || State.VisitedWidgets->Contains(Widget))
		{
			return;
		}
		if (State.bStopped && *State.bStopped)
		{
			return;
		}
		if (State.Deadline > 0.0 && FPlatformTime::Seconds() > State.Deadline)
		{
			if (State.bStopped)
			{
				*State.bStopped = true;
			}
			return;
		}
		State.VisitedWidgets->Add(Widget);

		const FString TreePath = State.PathPrefix.IsEmpty() ? Widget->GetName() : State.PathPrefix + TEXT("/") + Widget->GetName();
		const bool bMatches = MatchesListFilters(Widget, State, TreePath);
		int32 RowIndex = 0;
		bool bInPage = true;
		if (State.Cursor && bMatches)
		{
			RowIndex = State.Cursor->Index++;
			bInPage = RowIndex >= State.Cursor->Offset
				&& (State.Cursor->Limit <= 0 || RowIndex < State.Cursor->Offset + State.Cursor->Limit);
		}

		UWidgetBlueprint* NestedBlueprint = nullptr;
		bool bCircular = false;
		if (State.bExpandNested)
		{
			NestedBlueprint = FUnrealMCPUtils::GetUserWidgetBlueprint(Widget);
			if (NestedBlueprint)
			{
				if (State.VisitedAssets && State.VisitedAssets->Contains(NestedBlueprint->GetPathName()))
				{
					bCircular = true;
					NestedBlueprint = nullptr;
				}
				else if (State.Depth >= MaxNestedDepth)
				{
					NestedBlueprint = nullptr;
				}
			}
		}

		if (bMatches && bInPage)
		{
			OutWidgets.Add(MakeShareable(new FJsonValueObject(WidgetToJson(Widget, Parent, Index, SlotName, bRoot, State, bCircular, Fields))));
		}

		if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			NamedSlotHost->GetSlotNames(SlotNames);
			for (const FName& NamedSlot : SlotNames)
			{
				if (UWidget* Content = NamedSlotHost->GetContentForSlot(NamedSlot))
				{
					AppendWidgetTree(Content, Widget, INDEX_NONE, NamedSlot.ToString(), false, State, OutWidgets, Fields);
				}
			}
		}

		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 ChildIndex = 0; ChildIndex < Panel->GetChildrenCount(); ++ChildIndex)
			{
				AppendWidgetTree(Panel->GetChildAt(ChildIndex), Widget, ChildIndex, FString(), false, State, OutWidgets, Fields);
			}
		}

		if (NestedBlueprint && NestedBlueprint->WidgetTree && NestedBlueprint->WidgetTree->RootWidget && State.VisitedAssets)
		{
			State.VisitedAssets->Add(NestedBlueprint->GetPathName());
			ListState NestedState = State;
			NestedState.bNested = true;
			NestedState.OwnerPath = NestedBlueprint->GetPathName();
			NestedState.PathPrefix = TreePath;
			NestedState.Depth = State.Depth + 1;
			AppendWidgetTree(NestedBlueprint->WidgetTree->RootWidget, nullptr, INDEX_NONE, FString(), true, NestedState, OutWidgets, Fields);
		}
	}

	void CollectWidgets(
		UWidgetBlueprint* WidgetBlueprint,
		TArray<TSharedPtr<FJsonValue>>& OutWidgets,
		bool bExpandNested,
		bool bInherited,
		const FString& OwnerPath,
		const FUnrealMCPJsonFieldSet* Fields = nullptr,
		int32 Offset = 0,
		int32 Limit = 0,
		int32* OutTotal = nullptr,
		bool* OutTruncated = nullptr,
		double MaxSeconds = 0.0,
		bool* OutScanStopped = nullptr,
		bool bDetail = false,
		const FString& NameFilter = FString(),
		const FString& ClassFilter = FString(),
		const FString& VisibilityFilter = FString())
	{
		OutWidgets.Reset();
		ListCursor Cursor;
		Cursor.Offset = FMath::Max(0, Offset);
		Cursor.Limit = FMath::Max(0, Limit);
		if (OutTotal)
		{
			*OutTotal = 0;
		}
		if (OutTruncated)
		{
			*OutTruncated = false;
		}
		if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
		{
			return;
		}

		TSet<FString> VisitedAssets;
		TSet<UWidget*> VisitedWidgets;
		VisitedAssets.Add(WidgetBlueprint->GetPathName());
		ListState State;
		State.bExpandNested = bExpandNested;
		State.bInherited = bInherited;
		State.bDetail = bDetail;
		State.NameFilter = NameFilter;
		State.ClassFilter = ClassFilter;
		State.VisibilityFilter = VisibilityFilter;
		State.OwnerPath = OwnerPath;
		State.VisitedAssets = &VisitedAssets;
		State.VisitedWidgets = &VisitedWidgets;
		State.Cursor = &Cursor;
		bool bScanStopped = false;
		State.bStopped = &bScanStopped;
		State.Deadline = MaxSeconds > 0.0 ? FPlatformTime::Seconds() + MaxSeconds : 0.0;
		AppendWidgetTree(WidgetBlueprint->WidgetTree->RootWidget, nullptr, INDEX_NONE, FString(), true, State, OutWidgets, Fields);
		if (OutScanStopped)
		{
			*OutScanStopped = bScanStopped;
		}
		if (OutTotal)
		{
			*OutTotal = Cursor.Index;
		}
		if (OutTruncated)
		{
			*OutTruncated = bScanStopped
				|| (Cursor.Limit > 0 && Cursor.Index > Cursor.Offset + Cursor.Limit);
		}
	}

	TSharedPtr<FJsonObject> FindWidgetInTree(
		UWidget* Widget,
		UWidget* Parent,
		int32 Index,
		const FString& SlotName,
		bool bRoot,
		const ListState& State,
		TSet<UWidget*>& Visited,
		const FString& Name)
	{
		if (!Widget || Visited.Contains(Widget))
		{
			return nullptr;
		}
		Visited.Add(Widget);
		if (Widget->GetName() == Name)
		{
			return WidgetToJson(Widget, Parent, Index, SlotName, bRoot, State, false);
		}
		if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			NamedSlotHost->GetSlotNames(SlotNames);
			for (const FName& NamedSlot : SlotNames)
			{
				if (UWidget* Content = NamedSlotHost->GetContentForSlot(NamedSlot))
				{
					if (TSharedPtr<FJsonObject> Found = FindWidgetInTree(
						Content, Widget, INDEX_NONE, NamedSlot.ToString(), false, State, Visited, Name))
					{
						return Found;
					}
				}
			}
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 ChildIndex = 0; ChildIndex < Panel->GetChildrenCount(); ++ChildIndex)
			{
				if (TSharedPtr<FJsonObject> Found = FindWidgetInTree(
					Panel->GetChildAt(ChildIndex), Widget, ChildIndex, FString(), false, State, Visited, Name))
				{
					return Found;
				}
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> FindWidgetJson(UWidgetBlueprint* WidgetBlueprint, const FString& Name)
	{
		if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
		{
			return nullptr;
		}
		TSet<UWidget*> Visited;
		ListState State;
		State.bExpandNested = false;
		State.bInherited = false;
		State.OwnerPath = WidgetBlueprint->GetPathName();
		State.VisitedAssets = nullptr;
		State.VisitedWidgets = &Visited;
		State.Cursor = nullptr;
		return FindWidgetInTree(
			WidgetBlueprint->WidgetTree->RootWidget,
			nullptr,
			INDEX_NONE,
			FString(),
			true,
			State,
			Visited,
			Name);
	}

	TSharedPtr<FJsonObject> WidgetResult(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
	{
		TSharedPtr<FJsonObject> Payload = FindWidgetJson(WidgetBlueprint, Widget ? Widget->GetName() : FString());
		if (!Payload.IsValid())
		{
			const bool bRoot = Widget && WidgetBlueprint && WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->RootWidget == Widget;
			ListState State;
			State.OwnerPath = WidgetBlueprint ? WidgetBlueprint->GetPathName() : FString();
			Payload = WidgetToJson(Widget, Widget ? Widget->GetParent() : nullptr, INDEX_NONE, FString(), bRoot, State, false);
		}
		return Payload;
	}

	void AddTreeOwner(TSharedPtr<FJsonObject> Payload, UWidgetBlueprint* WidgetBlueprint)
	{
		if (!Payload || !WidgetBlueprint)
		{
			return;
		}
		bool bInherited = false;
		UWidgetBlueprint* Owner = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInherited);
		Payload->SetStringField(TEXT("widget_tree_owner"), Owner ? Owner->GetPathName() : WidgetBlueprint->GetPathName());
		if (UWidgetBlueprint* Ancestor = FUnrealMCPUtils::FindAncestorWidgetTree(WidgetBlueprint))
		{
			Payload->SetBoolField(TEXT("parent_has_tree"), true);
			Payload->SetStringField(TEXT("parent_tree"), Ancestor->GetPathName());
		}
		else
		{
			Payload->SetBoolField(TEXT("parent_has_tree"), false);
		}
	}

	bool ClearNamedSlotContent(UWidgetTree* WidgetTree, UWidget* Content)
	{
		FName SlotName = NAME_None;
		UWidget* Host = FUnrealMCPUtils::FindNamedSlotHost(WidgetTree, Content, SlotName);
		if (!Host)
		{
			return false;
		}

		INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Host);
		if (!NamedSlotHost)
		{
			return false;
		}

		FUnrealMCPUtils::PrepareTransactional(Host);
		NamedSlotHost->SetContentForSlot(SlotName, nullptr);
		return true;
	}

	bool IsDescendantOf(UWidget* Ancestor, UWidget* Candidate)
	{
		if (!Ancestor || !Candidate || Ancestor == Candidate)
		{
			return false;
		}

		TArray<UWidget*> Descendants;
		UWidgetTree::GetChildWidgets(Ancestor, Descendants);
		return Descendants.Contains(Candidate);
	}

	bool DetachWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
	{
		UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
		if (WidgetTree->RootWidget == Widget)
		{
			FUnrealMCPUtils::PrepareTransactional(WidgetTree);
			WidgetTree->RootWidget = nullptr;
			return true;
		}
		if (UPanelWidget* Parent = Widget->GetParent())
		{
			FUnrealMCPUtils::PrepareTransactional(Parent);
			return Parent->RemoveChild(Widget);
		}
		return ClearNamedSlotContent(WidgetTree, Widget);
	}

	void RemoveBindingsFor(UWidgetBlueprint* WidgetBlueprint, const FString& ObjectName)
	{
		for (int32 BindingIndex = WidgetBlueprint->Bindings.Num() - 1; BindingIndex >= 0; --BindingIndex)
		{
			if (WidgetBlueprint->Bindings[BindingIndex].ObjectName == ObjectName)
			{
				WidgetBlueprint->Bindings.RemoveAt(BindingIndex);
			}
		}
	}

	UObject* ResolvePropertyObject(UWidget* Widget, bool bSlot, FString& OutCode, FString& OutError)
	{
		if (!bSlot)
		{
			return Widget;
		}
		if (!Widget->Slot)
		{
			OutCode = TEXT("SlotNotFound");
			OutError = FString::Printf(TEXT("Widget '%s' has no panel slot"), *Widget->GetName());
			return nullptr;
		}
		return Widget->Slot;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_widgets")) return HandleListWidgets(Params);
	if (Method == TEXT("get_widget")) return HandleGetWidget(Params);
	if (Method == TEXT("add_widget")) return HandleAddWidget(Params);
	if (Method == TEXT("remove_widget")) return HandleRemoveWidget(Params);
	if (Method == TEXT("rename_widget")) return HandleRenameWidget(Params);
	if (Method == TEXT("set_parent")) return HandleSetParent(Params);
	if (Method == TEXT("set_slot_layout")) return HandleSetSlotLayout(Params);
	if (Method == TEXT("apply_layout")) return HandleApplyLayout(Params);
	if (Method == TEXT("get_layout_report")) return HandleGetLayoutReport(Params);
	if (Method == TEXT("build")) return HandleBuild(Params);
	if (Method == TEXT("clear")) return HandleClear(Params);
	if (Method == TEXT("set_style")) return HandleSetStyle(Params);
	if (Method == TEXT("get_property")) return HandleGetProperty(Params);
	if (Method == TEXT("set_properties")) return HandleSetProperties(Params);
	if (Method == TEXT("set_properties_many")) return HandleSetPropertiesMany(Params);
	if (Method == TEXT("compile")) return HandleCompile(Params);
	if (Method == TEXT("set_variable")) return HandleSetVariable(Params);
	if (Method == TEXT("delete")) return HandleDelete(Params);
	if (Method == TEXT("list_animations")) return HandleListAnimations(Params);
	if (Method == TEXT("get_animation")) return HandleGetAnimation(Params);
	if (Method == TEXT("create_animation")) return HandleCreateAnimation(Params);
	if (Method == TEXT("rename_animation")) return HandleRenameAnimation(Params);
	if (Method == TEXT("delete_animation")) return HandleDeleteAnimation(Params);
	if (Method == TEXT("set_animation_range")) return HandleSetAnimationRange(Params);
	if (Method == TEXT("list_tracks")) return HandleListTracks(Params);
	if (Method == TEXT("get_keys")) return HandleGetKeys(Params);
	if (Method == TEXT("set_keys")) return HandleSetKeys(Params);
	if (Method == TEXT("set_key")) return HandleSetKey(Params);
	if (Method == TEXT("set_infinity")) return HandleSetInfinity(Params);
	if (Method == TEXT("remove_track")) return HandleRemoveTrack(Params);
	if (Method == TEXT("list_bindings")) return HandleListBindings(Params);
	if (Method == TEXT("list_bindable")) return HandleListBindable(Params);
	if (Method == TEXT("set_binding")) return HandleSetBinding(Params);
	if (Method == TEXT("create_binding")) return HandleCreateBinding(Params);
	if (Method == TEXT("clear_binding")) return HandleClearBinding(Params);
	if (Method == TEXT("list_required")) return HandleListRequired(Params);
	if (Method == TEXT("list_properties")) return HandleListProperties(Params);
	if (Method == TEXT("validate")) return HandleValidate(Params);
	if (Method == TEXT("export")) return HandleExport(Params);
	if (Method == TEXT("wrap")) return HandleWrap(Params);
	if (Method == TEXT("replace")) return HandleReplace(Params);
	if (Method == TEXT("replace_with_child")) return HandleReplaceWithChild(Params);
	if (Method == TEXT("duplicate")) return HandleDuplicate(Params);
	if (Method == TEXT("list_classes")) return HandleListClasses(Params);
	if (Method == TEXT("list_texts")) return HandleListTexts(Params);
	if (Method == TEXT("get_category")) return HandleGetCategory(Params);
	if (Method == TEXT("set_category")) return HandleSetCategory(Params);
	if (Method == TEXT("list_slots")) return HandleListSlots(Params);
	if (Method == TEXT("list_animatable")) return HandleListAnimatable(Params);
	if (Method == TEXT("add_animation_event")) return HandleAddAnimationEvent(Params);
	if (Method == TEXT("get_designer")) return HandleGetDesigner(Params);
	if (Method == TEXT("set_designer")) return HandleSetDesigner(Params);
	if (Method == TEXT("set_designer_flags")) return HandleSetDesignerFlags(Params);
	if (Method == TEXT("duplicate_animation")) return HandleDuplicateAnimation(Params);
	if (Method == TEXT("list_animation_events")) return HandleListAnimationEvents(Params);
	if (Method == TEXT("remove_animation_event")) return HandleRemoveAnimationEvent(Params);
	if (Method == TEXT("list_material_parameters")) return HandleListMaterialParameters(Params);
	if (Method == TEXT("copy")) return HandleCopy(Params);
	if (Method == TEXT("get_navigation")) return HandleGetNavigation(Params);
	if (Method == TEXT("set_navigation")) return HandleSetNavigation(Params);
	if (Method == TEXT("set_animation_rate")) return HandleSetAnimationRate(Params);
	if (Method == TEXT("copy_animation")) return HandleCopyAnimation(Params);
	if (Method == TEXT("capture")) return HandleCapture(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UWidgetBlueprint* FUnrealMCPWidgetHandler::LoadWidgetBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
	if (!Asset)
	{
		OutCode = TEXT("AssetNotFound");
		return nullptr;
	}

	if (UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(Asset))
	{
		return WidgetBlueprint;
	}

	if (UClass* Class = Cast<UClass>(Asset))
	{
		if (UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(Class)))
		{
			return WidgetBlueprint;
		}
	}

	OutCode = TEXT("NotWidgetBlueprint");
	OutError = FString::Printf(TEXT("Asset is not a Widget Blueprint: %s"), *Path);
	return nullptr;
}

FUnrealMCPResult FUnrealMCPWidgetHandler::FinishWidgetWrite(UWidgetBlueprint* WidgetBlueprint, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& ExtraResult, bool bNewAsset, bool bStructural) const
{
	if (bStructural)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	}
	else
	{
		FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
	}

	TSharedPtr<FJsonObject> Payload = ExtraResult.IsValid() ? ExtraResult : MakeShared<FJsonObject>();
	const bool bCompileRequested = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
	const bool bCompileExplicit = Params.IsValid() && Params->HasField(TEXT("compile"));
	// Rebuilding the generated class during Play is implicit side effect; only an explicit
	// compile=true request does it then.
	const bool bCompile = bCompileRequested
		&& !(FUnrealMCPUtils::IsPlayActive() && !bCompileExplicit);
	if (bCompile)
	{
		Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(WidgetBlueprint));
	}
	else if (bCompileRequested)
	{
		Payload->SetBoolField(TEXT("compile_skipped"), true);
	}

	FString Error;
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	const bool bSaved = bNewAsset
		? FUnrealMCPUtils::SaveNewAsset(WidgetBlueprint, bSave, Error)
		: FUnrealMCPUtils::CheckoutAndSave(WidgetBlueprint, bSave, Error);
	if (!bSaved)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		if (ExtraResult.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExtraResult->Values)
			{
				Details->SetField(Pair.Key, Pair.Value);
			}
		}
		Details->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Details->SetBoolField(TEXT("applied"), true);
		Details->SetBoolField(TEXT("save_requested"), bSave);
		Details->SetBoolField(TEXT("saved"), false);
		Details->SetBoolField(TEXT("dirty"), true);
		return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error, Details);
	}
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), bSave);
	Payload->SetBoolField(TEXT("dirty"), WidgetBlueprint->GetOutermost() && WidgetBlueprint->GetOutermost()->IsDirty());
	Payload->SetBoolField(TEXT("partial"), false);
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString ParentClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_class"), TEXT("/Script/UMG.UserWidget"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	FString RootClassName = TEXT("/Script/UMG.CanvasPanel");
	if (Params.IsValid() && Params->HasField(TEXT("root_class")))
	{
		RootClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("root_class"));
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	UClass* ParentClass = FUnrealMCPUtils::ResolveClass(ParentClassName, Error);
	if (!ParentClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ParentClassName, Error);
	}
	if (!ParentClass->IsChildOf(UUserWidget::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParentClass"), FString::Printf(TEXT("Cannot create a Widget Blueprint of class %s"), *ParentClass->GetPathName()));
	}

	UClass* RootClass = nullptr;
	if (!RootClassName.IsEmpty())
	{
		RootClass = FUnrealMCPUtils::ResolveClass(RootClassName, Error);
		if (!RootClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(RootClassName, Error);
		}
		if (!FUnrealMCPUtils::IsInstantiableWidgetClass(RootClass, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidWidgetClass"), Error);
		}
	}

	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("AlreadyExists"), FString::Printf(TEXT("Package already exists: %s"), *Parsed.PackageName));
	}

	UPackage* Package = CreatePackage(*Parsed.PackageName);
	if (!Package)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create package"));
	}

	UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		ParentClass,
		Package,
		*Parsed.AssetName,
		BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(),
		UWidgetBlueprintGeneratedClass::StaticClass()));
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		FUnrealMCPUtils::DiscardNewAsset(WidgetBlueprint);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("FKismetEditorUtilities::CreateBlueprint failed"));
	}

	if (RootClass && !WidgetBlueprint->WidgetTree->RootWidget)
	{
		UWidget* Root = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(RootClass);
		if (!Root)
		{
			FUnrealMCPUtils::DiscardNewAsset(WidgetBlueprint);
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to construct root widget %s"), *RootClass->GetPathName()));
		}
		const FUnrealMCPStatus Circular = FUnrealMCPUtils::CheckWidgetCircularReference(WidgetBlueprint, Root);
		if (!Circular.bOk)
		{
			FUnrealMCPUtils::ReleaseToTransient(Root);
			FUnrealMCPUtils::DiscardNewAsset(WidgetBlueprint);
			return FUnrealMCPResult::Error(Circular.Code, Circular.Message);
		}
		WidgetBlueprint->WidgetTree->RootWidget = Root;
	}

	FAssetRegistryModule::AssetCreated(WidgetBlueprint);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	UWidget* CreatedRoot = WidgetBlueprint->WidgetTree->RootWidget;
	Payload->SetStringField(TEXT("root"), CreatedRoot ? CreatedRoot->GetName() : FString());
	Payload->SetStringField(
		TEXT("root_class"),
		CreatedRoot && CreatedRoot->GetClass() ? CreatedRoot->GetClass()->GetName() : FString());
	Payload->SetStringField(
		TEXT("root_class_path"),
		CreatedRoot && CreatedRoot->GetClass() ? CreatedRoot->GetClass()->GetPathName() : FString());
	Payload->SetStringField(
		TEXT("generated_class"),
		WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass->GetPathName() : FString());
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, true);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(TEXT("WidgetTreeMissing"), TEXT("Widget Blueprint has no WidgetTree"));
	}

	bool bInherited = false;
	UWidgetBlueprint* Owner = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInherited);
	UWidgetBlueprint* Listed = Owner ? Owner : WidgetBlueprint;
	TArray<TSharedPtr<FJsonValue>> Widgets;
	_WidgetHandler::CollectWidgets(Listed, Widgets, false, bInherited, Listed->GetPathName());

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), WidgetBlueprint->GetName());
	Payload->SetStringField(TEXT("parent_class"), WidgetBlueprint->ParentClass ? WidgetBlueprint->ParentClass->GetPathName() : FString());
	Payload->SetStringField(TEXT("generated_class"), WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass->GetPathName() : FString());
	Payload->SetStringField(TEXT("root"), Listed->WidgetTree && Listed->WidgetTree->RootWidget ? Listed->WidgetTree->RootWidget->GetName() : FString());
	Payload->SetNumberField(TEXT("widget_count"), Widgets.Num());
	_WidgetHandler::AddTreeOwner(Payload, WidgetBlueprint);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListWidgets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bInherited = false;
	UWidgetBlueprint* Owner = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInherited);
	UWidgetBlueprint* Listed = bInherited && Owner ? Owner : WidgetBlueprint;
	const bool bExpandNested = FUnrealMCPUtils::GetBoolParam(Params, TEXT("expand_nested"), false);
	const bool bDetail = FUnrealMCPUtils::GetBoolParam(Params, TEXT("detail"), false);
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString VisibilityFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("visibility")).ToLower();
	if (!VisibilityFilter.IsEmpty())
	{
		static const TArray<FString> AllowedVisibilities = {
			TEXT("visible"),
			TEXT("collapsed"),
			TEXT("hidden"),
			TEXT("hit_test_invisible"),
			TEXT("self_hit_test_invisible")};
		if (!AllowedVisibilities.Contains(VisibilityFilter))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("visibility must be visible, collapsed, hidden, hit_test_invisible, or self_hit_test_invisible"));
		}
	}
	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult WidgetPageError;
	if (!_WidgetHandler::ReadWidgetPage(
			Params, 200, 1000, Offset, Limit, WidgetPageError))
	{
		return WidgetPageError;
	}

	if (bDetail && Params.IsValid() && Params->HasField(TEXT("fields")))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("fields cannot be combined with detail"),
			[&]()
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("fields"));
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("detail")),
					 MakeShared<FJsonValueString>(TEXT("expand_nested"))});
				return Details;
			}());
	}

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _WidgetHandler::WidgetFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult SecondsError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, SecondsError))
	{
		return SecondsError;
	}
	int32 Total = 0;
	bool bTruncated = false;
	bool bScanStopped = false;
	TArray<TSharedPtr<FJsonValue>> Widgets;
	_WidgetHandler::CollectWidgets(
		Listed,
		Widgets,
		bExpandNested,
		Listed != WidgetBlueprint,
		Listed ? Listed->GetPathName() : FString(),
		bDetail ? nullptr : &Fields,
		Offset,
		Limit,
		&Total,
		&bTruncated,
		MaxSeconds,
		&bScanStopped,
		bDetail,
		NameFilter,
		ClassFilter,
		VisibilityFilter);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("widgets"), Widgets);
	Payload->SetNumberField(TEXT("widget_count"), Total);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetBoolField(TEXT("total_exact"), !bScanStopped);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Widgets.Num());
	Payload->SetBoolField(TEXT("truncated"), bTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanStopped);
	Payload->SetBoolField(TEXT("detail"), bDetail);
	Payload->SetStringField(TEXT("stopped_reason"), bScanStopped ? TEXT("time") : FString());
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	_WidgetHandler::AddTreeOwner(Payload, WidgetBlueprint);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetWidget(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (!WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(TEXT("WidgetTreeMissing"), TEXT("Widget Blueprint has no WidgetTree"));
	}
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	UWidgetBlueprint* Owner = Lookup.Owner ? Lookup.Owner : WidgetBlueprint;

	_WidgetHandler::ListState State;
	State.bInherited = Lookup.bInherited;
	State.bNested = Lookup.bNested;
	State.OwnerPath = Owner->GetPathName();
	State.PathPrefix = Lookup.TreePath;
	const int32 Slash = Lookup.TreePath.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (Slash != INDEX_NONE)
	{
		State.PathPrefix = Lookup.TreePath.Left(Slash);
	}
	else
	{
		State.PathPrefix.Reset();
	}
	const bool bRoot = Owner->WidgetTree && Owner->WidgetTree->RootWidget == Widget;
	UWidget* Parent = Widget->GetParent();
	FName SlotName = NAME_None;
	UWidget* Host = FUnrealMCPUtils::FindNamedSlotHost(Owner->WidgetTree, Widget, SlotName);
	int32 Index = INDEX_NONE;
	if (UPanelWidget* Panel = Parent ? Cast<UPanelWidget>(Parent) : nullptr)
	{
		Index = Panel->GetChildIndex(Widget);
	}
	TSharedPtr<FJsonObject> Payload = _WidgetHandler::WidgetToJson(
		Widget,
		Parent ? Parent : Host,
		Index,
		SlotName.IsNone() ? FString() : SlotName.ToString(),
		bRoot,
		State,
		false);
	TSharedPtr<FJsonObject> Properties;
	TSharedPtr<FJsonObject> SlotProperties;
	FString PropertyError;
	if (!_WidgetHandler::EditableProperties(Widget, Properties, PropertyError)
		|| !_WidgetHandler::EditableProperties(Widget->Slot, SlotProperties, PropertyError))
	{
		return _WidgetHandler::FailProperty(PropertyError, TEXT("InvalidRequest"));
	}
	const bool bHasPropertyFields = Params.IsValid() && Params->HasField(TEXT("property_fields"));
	const int32 PropertyOffset = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_offset"), 0);
	const int32 PropertyLimit = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_limit"), 0);
	if (PropertyOffset < 0 || PropertyLimit < 0 || PropertyLimit > 5000)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("property_offset must be >= 0 and property_limit must be from 0 to 5000"));
	}
	TArray<FString> PropertyKeys;
	Properties->Values.GetKeys(PropertyKeys);
	PropertyKeys.Sort();
	if (bHasPropertyFields)
	{
		const TArray<TSharedPtr<FJsonValue>>* FieldValues = nullptr;
		if (!Params->TryGetArrayField(TEXT("property_fields"), FieldValues)
			|| !FieldValues
			|| FieldValues->Num() == 0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("property_fields must be a non-empty array"));
		}
		bool bAll = false;
		TSet<FString> Wanted;
		for (const TSharedPtr<FJsonValue>& Value : *FieldValues)
		{
			FString Field;
			if (!Value.IsValid() || !Value->TryGetString(Field) || Field.IsEmpty())
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("property_fields entries must be strings"));
			}
			if (Field == TEXT("*"))
			{
				bAll = true;
				continue;
			}
			Wanted.Add(Field);
		}
		if (!bAll)
		{
			TArray<FString> Unknown;
			for (const FString& Field : Wanted)
			{
				if (!Properties->Values.Contains(Field))
				{
					Unknown.Add(Field);
				}
			}
			if (Unknown.Num() > 0)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("property_fields"));
				Details->SetStringField(TEXT("unknown"), FString::Join(Unknown, TEXT(", ")));
				TArray<TSharedPtr<FJsonValue>> Allowed;
				for (int32 AllowedIndex = 0; AllowedIndex < FMath::Min(20, PropertyKeys.Num()); ++AllowedIndex)
				{
					Allowed.Add(MakeShared<FJsonValueString>(PropertyKeys[AllowedIndex]));
				}
				Details->SetArrayField(TEXT("allowed"), Allowed);
				return FUnrealMCPResult::Error(
					TEXT("UnknownParameter"),
					FString::Printf(TEXT("Unknown property field '%s'"), *FString::Join(Unknown, TEXT(", "))),
					Details);
			}
			PropertyKeys.RemoveAll(
				[&Wanted](const FString& Field)
				{
					return !Wanted.Contains(Field);
				});
		}
	}
	const int32 PropertyTotal = PropertyKeys.Num();
	const int32 PropertyStart = FMath::Clamp(PropertyOffset, 0, PropertyTotal);
	const int32 PropertyCount = PropertyLimit <= 0
		? PropertyTotal - PropertyStart
		: FMath::Min(PropertyLimit, PropertyTotal - PropertyStart);
	TSharedPtr<FJsonObject> PropertyPage = MakeShared<FJsonObject>();
	for (int32 PropertyIndex = PropertyStart; PropertyIndex < PropertyStart + PropertyCount; ++PropertyIndex)
	{
		PropertyPage->SetField(
			PropertyKeys[PropertyIndex], Properties->Values[PropertyKeys[PropertyIndex]]);
	}
	Payload->SetObjectField(TEXT("properties"), PropertyPage);
	Payload->SetObjectField(TEXT("slot_properties"), SlotProperties);
	const TSharedPtr<FJsonObject> SlotLayout =
		_WidgetLayoutHandler::BuildSlotLayoutJson(Widget->Slot);
	if (SlotLayout.IsValid())
	{
		Payload->SetObjectField(TEXT("slot_layout"), SlotLayout);
	}
	Payload->SetNumberField(TEXT("properties_count"), PropertyCount);
	Payload->SetNumberField(TEXT("properties_total"), PropertyTotal);
	Payload->SetNumberField(TEXT("property_offset"), PropertyStart);
	Payload->SetNumberField(TEXT("property_limit"), PropertyLimit);
	Payload->SetBoolField(TEXT("properties_truncated"), PropertyStart + PropertyCount < PropertyTotal);
	const TSharedPtr<FJsonObject> ListViewInfo = _WidgetHandler::ListViewInfoToJson(Widget);
	if (ListViewInfo.IsValid())
	{
		Payload->SetObjectField(TEXT("list_view"), ListViewInfo);
	}
	const TSharedPtr<FJsonObject> EntryBoxInfo = _WidgetHandler::DynamicEntryBoxInfoToJson(Widget);
	if (EntryBoxInfo.IsValid())
	{
		Payload->SetObjectField(TEXT("dynamic_entry_box"), EntryBoxInfo);
	}
	_WidgetSemantics::Append(Widget, Payload);
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleAddWidget(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(TEXT("WidgetTreeMissing"), TEXT("Widget Blueprint has no WidgetTree"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ParentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const bool bHasIndex = Params.IsValid() && Params->HasField(TEXT("index"));
	int32 Index = 0;
	if (bHasIndex)
	{
		FUnrealMCPResult IndexError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexError))
		{
			return IndexError;
		}
	}
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}

	UClass* WidgetClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!WidgetClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, Error);
	}
	if (!FUnrealMCPUtils::IsInstantiableWidgetClass(WidgetClass, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidWidgetClass"), Error);
	}

	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, WidgetName, NAME_None);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	UWidget* Parent = nullptr;
	if (!ParentName.IsEmpty())
	{
		const FUnrealMCPWidgetLookup ParentLookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, ParentName);
		if (!ParentLookup.Widget)
		{
			return FUnrealMCPResult::Error(ParentLookup.Code, ParentLookup.Message);
		}
		Parent = ParentLookup.Widget;
	}
	else if (WidgetBlueprint->WidgetTree->RootWidget)
	{
		return FUnrealMCPResult::Error(TEXT("ParentRequired"), TEXT("parent is required when the WidgetTree already has a root"));
	}

	TSharedPtr<FJsonObject> SlotProperties;
	bool bHasSlotProperties = false;
	if (Params.IsValid() && Params->HasField(TEXT("slot_properties")))
	{
		bHasSlotProperties = true;
		const TSharedPtr<FJsonObject>* SlotObject = nullptr;
		if (!Params->TryGetObjectField(TEXT("slot_properties"), SlotObject)
			|| !SlotObject || !SlotObject->IsValid())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("slot_properties"));
			Details->SetStringField(TEXT("expected"), TEXT("an object"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("slot_properties must be an object"), Details);
		}
		SlotProperties = *SlotObject;
		UPanelWidget* SlotParent = Cast<UPanelWidget>(Parent);
		if (!SlotParent)
		{
			return FUnrealMCPResult::Error(
				TEXT("SlotNotFound"),
				TEXT("slot_properties requires a panel parent with a slot"));
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Add Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);

		UWidget* Widget = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(WidgetClass, WidgetName.IsEmpty() ? NAME_None : FName(*WidgetName));
		if (!Widget)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to construct %s"), *WidgetClass->GetPathName()));
		}
		FUnrealMCPUtils::PrepareTransactional(Widget);
		if (!WidgetName.IsEmpty())
		{
			Widget->SetDisplayLabel(WidgetName);
		}
		if (Params.IsValid() && Params->HasField(TEXT("is_variable")))
		{
			Widget->bIsVariable = FUnrealMCPUtils::GetBoolParam(Params, TEXT("is_variable"), Widget->bIsVariable != 0);
		}

		const FUnrealMCPStatus Circular = FUnrealMCPUtils::CheckWidgetCircularReference(WidgetBlueprint, Widget);
		if (!Circular.bOk)
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Widget);
			return FUnrealMCPResult::Error(Circular.Code, Circular.Message);
		}

		const FUnrealMCPStatus Attached = FUnrealMCPUtils::AttachWidgetToParent(WidgetBlueprint, Widget, Parent, bHasIndex, Index, SlotName);
		if (!Attached.bOk)
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Widget);
			return FUnrealMCPResult::Error(Attached.Code, Attached.Message);
		}

		TArray<FString> AppliedSlotFields;
		if (bHasSlotProperties)
		{
			FString SlotError;
			if (!Widget->Slot || !FUnrealMCPUtils::PatchEditableObjectProperties(
					Widget->Slot, SlotProperties, SlotError, &AppliedSlotFields))
			{
				Transaction.Cancel();
				FUnrealMCPUtils::ReleaseToTransient(Widget);
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("slot_properties"));
				Details->SetStringField(TEXT("reason"), SlotError);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), SlotError, Details);
			}
		}

		Payload = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
		if (bHasSlotProperties)
		{
			TArray<TSharedPtr<FJsonValue>> AppliedValues;
			for (const FString& Field : AppliedSlotFields)
			{
				AppliedValues.Add(MakeShared<FJsonValueString>(Field));
			}
			Payload->SetArrayField(TEXT("applied_slot_fields"), AppliedValues);
		}
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleRemoveWidget(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	const bool bIsRoot = WidgetBlueprint->WidgetTree->RootWidget == Widget;
	const bool bHasPanelParent = Widget->GetParent() != nullptr;
	FName ExistingSlot = NAME_None;
	const bool bInNamedSlot = FUnrealMCPUtils::FindNamedSlotHost(WidgetBlueprint->WidgetTree, Widget, ExistingSlot) != nullptr;
	if (!bIsRoot && !bHasPanelParent && !bInNamedSlot)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Widget '%s' is not attached to this WidgetTree"), *Widget->GetName()));
	}

	TArray<UWidget*> Subtree;
	Subtree.Add(Widget);
	UWidgetTree::GetChildWidgets(Widget, Subtree);

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Remove Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);

		TArray<TSharedPtr<FJsonValue>> RemovedNames;
		TArray<FName> RemovedWidgetNames;
		for (UWidget* Item : Subtree)
		{
			if (!Item)
			{
				continue;
			}
			RemovedNames.Add(MakeShareable(new FJsonValueString(Item->GetName())));
			_WidgetHandler::RemoveBindingsFor(WidgetBlueprint, Item->GetName());
			RemovedWidgetNames.Add(Item->GetFName());
			if (FBlueprintEditorUtils::IsVariableUsed(WidgetBlueprint, Item->GetFName()))
			{
				FBlueprintEditorUtils::RemoveVariableNodes(WidgetBlueprint, Item->GetFName());
			}
		}
		RemoveWidgetFromAnimations(WidgetBlueprint, RemovedWidgetNames);

		if (!_WidgetHandler::DetachWidget(WidgetBlueprint, Widget))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Failed to remove widget '%s'"), *Widget->GetName()));
		}

		for (UWidget* Item : Subtree)
		{
			FUnrealMCPUtils::PrepareTransactional(Item);
			FUnrealMCPUtils::ReleaseToTransient(Item);
		}

		Payload->SetArrayField(TEXT("removed"), RemovedNames);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleRenameWidget(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}

	const FName OldFName = Widget->GetFName();
	const FName NewFName(*NewName);
	if (OldFName == NewFName)
	{
		TSharedPtr<FJsonObject> Payload = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}

	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, NewName, OldFName);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Rename Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		Widget->SetDisplayLabel(NewName);
		if (!Widget->Rename(*NewName))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to rename widget '%s' to '%s'"), *Name, *NewName));
		}

		if (Widget->bIsVariable)
		{
			FBlueprintEditorUtils::ReplaceVariableReferences(WidgetBlueprint, OldFName, NewFName);
		}

		const FString OldName = OldFName.ToString();
		for (FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			if (Binding.ObjectName == OldName)
			{
				Binding.ObjectName = NewName;
			}
		}
		RetargetWidgetAnimations(WidgetBlueprint, OldFName, NewFName);

		Payload = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetParent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ParentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const bool bHasIndex = Params.IsValid() && Params->HasField(TEXT("index"));
	int32 Index = 0;
	if (bHasIndex)
	{
		FUnrealMCPResult IndexError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexError))
		{
			return IndexError;
		}
	}
	if (ParentName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent is required"));
	}

	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (WidgetBlueprint->WidgetTree->RootWidget == Widget)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Cannot reparent the root widget"));
	}

	const FUnrealMCPWidgetLookup ParentLookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, ParentName);
	if (!ParentLookup.Widget)
	{
		return FUnrealMCPResult::Error(ParentLookup.Code, ParentLookup.Message);
	}
	UWidget* Parent = ParentLookup.Widget;
	if (Parent == Widget || _WidgetHandler::IsDescendantOf(Widget, Parent))
	{
		return FUnrealMCPResult::Error(TEXT("HierarchyCycle"), TEXT("Cannot parent a widget to itself or one of its descendants"));
	}

	const bool bSamePanel = SlotName.IsEmpty() && Widget->GetParent() == Parent;
	if (bSamePanel)
	{
		UPanelWidget* Panel = Cast<UPanelWidget>(Parent);
		if (!bHasIndex || (Panel && Panel->GetChildIndex(Widget) == FMath::Clamp(Index, 0, FMath::Max(0, Panel->GetChildrenCount() - 1))))
		{
			TSharedPtr<FJsonObject> Unchanged = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
			Unchanged->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
			return FUnrealMCPResult::Ok(Unchanged);
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Parent")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		FUnrealMCPUtils::PrepareTransactional(Widget);

		if (!bSamePanel && !_WidgetHandler::DetachWidget(WidgetBlueprint, Widget))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Failed to detach widget '%s'"), *Widget->GetName()));
		}

		const FUnrealMCPStatus Attached = FUnrealMCPUtils::AttachWidgetToParent(WidgetBlueprint, Widget, Parent, bHasIndex, Index, SlotName);
		if (!Attached.bOk)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(Attached.Code, Attached.Message);
		}

		Payload = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	const bool bSlot = FUnrealMCPUtils::GetBoolParam(Params, TEXT("slot"), false);
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	UObject* Target = _WidgetHandler::ResolvePropertyObject(Widget, bSlot, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), Widget->GetName());
	Payload->SetStringField(TEXT("tree_path"), Lookup.TreePath);
	Payload->SetBoolField(TEXT("inherited"), Lookup.bInherited);
	Payload->SetBoolField(TEXT("nested"), Lookup.bNested);
	Payload->SetStringField(TEXT("owner"), Lookup.Owner ? Lookup.Owner->GetPathName() : WidgetBlueprint->GetPathName());
	Payload->SetBoolField(TEXT("slot"), bSlot);
	if (PropertyName.IsEmpty())
	{
		TSharedPtr<FJsonObject> Values;
		if (!FUnrealMCPUtils::EditableObjectToJson(Target, Values, Error))
		{
			return _WidgetHandler::FailProperty(Error, TEXT("InvalidRequest"));
		}
		Payload->SetObjectField(TEXT("values"), Values);
	}
	else
	{
		TSharedPtr<FJsonValue> Value;
		if (!FUnrealMCPUtils::EditablePropertyToJson(Target, PropertyName, Value, Error))
		{
			return _WidgetHandler::FailProperty(Error, TEXT("PropertyNotFound"));
		}
		Payload->SetStringField(TEXT("property"), PropertyName);
		Payload->SetField(TEXT("value"), Value);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const bool bSlot = FUnrealMCPUtils::GetBoolParam(Params, TEXT("slot"), false);
	TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (!Values.IsValid())
	{
		const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
		if (PropertyName.IsEmpty() || !Params.IsValid() || !Params->HasField(TEXT("value")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("values object, or property+value, is required"));
		}
		Values = MakeShared<FJsonObject>();
		Values->SetField(PropertyName, Params->Values.FindRef(TEXT("value")));
	}

	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	UObject* Target = _WidgetHandler::ResolvePropertyObject(Widget, bSlot, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Target, Values, Error, nullptr, true))
	{
		return _WidgetHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Properties")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Target);
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Target, Values, Error, nullptr))
		{
			Transaction.Cancel();
			return _WidgetHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
		}
		if (UWidget* PatchedWidget = Cast<UWidget>(Target))
		{
			_WidgetHandler::SynchronizeWidgetAccessibleData(PatchedWidget);
			Payload->SetBoolField(TEXT("accessibility_synchronized"), true);
		}

		Payload->SetStringField(TEXT("name"), Widget->GetName());
		Payload->SetBoolField(TEXT("slot"), bSlot);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetPropertiesMany(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Widgets = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("widgets"), Widgets) || !Widgets || Widgets->Num() < 1 || Widgets->Num() > 100)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("widgets must contain from 1 to 100 items"));
	}

	struct FWidgetPropertyWrite
	{
		UObject* Target = nullptr;
		TSharedPtr<FJsonObject> Values;
		FString Name;
		bool bSlot = false;
	};
	TArray<FWidgetPropertyWrite> Writes;
	Writes.Reserve(Widgets->Num());
	TArray<TSharedPtr<FJsonValue>> Items;
	Items.Reserve(Widgets->Num());
	auto MakeItem = [](
		int32 Index,
		const FString& Name,
		bool bSlot,
		bool bOk,
		const FString& InCode,
		const FString& Message,
		const TSharedPtr<FJsonObject>& Input)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		if (Input.IsValid())
		{
			Row->SetObjectField(TEXT("input"), Input);
		}
		Row->SetStringField(TEXT("name"), Name);
		Row->SetBoolField(TEXT("slot"), bSlot);
		Row->SetBoolField(TEXT("ok"), bOk);
		if (!bOk)
		{
			TSharedPtr<FJsonObject> ItemError = MakeShared<FJsonObject>();
			ItemError->SetStringField(TEXT("code"), InCode);
			ItemError->SetStringField(TEXT("message"), Message);
			Row->SetObjectField(TEXT("error"), ItemError);
		}
		return MakeShared<FJsonValueObject>(Row);
	};
	auto BatchFailure = [&](
		const FString& InCode,
		const FString& Message,
		const TSharedPtr<FJsonObject>& Extra,
		bool bRolledBack = false)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		if (Extra.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Extra->Values)
			{
				Details->SetField(Pair.Key, Pair.Value);
			}
		}
		Details->SetNumberField(TEXT("total"), Widgets->Num());
		Details->SetNumberField(TEXT("count"), Items.Num());
		Details->SetNumberField(TEXT("failed"), Widgets->Num());
		Details->SetNumberField(TEXT("failed_count"), Widgets->Num());
		Details->SetNumberField(TEXT("succeeded"), 0);
		Details->SetBoolField(TEXT("partial"), false);
		Details->SetBoolField(TEXT("applied"), false);
		Details->SetBoolField(TEXT("rolled_back"), bRolledBack);
		Details->SetBoolField(TEXT("save_requested"), FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true));
		Details->SetBoolField(TEXT("saved"), false);
		Details->SetBoolField(TEXT("dirty"), true);
		Details->SetArrayField(TEXT("items"), Items);
		return FUnrealMCPResult::Error(InCode, Message, Details);
	};
	auto ItemError = [&](int32 Index, const FString& InCode, const FString& Message, const TSharedPtr<FJsonObject>& Extra)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		if (Extra.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Extra->Values)
			{
				Details->SetField(Pair.Key, Pair.Value);
			}
		}
		Details->SetNumberField(TEXT("index"), Index);
		Details->SetNumberField(TEXT("total"), Widgets->Num());
		Details->SetNumberField(TEXT("count"), Items.Num());
		Details->SetNumberField(TEXT("failed"), 1);
		Details->SetNumberField(TEXT("failed_count"), 1);
		Details->SetNumberField(TEXT("succeeded"), 0);
		Details->SetBoolField(TEXT("partial"), false);
		Details->SetBoolField(TEXT("applied"), false);
		Details->SetBoolField(TEXT("rolled_back"), false);
		Details->SetBoolField(TEXT("save_requested"), FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true));
		Details->SetBoolField(TEXT("saved"), false);
		Details->SetBoolField(TEXT("dirty"), true);
		Details->SetArrayField(TEXT("items"), Items);
		return FUnrealMCPResult::Error(InCode, Message, Details);
	};
	for (int32 ItemIndex = 0; ItemIndex < Widgets->Num(); ++ItemIndex)
	{
		const TSharedPtr<FJsonValue>& Value = (*Widgets)[ItemIndex];
		const TSharedPtr<FJsonObject> Item = Value.IsValid() ? Value->AsObject() : nullptr;
		if (!Item.IsValid())
		{
			Items.Add(MakeItem(ItemIndex, FString(), false, false, TEXT("InvalidRequest"), TEXT("widgets entries must be objects"), nullptr));
			return ItemError(ItemIndex, TEXT("InvalidRequest"), TEXT("widgets entries must be objects"), nullptr);
		}
		const FString Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name"));
		const bool bSlot = FUnrealMCPUtils::GetBoolParam(Item, TEXT("slot"), false);
		const TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Item, TEXT("values"));
		if (Name.IsEmpty() || !Values.IsValid())
		{
			Items.Add(MakeItem(ItemIndex, Name, bSlot, false, TEXT("InvalidRequest"), TEXT("each widget needs name and values"), Item));
			return ItemError(ItemIndex, TEXT("InvalidRequest"), TEXT("each widget needs name and values"), nullptr);
		}
		const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
		if (!Lookup.Widget)
		{
			Items.Add(MakeItem(ItemIndex, Name, bSlot, false, Lookup.Code, Lookup.Message, Item));
			return ItemError(ItemIndex, Lookup.Code, Lookup.Message, Lookup.Details);
		}
		UObject* Target = _WidgetHandler::ResolvePropertyObject(Lookup.Widget, bSlot, Code, Error);
		if (!Target)
		{
			Items.Add(MakeItem(ItemIndex, Name, bSlot, false, Code, Error, Item));
			return ItemError(ItemIndex, Code, Error, nullptr);
		}
		UObject* Temp = DuplicateObject<UObject>(Target, GetTransientPackage());
		if (!Temp || !FUnrealMCPUtils::PatchEditableObjectProperties(Temp, Values, Error, nullptr))
		{
			if (Temp)
			{
				FUnrealMCPUtils::ReleaseToTransient(Temp);
			}
			const FUnrealMCPResult Failure = _WidgetHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
			Items.Add(MakeItem(ItemIndex, Name, bSlot, false, Failure.ErrorCode, Failure.ErrorMessage, Item));
			return ItemError(ItemIndex, Failure.ErrorCode, Failure.ErrorMessage, nullptr);
		}
		FUnrealMCPUtils::ReleaseToTransient(Temp);
		Writes.Add({Target, Values, Lookup.Widget->GetName(), bSlot});
		Items.Add(MakeItem(ItemIndex, Lookup.Widget->GetName(), bSlot, false, FString(), FString(), Item));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return BatchFailure(TEXT("CheckoutFailed"), Error, nullptr);
	}

	TArray<TSharedPtr<FJsonValue>> Applied;
	bool bAccessibilitySynchronized = false;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Properties Many")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		for (int32 WriteIndex = 0; WriteIndex < Writes.Num(); ++WriteIndex)
		{
			const FWidgetPropertyWrite& Write = Writes[WriteIndex];
			FUnrealMCPUtils::PrepareTransactional(Write.Target);
			if (!FUnrealMCPUtils::PatchEditableObjectProperties(Write.Target, Write.Values, Error, nullptr))
			{
				Transaction.Cancel();
				const FUnrealMCPResult Failure = _WidgetHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
				TSharedPtr<FJsonObject> WriteInput = MakeShared<FJsonObject>();
				WriteInput->SetStringField(TEXT("name"), Write.Name);
				WriteInput->SetBoolField(TEXT("slot"), Write.bSlot);
				WriteInput->SetObjectField(TEXT("values"), Write.Values);
				Items[WriteIndex] = MakeItem(
					WriteIndex, Write.Name, Write.bSlot, false, Failure.ErrorCode, Failure.ErrorMessage, WriteInput);
				for (int32 ItemIndex = 0; ItemIndex < Items.Num(); ++ItemIndex)
				{
					if (ItemIndex == WriteIndex)
					{
						continue;
					}
					if (TSharedPtr<FJsonObject> ItemObject = Items[ItemIndex].IsValid() ? Items[ItemIndex]->AsObject() : nullptr)
					{
						ItemObject->SetBoolField(TEXT("ok"), false);
					}
				}
				return BatchFailure(Failure.ErrorCode, Failure.ErrorMessage, nullptr, true);
			}
			if (UWidget* PatchedWidget = Cast<UWidget>(Write.Target))
			{
				_WidgetHandler::SynchronizeWidgetAccessibleData(PatchedWidget);
				bAccessibilitySynchronized = true;
			}
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("name"), Write.Name);
			Item->SetBoolField(TEXT("slot"), Write.bSlot);
			Applied.Add(MakeShareable(new FJsonValueObject(Item)));
		}
		for (const TSharedPtr<FJsonValue>& ItemValue : Items)
		{
			if (TSharedPtr<FJsonObject> ItemObject = ItemValue.IsValid() ? ItemValue->AsObject() : nullptr)
			{
				ItemObject->SetBoolField(TEXT("ok"), true);
				ItemObject->RemoveField(TEXT("error"));
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("widgets"), Applied);
	Payload->SetArrayField(TEXT("items"), Items);
	Payload->SetNumberField(TEXT("total"), Widgets->Num());
	Payload->SetNumberField(TEXT("count"), Widgets->Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetNumberField(TEXT("succeeded"), Applied.Num());
	Payload->SetBoolField(TEXT("accessibility_synchronized"), bAccessibilitySynchronized);
	Payload->SetBoolField(TEXT("ok"), true);
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCompile(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Compile = FUnrealMCPUtils::CompileBlueprint(WidgetBlueprint);
	const bool bDirty =
		WidgetBlueprint->GetOutermost() && WidgetBlueprint->GetOutermost()->IsDirty();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetObjectField(TEXT("compile"), Compile);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), bDirty);
	if (!Compile.IsValid() || !Compile->GetBoolField(TEXT("success")))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Details->SetObjectField(TEXT("compile"), Compile);
		Details->SetBoolField(TEXT("saved"), false);
		Details->SetBoolField(TEXT("dirty"), bDirty);
		return FUnrealMCPResult::Error(
			TEXT("CompileFailed"),
			TEXT("Widget Blueprint failed to compile"),
			Details);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("is_variable")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("is_variable is required"));
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const bool bIsVariable = FUnrealMCPUtils::GetBoolParam(Params, TEXT("is_variable"), false);
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	if ((Widget->bIsVariable != 0) == bIsVariable)
	{
		TSharedPtr<FJsonObject> Unchanged = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
		Unchanged->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		return FUnrealMCPResult::Ok(Unchanged);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Variable")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		Widget->bIsVariable = bIsVariable;
		Payload = _WidgetHandler::WidgetResult(WidgetBlueprint, Widget);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact Widget Blueprint path is required"));
	}

	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(WidgetBlueprint);
}

namespace _WidgetHandler
{
	const TCHAR* SizeModeName(EDesignPreviewSizeMode Mode)
	{
		switch (Mode)
		{
		case EDesignPreviewSizeMode::Custom: return TEXT("custom");
		case EDesignPreviewSizeMode::CustomOnScreen: return TEXT("custom_on_screen");
		case EDesignPreviewSizeMode::Desired: return TEXT("desired");
		case EDesignPreviewSizeMode::DesiredOnScreen: return TEXT("desired_on_screen");
		case EDesignPreviewSizeMode::FillScreen:
		default:
			return TEXT("fill_screen");
		}
	}

	bool ParseSizeMode(const FString& Name, EDesignPreviewSizeMode& OutMode)
	{
		if (Name == TEXT("fill_screen"))
		{
			OutMode = EDesignPreviewSizeMode::FillScreen;
			return true;
		}
		if (Name == TEXT("custom"))
		{
			OutMode = EDesignPreviewSizeMode::Custom;
			return true;
		}
		if (Name == TEXT("custom_on_screen"))
		{
			OutMode = EDesignPreviewSizeMode::CustomOnScreen;
			return true;
		}
		if (Name == TEXT("desired"))
		{
			OutMode = EDesignPreviewSizeMode::Desired;
			return true;
		}
		if (Name == TEXT("desired_on_screen"))
		{
			OutMode = EDesignPreviewSizeMode::DesiredOnScreen;
			return true;
		}
		return false;
	}

	const TCHAR* TickName(EWidgetTickFrequency Frequency)
	{
		return Frequency == EWidgetTickFrequency::Never ? TEXT("never") : TEXT("auto");
	}

	bool ParseTick(const FString& Name, EWidgetTickFrequency& OutFrequency)
	{
		if (Name == TEXT("never"))
		{
			OutFrequency = EWidgetTickFrequency::Never;
			return true;
		}
		if (Name == TEXT("auto"))
		{
			OutFrequency = EWidgetTickFrequency::Auto;
			return true;
		}
		return false;
	}

	void SetTickFrequencyProperty(UObject* Object, EWidgetTickFrequency Frequency)
	{
		if (!Object)
		{
			return;
		}
		FProperty* Property = Object->GetClass()->FindPropertyByName(TEXT("TickFrequency"));
		FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property);
		if (!EnumProperty || !EnumProperty->GetUnderlyingProperty())
		{
			return;
		}
		Object->Modify();
		void* Address = EnumProperty->ContainerPtrToValuePtr<void>(Object);
		EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(Address, static_cast<int64>(Frequency));
	}

	UUserWidget* DesignerDefaults(UWidgetBlueprint* WidgetBlueprint)
	{
		UClass* Class = WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass : WidgetBlueprint->SkeletonGeneratedClass;
		return Class ? Class->GetDefaultObject<UUserWidget>() : nullptr;
	}

	TSharedPtr<FJsonObject> DesignerToJson(UWidgetBlueprint* WidgetBlueprint, UUserWidget* Defaults)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("size_mode"), SizeModeName(Defaults->DesignSizeMode));
		TSharedPtr<FJsonObject> Size = MakeShared<FJsonObject>();
		Size->SetNumberField(TEXT("x"), Defaults->DesignTimeSize.X);
		Size->SetNumberField(TEXT("y"), Defaults->DesignTimeSize.Y);
		Payload->SetObjectField(TEXT("size"), Size);
		if (Defaults->PreviewBackground)
		{
			Payload->SetStringField(TEXT("preview_background"), Defaults->PreviewBackground->GetPathName());
		}
		else
		{
			Payload->SetField(TEXT("preview_background"), MakeShared<FJsonValueNull>());
		}
		Payload->SetStringField(TEXT("tick"), TickName(Defaults->GetDesiredTickFrequency()));
		return Payload;
	}

	FUnrealMCPResult CompileForDesigner(UWidgetBlueprint* WidgetBlueprint)
	{
		const TSharedPtr<FJsonObject> Compile = FUnrealMCPUtils::CompileBlueprint(WidgetBlueprint);
		if (DesignerDefaults(WidgetBlueprint))
		{
			return FUnrealMCPResult::Ok(Compile);
		}

		FString Message = TEXT("Widget Blueprint did not produce a generated class");
		const TArray<TSharedPtr<FJsonValue>>* Messages = nullptr;
		if (Compile.IsValid() && Compile->TryGetArrayField(TEXT("messages"), Messages) && Messages)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Messages)
			{
				const TSharedPtr<FJsonObject> Item = Value.IsValid() ? Value->AsObject() : nullptr;
				if (Item.IsValid() && !Item->GetStringField(TEXT("message")).IsEmpty())
				{
					Message = Item->GetStringField(TEXT("message"));
					break;
				}
			}
		}
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Message);
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetDesigner(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_WidgetHandler::DesignerDefaults(WidgetBlueprint))
	{
		const FUnrealMCPResult Compiled = _WidgetHandler::CompileForDesigner(WidgetBlueprint);
		if (!Compiled.bOk)
		{
			return Compiled;
		}
	}
	UUserWidget* Defaults = _WidgetHandler::DesignerDefaults(WidgetBlueprint);
	if (!Defaults)
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), TEXT("Widget Blueprint did not produce a generated class"));
	}
	return FUnrealMCPResult::Ok(_WidgetHandler::DesignerToJson(WidgetBlueprint, Defaults));
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetDesigner(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one designer field is required"));
	}

	bool bSizeMode = false;
	bool bSize = false;
	bool bBackground = false;
	bool bTick = false;
	EDesignPreviewSizeMode SizeMode = EDesignPreviewSizeMode::FillScreen;
	FVector2D Size = FVector2D::ZeroVector;
	UTexture2D* Background = nullptr;
	EWidgetTickFrequency Tick = EWidgetTickFrequency::Auto;

	if (Params->HasField(TEXT("size_mode")))
	{
		const FString ModeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("size_mode"));
		if (!_WidgetHandler::ParseSizeMode(ModeName, SizeMode))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("size_mode must be fill_screen, custom, custom_on_screen, desired, or desired_on_screen"));
		}
		bSizeMode = true;
	}
	if (Params->HasField(TEXT("size")))
	{
		const TSharedPtr<FJsonObject>* SizeObject = nullptr;
		double X = 0.0;
		double Y = 0.0;
		if (!Params->TryGetObjectField(TEXT("size"), SizeObject) || !SizeObject || !SizeObject->IsValid()
			|| !(*SizeObject)->TryGetNumberField(TEXT("x"), X) || !(*SizeObject)->TryGetNumberField(TEXT("y"), Y)
			|| !FMath::IsFinite(X) || !FMath::IsFinite(Y))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("size requires finite x and y"));
		}
		Size = FVector2D(X, Y);
		bSize = true;
	}
	if (Params->HasField(TEXT("preview_background")))
	{
		const TSharedPtr<FJsonValue> BackgroundValue = Params->TryGetField(TEXT("preview_background"));
		if (!BackgroundValue.IsValid() || BackgroundValue->IsNull())
		{
			Background = nullptr;
		}
		else
		{
			FString BackgroundPath;
			if (!BackgroundValue->TryGetString(BackgroundPath) || BackgroundPath.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("preview_background must be a Texture2D path or null"));
			}
			FString LoadError;
			UObject* Asset = FUnrealMCPUtils::LoadAsset(BackgroundPath, LoadError);
			Background = Cast<UTexture2D>(Asset);
			if (!Background)
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError.IsEmpty() ? FString::Printf(TEXT("Texture was not found: %s"), *BackgroundPath) : LoadError);
			}
		}
		bBackground = true;
	}
	if (Params->HasField(TEXT("tick")))
	{
		const FString TickName = FUnrealMCPUtils::GetStringParam(Params, TEXT("tick"));
		if (!_WidgetHandler::ParseTick(TickName, Tick))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tick must be never or auto"));
		}
		bTick = true;
	}
	if (!bSizeMode && !bSize && !bBackground && !bTick)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one designer field is required"));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_WidgetHandler::DesignerDefaults(WidgetBlueprint))
	{
		const FUnrealMCPResult Compiled = _WidgetHandler::CompileForDesigner(WidgetBlueprint);
		if (!Compiled.bOk)
		{
			return Compiled;
		}
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Designer")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		auto ApplyDefaults = [&](UClass* Class)
		{
			UUserWidget* Defaults = Class ? Class->GetDefaultObject<UUserWidget>() : nullptr;
			if (!Defaults)
			{
				return;
			}
			Defaults->Modify();
			if (bSizeMode)
			{
				Defaults->DesignSizeMode = SizeMode;
			}
			if (bSize)
			{
				Defaults->DesignTimeSize = Size;
			}
			if (bBackground)
			{
				Defaults->PreviewBackground = Background;
			}
			if (bTick)
			{
				_WidgetHandler::SetTickFrequencyProperty(Defaults, Tick);
			}
		};
		ApplyDefaults(WidgetBlueprint->GeneratedClass);
		ApplyDefaults(WidgetBlueprint->SkeletonGeneratedClass);
		if (bTick)
		{
			_WidgetHandler::SetTickFrequencyProperty(WidgetBlueprint, Tick);
		}
		UUserWidget* Defaults = _WidgetHandler::DesignerDefaults(WidgetBlueprint);
		if (!Defaults)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), TEXT("Widget Blueprint did not produce a generated class"));
		}
		Payload = _WidgetHandler::DesignerToJson(WidgetBlueprint, Defaults);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

#include "Handlers/Blueprints/UnrealMCPWidgetCapture.inl"
#include "Handlers/Blueprints/UnrealMCPWidgetLayoutReport.inl"
