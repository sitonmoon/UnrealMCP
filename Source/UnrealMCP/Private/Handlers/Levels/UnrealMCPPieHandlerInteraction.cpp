// Methods split out of UnrealMCPPieHandler.cpp as an independent translation unit.
#include "Handlers/Levels/UnrealMCPPieHandler.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "CommonAnimatedSwitcher.h"
#include "CommonButtonBase.h"
#include "CommonRotator.h"
#include "CommonVisibilitySwitcher.h"
#include "CommonTabListWidgetBase.h"
#include "CommonWidgetCarousel.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/ActorComponent.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ListView.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/MenuAnchor.h"
#include "Components/MeshComponent.h"
#include "Components/PanelWidget.h"
#include "Components/PrimitiveComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/WidgetComponent.h"
#include "Engine/Selection.h"
#include "Utils/UnrealMCPWidgetCaps.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorBuildUtils.h"
#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "HAL/IConsoleManager.h"
#include "IAssetViewport.h"
#include "Kismet/GameplayStatics.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Slate/SceneViewport.h"
#include "InputCoreTypes.h"
#include "Widgets/SViewport.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

FUnrealMCPResult FUnrealMCPPieHandler::HandleClickWidget(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	UUserWidget* Widget = nullptr;
	FUnrealMCPResult FindError;
	if (!_PieHandler::FindPlayWidget(World, Name, Widget, FindError))
	{
		return FindError;
	}

	const FString Method = FUnrealMCPUtils::GetStringParam(Params, TEXT("method"), TEXT("broadcast"));
	if (!Method.Equals(TEXT("broadcast"), ESearchCase::IgnoreCase) && !Method.Equals(TEXT("pointer"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("method must be broadcast or pointer"));
	}

	const FString Control = FUnrealMCPUtils::GetStringParam(Params, TEXT("control"), TEXT("button")).ToLower();
	if (Control != TEXT("button"))
	{
		if (Control != TEXT("auto") && Control != TEXT("any") && Control != TEXT("checkbox")
			&& Control != TEXT("slider") && Control != TEXT("listview") && Control != TEXT("treeview")
			&& Control != TEXT("spinbox") && Control != TEXT("combobox") && Control != TEXT("scrollbox")
			&& Control != TEXT("switcher") && Control != TEXT("expandable_area")
			&& Control != TEXT("menu_anchor") && Control != TEXT("background_blur")
			&& Control != TEXT("throbber") && Control != TEXT("input_key_selector")
			&& Control != TEXT("multiline_text") && Control != TEXT("dynamic_entry_box")
			&& Control != TEXT("common_button") && Control != TEXT("common_rotator")
			&& Control != TEXT("common_tab_list") && Control != TEXT("common_carousel")
			&& Control != TEXT("common_nav_bar") && Control != TEXT("common_action")
			&& Control != TEXT("common_switcher"))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("control must be button, auto, any, checkbox, slider, listview, treeview, spinbox, combobox, scrollbox, switcher, expandable_area, menu_anchor, background_blur, throbber, input_key_selector, multiline_text, or dynamic_entry_box"));
		}
		const bool bHasEntryIndex = Params.IsValid() && Params->HasField(TEXT("entry_index"));
		if (bHasEntryIndex)
		{
			if (Control != TEXT("listview") && Control != TEXT("treeview")
				&& Control != TEXT("auto") && Control != TEXT("any"))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("entry_index requires control=listview or treeview"));
			}
			if (!Method.Equals(TEXT("pointer"), ESearchCase::IgnoreCase))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("entry_index only supports method=pointer"));
			}
		}
		int32 MaxControls = 64;
		FUnrealMCPResult MaxControlsError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_controls"), 64, 1, 128, MaxControls, MaxControlsError))
		{
			return MaxControlsError;
		}
		TArray<UWidget*> Controls;
		if (Widget->WidgetTree && Widget->WidgetTree->RootWidget)
		{
			_PieHandler::CollectControls(Widget->WidgetTree->RootWidget, Control, MaxControls, Controls);
		}
		if (Controls.Num() == 0)
		{
			TArray<FString> Candidates;
			if (Widget->WidgetTree)
			{
				Widget->WidgetTree->ForEachWidget([&Candidates](UWidget* Child)
				{
					if (Child && Candidates.Num() < 8)
					{
						Candidates.Add(Child->GetName());
					}
				});
			}
			return FUnrealMCPResult::Error(
				TEXT("ControlNotFound"),
				FString::Printf(TEXT("Widget '%s' contains no %s control"), *Name, *Control),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("control"),
					Control,
					FUnrealMCPUtils::SuggestNameMatches(Candidates, Control, 5)));
		}
		int32 ControlIndex = 0;
		FUnrealMCPResult ControlIndexError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("index"), 0, 0, MAX_int32, ControlIndex, ControlIndexError))
		{
			return ControlIndexError;
		}
		if (ControlIndex < 0 || ControlIndex >= Controls.Num())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("index must be from 0 to %d"), Controls.Num() - 1));
		}
		UWidget* TargetControl = Controls[ControlIndex];
		UWidget* EntryWidget = nullptr;
		int32 EntryDisplayIndex = INDEX_NONE;
		int32 EntryItemIndex = INDEX_NONE;
		FString EntryItemName;
		if (Params.IsValid() && Params->HasField(TEXT("entry_index")))
		{
			UListView* List = Cast<UListView>(TargetControl);
			if (!List)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("entry_index"));
				Details->SetStringField(TEXT("widget"), TargetControl->GetName());
				Details->SetStringField(
					TEXT("widget_class"),
					TargetControl->GetClass() ? TargetControl->GetClass()->GetName() : FString());
				Details->SetStringField(TEXT("expected"), TEXT("ListView, TileView, or TreeView"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("entry_index requires a ListView, TileView, or TreeView control"),
					Details);
			}
			double RawIndex = 0.0;
			const int32 ItemCount = List->GetNumItems();
			if (!Params->TryGetNumberField(TEXT("entry_index"), RawIndex)
				|| RawIndex != FMath::TruncToDouble(RawIndex)
				|| RawIndex < 0.0
				|| RawIndex >= static_cast<double>(ItemCount))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("entry_index"));
				Details->SetNumberField(TEXT("min"), 0);
				Details->SetNumberField(TEXT("max"), ItemCount - 1);
				Details->SetNumberField(TEXT("item_count"), ItemCount);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("entry_index must be an integer inside the list item range"),
					Details);
			}
			const int32 ItemIndex = static_cast<int32>(RawIndex);
			const TArray<UUserWidget*>& Displayed = List->GetDisplayedEntryWidgets();
			int32 FirstDisplayed = INDEX_NONE;
			int32 LastDisplayed = INDEX_NONE;
			for (int32 DisplayIndex = 0; DisplayIndex < Displayed.Num(); ++DisplayIndex)
			{
				UUserWidget* Candidate = Displayed[DisplayIndex];
				if (!Candidate)
				{
					continue;
				}
				IUserObjectListEntry* EntryInterface = Cast<IUserObjectListEntry>(Candidate);
				UObject* Item = EntryInterface ? EntryInterface->GetListItem<UObject>() : nullptr;
				const int32 CandidateIndex =
					Item ? List->GetListItems().IndexOfByKey(Item) : INDEX_NONE;
				if (CandidateIndex != INDEX_NONE)
				{
					FirstDisplayed = FirstDisplayed == INDEX_NONE
						? CandidateIndex
						: FMath::Min(FirstDisplayed, CandidateIndex);
					LastDisplayed = FMath::Max(LastDisplayed, CandidateIndex);
				}
				if (CandidateIndex == ItemIndex)
				{
					EntryWidget = Candidate;
					EntryDisplayIndex = DisplayIndex;
					EntryItemIndex = ItemIndex;
					EntryItemName = Item ? Item->GetName() : FString();
					break;
				}
			}
			if (!EntryWidget)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("entry_index"));
				Details->SetNumberField(TEXT("item_index"), ItemIndex);
				if (FirstDisplayed != INDEX_NONE)
				{
					Details->SetNumberField(TEXT("displayed_first"), FirstDisplayed);
					Details->SetNumberField(TEXT("displayed_last"), LastDisplayed);
				}
				Details->SetNumberField(TEXT("displayed_total"), Displayed.Num());
				Details->SetNumberField(TEXT("item_count"), ItemCount);
				return FUnrealMCPResult::Error(
					TEXT("EntryNotDisplayed"),
					FString::Printf(
						TEXT("Item %d is not displayed; scroll the list first with scroll_index"), ItemIndex),
					Details);
			}
			TargetControl = EntryWidget;
		}
		const bool bTouch = FUnrealMCPUtils::GetBoolParam(Params, TEXT("touch"), false);
		bool bClicked = false;
		bool bHandled = false;
		bool bBound = false;
		FString ClickPath;
		if (Method.Equals(TEXT("pointer"), ESearchCase::IgnoreCase))
		{
			FVector2D Center(0.0, 0.0);
			FVector2D Size(0.0, 0.0);
			bool bOnScreen = false;
			if (!_PieHandler::WidgetGeometryToViewport(
					World, TargetControl->GetCachedGeometry(), Center, Size, bOnScreen))
			{
				return FUnrealMCPResult::Error(
					TEXT("NoViewport"), TEXT("Game viewport Slate widget is unavailable"));
			}
			int32 UserIndex = 0;
			const FUnrealMCPResult PlayerResult = _PieHandler::ReadPlayerIndex(Params, UserIndex);
			if (!PlayerResult.bOk)
			{
				return PlayerResult;
			}
			FWidgetPath Path;
			FVector2D SlatePos(0.0, 0.0);
			FString PathError;
			if (!_PieHandler::LocatePointerPath(World, Center, UserIndex, Path, SlatePos, PathError))
			{
				return FUnrealMCPResult::Error(TEXT("OutsideViewport"), PathError);
			}
			TSet<FKey> Pressed;
			Pressed.Add(EKeys::LeftMouseButton);
			bool bDownHandled = false;
			_PieHandler::SendPointerEvent(
				Path, SlatePos, TEXT("down"), Pressed, EKeys::LeftMouseButton, UserIndex,
				bTouch, true, 0, bDownHandled);
			Pressed.Remove(EKeys::LeftMouseButton);
			bool bUpHandled = false;
			_PieHandler::SendPointerEvent(
				Path, SlatePos, TEXT("up"), Pressed, EKeys::LeftMouseButton, UserIndex,
				bTouch, false, 0, bUpHandled);
			bHandled = bDownHandled || bUpHandled;
			bClicked = true;
		}
		else if (UCheckBox* CheckBox = Cast<UCheckBox>(TargetControl))
		{
			const bool bChecked = !CheckBox->IsChecked();
			CheckBox->SetIsChecked(bChecked);
			CheckBox->OnCheckStateChanged.Broadcast(bChecked);
			bBound = CheckBox->OnCheckStateChanged.IsBound();
			bHandled = true;
			bClicked = true;
		}
		else if (USlider* Slider = Cast<USlider>(TargetControl))
		{
			if (!Params.IsValid() || !Params->HasField(TEXT("value")))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("slider broadcast requires value"));
			}
			const float Value = FMath::Clamp(
				static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("value"), 0.0)),
				Slider->MinValue,
				Slider->MaxValue);
			Slider->SetValue(Value);
			Slider->OnValueChanged.Broadcast(Value);
			bBound = Slider->OnValueChanged.IsBound();
			bHandled = true;
			bClicked = true;
		}
		else if (UButton* Button = Cast<UButton>(TargetControl))
		{
			bBound = Button->OnClicked.IsBound();
			Button->OnClicked.Broadcast();
			ClickPath = TEXT("OnClicked");
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonRotator* Rotator = Cast<UCommonRotator>(TargetControl))
		{
			const FString Direction =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("direction")).ToLower();
			if (Direction == TEXT("left") || Direction == TEXT("previous"))
			{
				Rotator->ShiftTextLeft();
				ClickPath = TEXT("ShiftTextLeft");
			}
			else if (Direction.IsEmpty() || Direction == TEXT("right") || Direction == TEXT("next"))
			{
				Rotator->ShiftTextRight();
				ClickPath = TEXT("ShiftTextRight");
			}
			else
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("direction must be left, right, previous, or next"));
			}
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonWidgetCarousel* Carousel = Cast<UCommonWidgetCarousel>(TargetControl))
		{
			double RawIndex = 0.0;
			const bool bHasIndex =
				Params.IsValid() && Params->HasField(TEXT("value"))
				&& Params->TryGetNumberField(TEXT("value"), RawIndex);
			const FString Direction =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("direction")).ToLower();
			if (bHasIndex)
			{
				if (RawIndex != FMath::TruncToDouble(RawIndex) || RawIndex < 0.0
					|| RawIndex >= Carousel->GetChildrenCount())
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("value"));
					Details->SetNumberField(TEXT("widget_count"), Carousel->GetChildrenCount());
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("value must be an integer carousel page index"),
						Details);
				}
				Carousel->SetActiveWidgetIndex(static_cast<int32>(RawIndex));
				ClickPath = TEXT("SetActiveWidgetIndex");
			}
			else if (Direction == TEXT("previous") || Direction == TEXT("left"))
			{
				Carousel->PreviousPage();
				ClickPath = TEXT("PreviousPage");
			}
			else if (Direction.IsEmpty() || Direction == TEXT("next") || Direction == TEXT("right"))
			{
				Carousel->NextPage();
				ClickPath = TEXT("NextPage");
			}
			else
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("direction must be next, previous, left, or right"));
			}
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonTabListWidgetBase* TabList = Cast<UCommonTabListWidgetBase>(TargetControl))
		{
			const FString TabId = FUnrealMCPUtils::GetStringParam(Params, TEXT("tab_id"));
			if (TabId.IsEmpty())
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("tab_id is required for control=common_tab_list"));
			}
			if (!TabList->SelectTabByID(FName(*TabId)))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("tab_id"));
				Details->SetStringField(TEXT("unknown"), TabId);
				return FUnrealMCPResult::Error(
					TEXT("TabNotFound"),
					FString::Printf(TEXT("tab '%s' is not registered"), *TabId),
					Details);
			}
			ClickPath = TEXT("SelectTabByID");
			bHandled = true;
			bClicked = true;
		}
		else if (UMenuAnchor* Anchor = Cast<UMenuAnchor>(TargetControl))
		{
			Anchor->ToggleOpen(false);
			ClickPath = TEXT("ToggleOpen");
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonAnimatedSwitcher* Switcher = Cast<UCommonAnimatedSwitcher>(TargetControl))
		{
			double RawIndex = 0.0;
			if (!Params.IsValid() || !Params->HasField(TEXT("value"))
				|| !Params->TryGetNumberField(TEXT("value"), RawIndex)
				|| RawIndex != FMath::TruncToDouble(RawIndex) || RawIndex < 0.0
				|| RawIndex >= Switcher->GetNumWidgets())
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("value"));
				Details->SetNumberField(TEXT("widget_count"), Switcher->GetNumWidgets());
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("common_switcher requires an integer value inside the page range"),
					Details);
			}
			Switcher->SetActiveWidgetIndex(static_cast<int32>(RawIndex));
			ClickPath = TEXT("SetActiveWidgetIndex");
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonVisibilitySwitcher* VisibilitySwitcher =
			Cast<UCommonVisibilitySwitcher>(TargetControl))
		{
			double RawIndex = 0.0;
			const int32 PageCount = VisibilitySwitcher->GetChildrenCount();
			if (!Params.IsValid() || !Params->HasField(TEXT("value"))
				|| !Params->TryGetNumberField(TEXT("value"), RawIndex)
				|| RawIndex != FMath::TruncToDouble(RawIndex) || RawIndex < 0.0
				|| RawIndex >= PageCount)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("value"));
				Details->SetNumberField(TEXT("widget_count"), PageCount);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("common_switcher requires an integer value inside the page range"),
					Details);
			}
			VisibilitySwitcher->SetActiveWidgetIndex(static_cast<int32>(RawIndex));
			ClickPath = TEXT("SetActiveWidgetIndex");
			bHandled = true;
			bClicked = true;
		}
		else if (UCommonButtonBase* CommonButton = Cast<UCommonButtonBase>(TargetControl))
		{
			bBound = CommonButton->OnClicked().IsBound();
			UFunction* ClickFunction = CommonButton->FindFunction(TEXT("HandleButtonClicked"));
			if (ClickFunction)
			{
				CommonButton->ProcessEvent(ClickFunction, nullptr);
				ClickPath = TEXT("HandleButtonClicked");
			}
			else
			{
				CommonButton->OnClicked().Broadcast();
				ClickPath = TEXT("OnClicked");
			}
			bHandled = true;
			bClicked = true;
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(
					TEXT("%s controls only support method=pointer"), *_PieHandler::ControlKindName(TargetControl)));
		}

		TArray<TSharedPtr<FJsonValue>> ControlRows;
		for (int32 RowIndex = 0; RowIndex < Controls.Num(); ++RowIndex)
		{
			ControlRows.Add(MakeShared<FJsonValueObject>(
				_PieHandler::ControlToJson(Controls[RowIndex], RowIndex)));
		}
		TSharedPtr<FJsonObject> ControlPayload = MakeShared<FJsonObject>();
		ControlPayload->SetStringField(TEXT("name"), Widget->GetName());
		ControlPayload->SetStringField(TEXT("path"), Widget->GetPathName());
		ControlPayload->SetStringField(
			TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		ControlPayload->SetStringField(TEXT("method"), Method.ToLower());
		ControlPayload->SetStringField(TEXT("control_kind"), Control);
		ControlPayload->SetNumberField(TEXT("index"), ControlIndex);
		ControlPayload->SetNumberField(TEXT("controls_total"), Controls.Num());
		ControlPayload->SetBoolField(TEXT("controls_truncated"), Controls.Num() >= MaxControls);
		ControlPayload->SetArrayField(TEXT("controls"), ControlRows);
		ControlPayload->SetObjectField(
			TEXT("control"), _PieHandler::ControlToJson(TargetControl, ControlIndex));
		ControlPayload->SetBoolField(TEXT("clicked"), bClicked);
		ControlPayload->SetBoolField(TEXT("handled"), bHandled);
		ControlPayload->SetBoolField(TEXT("bound"), bBound);
		ControlPayload->SetBoolField(TEXT("touch"), bTouch);
		if (!ClickPath.IsEmpty())
		{
			ControlPayload->SetStringField(TEXT("click_path"), ClickPath);
		}
		if (Cast<UMenuAnchor>(TargetControl))
		{
			ControlPayload->SetBoolField(TEXT("popup_entries_supported"), false);
		}
		if (EntryWidget)
		{
			TSharedPtr<FJsonObject> EntryJson = MakeShared<FJsonObject>();
			EntryJson->SetStringField(TEXT("entry_widget"), EntryWidget->GetName());
			EntryJson->SetNumberField(TEXT("entry_index"), EntryDisplayIndex);
			EntryJson->SetNumberField(TEXT("item_index"), EntryItemIndex);
			EntryJson->SetStringField(TEXT("item_name"), EntryItemName);
			ControlPayload->SetObjectField(TEXT("entry"), EntryJson);
		}
		_PieHandler::SetInstance(ControlPayload, Instance);
		return FUnrealMCPResult::Ok(ControlPayload);
	}

	TArray<UWidget*> Buttons;
	int32 MaxButtons = 64;
	FUnrealMCPResult MaxButtonsError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_buttons"), 64, 1, 128, MaxButtons, MaxButtonsError))
	{
		return MaxButtonsError;
	}
	_PieHandler::CollectButtons(Widget, MaxButtons, Buttons);
	if (Buttons.Num() == 0)
	{
		TArray<FString> Candidates;
		if (Widget->WidgetTree)
		{
			Widget->WidgetTree->ForEachWidgetAndDescendants([&Candidates](UWidget* Child)
			{
				if (Child && Candidates.Num() < 8 && Child->GetClass() && Child->GetClass()->GetName().Contains(TEXT("Button")))
				{
					Candidates.Add(Child->GetName());
				}
			});
		}
		return FUnrealMCPResult::Error(
			TEXT("ButtonNotFound"),
			FString::Printf(TEXT("Widget '%s' contains no UButton"), *Name),
			FUnrealMCPUtils::NotFoundDetails(TEXT("button"), Name, Candidates));
	}

	int32 ButtonIndex = 0;
	FUnrealMCPResult ButtonIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, ButtonIndex, ButtonIndexError))
	{
		return ButtonIndexError;
	}
	if (ButtonIndex < 0 || ButtonIndex >= Buttons.Num())
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("index must be from 0 to %d"), Buttons.Num() - 1));
	}

	UWorld* GeometryWorld = World;
	TArray<TSharedPtr<FJsonValue>> ButtonRows;
	for (int32 Index = 0; Index < Buttons.Num(); ++Index)
	{
		UWidget* Candidate = Buttons[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetStringField(TEXT("name"), Candidate->GetName());
		Row->SetStringField(TEXT("class"), Candidate->GetClass() ? Candidate->GetClass()->GetName() : FString());
		Row->SetStringField(TEXT("visibility"), _PieHandler::WidgetVisibilityName(Candidate->GetVisibility()));
		Row->SetBoolField(TEXT("is_enabled"), Candidate->GetIsEnabled());
		FVector2D Center(0.0, 0.0);
		FVector2D Size(0.0, 0.0);
		bool bOnScreen = false;
		if (_PieHandler::WidgetGeometryToViewport(GeometryWorld, Candidate->GetCachedGeometry(), Center, Size, bOnScreen))
		{
			Row->SetNumberField(TEXT("x"), Center.X);
			Row->SetNumberField(TEXT("y"), Center.Y);
			Row->SetNumberField(TEXT("width"), Size.X);
			Row->SetNumberField(TEXT("height"), Size.Y);
			Row->SetBoolField(TEXT("on_screen"), bOnScreen);
		}
		ButtonRows.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	UWidget* Button = Buttons[ButtonIndex];
	const TSharedPtr<FJsonObject> ButtonRow =
		StaticCastSharedPtr<FJsonObject>(ButtonRows[ButtonIndex]->AsObject());

	FVector2D Center(0.0, 0.0);
	FVector2D Size(0.0, 0.0);
	bool bOnScreen = false;
	const bool bHasGeometry =
		_PieHandler::WidgetGeometryToViewport(World, Button->GetCachedGeometry(), Center, Size, bOnScreen);

	bool bClicked = false;
	bool bHandled = false;
	bool bBound = false;
	FString ClickPath;
	const bool bTouch = FUnrealMCPUtils::GetBoolParam(Params, TEXT("touch"), false);
	TSharedPtr<FJsonObject> Leaf;
	if (Method.Equals(TEXT("pointer"), ESearchCase::IgnoreCase))
	{
		if (!bHasGeometry)
		{
			return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Game viewport Slate widget is unavailable"));
		}
		int32 UserIndex = 0;
		const FUnrealMCPResult PlayerResult = _PieHandler::ReadPlayerIndex(Params, UserIndex);
		if (!PlayerResult.bOk)
		{
			return PlayerResult;
		}
		FWidgetPath Path;
		FVector2D SlatePos(0.0, 0.0);
		FString PathError;
		if (!_PieHandler::LocatePointerPath(World, Center, UserIndex, Path, SlatePos, PathError))
		{
			return FUnrealMCPResult::Error(TEXT("OutsideViewport"), PathError);
		}
		TMap<const SWidget*, UWidget*> WidgetMap;
		_PieHandler::CollectSlateWidgetMap(World, 2000, WidgetMap);
		TSet<FKey> Pressed;
		Pressed.Add(EKeys::LeftMouseButton);
		bool bDownHandled = false;
		_PieHandler::SendPointerEvent(Path, SlatePos, TEXT("down"), Pressed, EKeys::LeftMouseButton, UserIndex, bTouch, true, 0, bDownHandled);
		Pressed.Remove(EKeys::LeftMouseButton);
		bool bUpHandled = false;
		_PieHandler::SendPointerEvent(Path, SlatePos, TEXT("up"), Pressed, EKeys::LeftMouseButton, UserIndex, bTouch, false, 0, bUpHandled);
		bHandled = bDownHandled || bUpHandled;
		bClicked = true;
		Leaf = _PieHandler::SlateWidgetRow(Path.Widgets.Last().Widget.Get(), WidgetMap);
	}
	else
	{
		if (UButton* NativeButton = Cast<UButton>(Button))
		{
			bBound = NativeButton->OnClicked.IsBound();
			NativeButton->OnClicked.Broadcast();
			ClickPath = TEXT("OnClicked");
		}
		else if (UCommonButtonBase* CommonButton = Cast<UCommonButtonBase>(Button))
		{
			bBound = CommonButton->OnClicked().IsBound();
			UFunction* ClickFunction = CommonButton->FindFunction(TEXT("HandleButtonClicked"));
			if (ClickFunction)
			{
				CommonButton->ProcessEvent(ClickFunction, nullptr);
				ClickPath = TEXT("HandleButtonClicked");
			}
			else
			{
				CommonButton->OnClicked().Broadcast();
				ClickPath = TEXT("OnClicked");
			}
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(
					TEXT("'%s' is not a clickable button"),
					*Button->GetName()),
				[&]()
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(
						TEXT("widget_class"),
						Button->GetClass() ? Button->GetClass()->GetName() : FString());
					Details->SetArrayField(
						TEXT("allowed"),
						{MakeShared<FJsonValueString>(TEXT("Button")),
						 MakeShared<FJsonValueString>(TEXT("CommonButtonBase"))});
					return Details;
				}());
		}
		bHandled = true;
		bClicked = true;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Widget->GetName());
	Payload->SetStringField(TEXT("path"), Widget->GetPathName());
	Payload->SetStringField(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
	Payload->SetStringField(TEXT("method"), Method.ToLower());
	Payload->SetNumberField(TEXT("index"), ButtonIndex);
	Payload->SetNumberField(TEXT("buttons_total"), Buttons.Num());
	Payload->SetBoolField(TEXT("buttons_truncated"), Buttons.Num() >= MaxButtons);
	Payload->SetArrayField(TEXT("buttons"), ButtonRows);
	if (ButtonRow.IsValid())
	{
		Payload->SetObjectField(TEXT("button"), ButtonRow);
	}
	Payload->SetBoolField(TEXT("clicked"), bClicked);
	Payload->SetBoolField(TEXT("handled"), bHandled);
	Payload->SetBoolField(TEXT("touch"), bTouch);
	Payload->SetBoolField(TEXT("bound"), bBound);
	Payload->SetBoolField(TEXT("on_screen"), bOnScreen);
	Payload->SetStringField(TEXT("button_kind"), _WidgetCaps::ControlKindFor(Button));
	if (!ClickPath.IsEmpty())
	{
		Payload->SetStringField(TEXT("click_path"), ClickPath);
	}
	if (Leaf.IsValid())
	{
		Payload->SetObjectField(TEXT("leaf"), Leaf);
	}
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleHitTest(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	const FString WidgetOwnerName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("widget_owner"));
	const bool bWidgetSelector = !WidgetName.IsEmpty();
	const bool bCoordinateInput = Params.IsValid()
		&& (Params->HasField(TEXT("x")) || Params->HasField(TEXT("y")));
	if (bWidgetSelector && bCoordinateInput)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("widget cannot be combined with x and y"));
	}
	UWidget* HitTarget = nullptr;
	FVector2D HitCenter(0.0, 0.0);
	FVector2D HitSize(0.0, 0.0);
	bool bHitOnScreen = false;
	if (bWidgetSelector)
	{
		UUserWidget* OwnerWidget = nullptr;
		if (!WidgetOwnerName.IsEmpty())
		{
			FUnrealMCPResult FindError;
			if (!_PieHandler::FindPlayWidget(World, WidgetOwnerName, OwnerWidget, FindError))
			{
				return FindError;
			}
		}
		else
		{
			FUnrealMCPResult FindError;
			if (_PieHandler::FindPlayWidget(World, WidgetName, OwnerWidget, FindError))
			{
				HitTarget = OwnerWidget->WidgetTree ? OwnerWidget->WidgetTree->RootWidget : OwnerWidget;
			}
			else
			{
				TArray<UUserWidget*> Widgets;
				bool bScanTruncated = false;
				_PieHandler::CollectPlayWidgets(World, 2000, Widgets, bScanTruncated);
				TArray<UWidget*> Matches;
				for (UUserWidget* Candidate : Widgets)
				{
					FUnrealMCPResult CandidateError;
					UWidget* Found = _PieHandler::FindDescendantWidget(
						Candidate, WidgetName, CandidateError);
					if (Found)
					{
						Matches.AddUnique(Found);
					}
				}
				if (Matches.Num() == 0)
				{
					TArray<FString> Candidates;
					for (const UUserWidget* Candidate : Widgets)
					{
						Candidates.Add(Candidate->GetName());
					}
					return FUnrealMCPResult::Error(
						TEXT("WidgetNotFound"),
						FString::Printf(TEXT("No play-world widget named '%s'"), *WidgetName),
						FUnrealMCPUtils::NotFoundDetails(
							TEXT("widget"),
							WidgetName,
							FUnrealMCPUtils::SuggestNameMatches(Candidates, WidgetName, 5)));
				}
				if (Matches.Num() > 1)
				{
					TArray<TSharedPtr<FJsonValue>> Paths;
					for (const UWidget* Match : Matches)
					{
						Paths.Add(MakeShared<FJsonValueString>(_PieHandler::WidgetPath(Match)));
					}
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetArrayField(TEXT("paths"), Paths);
					return FUnrealMCPResult::Error(
						TEXT("WidgetAmbiguous"),
						FString::Printf(
							TEXT("'%s' matches %d widgets; pass widget_owner"),
							*WidgetName,
							Matches.Num()),
						Details);
				}
				HitTarget = Matches[0];
			}
		}
		if (!HitTarget)
		{
			FUnrealMCPResult FindError;
			HitTarget = _PieHandler::FindDescendantWidget(OwnerWidget, WidgetName, FindError);
			if (!HitTarget)
			{
				return FindError;
			}
		}
		if (!_PieHandler::WidgetGeometryToViewport(
				World, HitTarget->GetCachedGeometry(), HitCenter, HitSize, bHitOnScreen))
		{
			const UWidgetComponent* Component =
				_PieHandler::FindWidgetComponent(World, HitTarget);
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("widget"), HitTarget->GetName());
			Details->SetStringField(
				TEXT("space"),
				Component && Component->GetWidgetSpace() == EWidgetSpace::World
					? TEXT("world")
					: TEXT("screen"));
			return FUnrealMCPResult::Error(
				TEXT("NotInViewport"), TEXT("The widget has no viewport geometry"), Details);
		}
		if (!bHitOnScreen)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("widget"), HitTarget->GetName());
			Details->SetNumberField(TEXT("x"), HitCenter.X);
			Details->SetNumberField(TEXT("y"), HitCenter.Y);
			return FUnrealMCPResult::Error(
				TEXT("WidgetOffscreen"), TEXT("The widget is outside the viewport"), Details);
		}
	}

	const FVector2D Pos(
		bWidgetSelector ? HitCenter.X : FUnrealMCPUtils::GetNumberParam(Params, TEXT("x"), 0.0),
		bWidgetSelector ? HitCenter.Y : FUnrealMCPUtils::GetNumberParam(Params, TEXT("y"), 0.0));

	FVector2D ViewportSize(0.0, 0.0);
	if (!_PieHandler::GetViewportSize(World, ViewportSize))
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Game viewport Slate widget is unavailable"));
	}
	TSharedPtr<FJsonObject> ViewportJson = MakeShared<FJsonObject>();
	ViewportJson->SetNumberField(TEXT("x"), ViewportSize.X);
	ViewportJson->SetNumberField(TEXT("y"), ViewportSize.Y);
	if (Pos.X < 0.0 || Pos.Y < 0.0 || Pos.X > ViewportSize.X || Pos.Y > ViewportSize.Y)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("x"), Pos.X);
		Details->SetNumberField(TEXT("y"), Pos.Y);
		Details->SetObjectField(TEXT("viewport"), ViewportJson);
		return FUnrealMCPResult::Error(
			TEXT("OutsideViewport"),
			FString::Printf(TEXT("(%.1f, %.1f) is outside the %.0fx%.0f viewport"), Pos.X, Pos.Y, ViewportSize.X, ViewportSize.Y),
			Details);
	}

	int32 UserIndex = 0;
	const FUnrealMCPResult PlayerResult = _PieHandler::ReadPlayerIndex(Params, UserIndex);
	if (!PlayerResult.bOk)
	{
		return PlayerResult;
	}
	FWidgetPath Path;
	FVector2D SlatePos(0.0, 0.0);
	FString PathError;
	if (!_PieHandler::LocatePointerPath(World, Pos, UserIndex, Path, SlatePos, PathError))
	{
		return FUnrealMCPResult::Error(TEXT("NoWidgetPath"), PathError);
	}

	TMap<const SWidget*, UWidget*> WidgetMap;
	_PieHandler::CollectSlateWidgetMap(World, 2000, WidgetMap);

	int32 MaxChain = 8;
	FUnrealMCPResult MaxChainError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_chain"), 8, 1, 32, MaxChain, MaxChainError))
	{
		return MaxChainError;
	}
	const int32 ChainTotal = Path.Widgets.Num();
	TArray<TSharedPtr<FJsonValue>> Chain;
	for (int32 Index = ChainTotal - 1; Index >= 0 && Chain.Num() < MaxChain; --Index)
	{
		Chain.Add(MakeShareable(new FJsonValueObject(
			_PieHandler::SlateWidgetRow(Path.Widgets[Index].Widget.Get(), WidgetMap))));
	}

	TSharedPtr<SViewport> ViewportWidget;
	FGeometry ViewportGeometry;
	const bool bHasViewport = _PieHandler::GetViewportSlateWidget(World, ViewportWidget, ViewportGeometry);
	const bool bOnGameViewport =
		bHasViewport && &Path.Widgets.Last().Widget.Get() == ViewportWidget.Get();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("x"), Pos.X);
	Payload->SetNumberField(TEXT("y"), Pos.Y);
	Payload->SetObjectField(TEXT("viewport"), ViewportJson);
	Payload->SetBoolField(TEXT("is_game_viewport"), bOnGameViewport);
	Payload->SetNumberField(TEXT("chain_total"), ChainTotal);
	Payload->SetBoolField(TEXT("chain_truncated"), Chain.Num() < ChainTotal);
	Payload->SetArrayField(TEXT("chain"), Chain);
	if (Chain.Num() > 0)
	{
		Payload->SetObjectField(TEXT("leaf"), Chain[0]->AsObject());
	}
	if (HitTarget)
	{
		TSharedPtr<FJsonObject> TargetJson = MakeShared<FJsonObject>();
		TargetJson->SetStringField(TEXT("name"), HitTarget->GetName());
		TargetJson->SetStringField(
			TEXT("class"), HitTarget->GetClass() ? HitTarget->GetClass()->GetName() : FString());
		TargetJson->SetStringField(TEXT("path"), _PieHandler::WidgetPath(HitTarget));
		TSharedPtr<FJsonObject> CenterJson = MakeShared<FJsonObject>();
		CenterJson->SetNumberField(TEXT("x"), HitCenter.X);
		CenterJson->SetNumberField(TEXT("y"), HitCenter.Y);
		TargetJson->SetObjectField(TEXT("center"), CenterJson);
		TargetJson->SetBoolField(TEXT("on_screen"), bHitOnScreen);
		Payload->SetObjectField(TEXT("target"), TargetJson);
		bool bHitsTarget = false;
		const TSharedPtr<SWidget> TargetSlate = HitTarget->GetCachedWidget();
		if (TargetSlate.IsValid())
		{
			for (int32 Index = 0; Index < Path.Widgets.Num(); ++Index)
			{
				if (&Path.Widgets[Index].Widget.Get() == TargetSlate.Get())
				{
					bHitsTarget = true;
					break;
				}
			}
		}
		Payload->SetBoolField(TEXT("hits_target"), bHitsTarget);
	}

	APlayerController* Controller = nullptr;
	FString ControllerError;
	if (!_PieHandler::ResolvePlayerController(World, Params, Controller, ControllerError))
	{
		Payload->SetStringField(TEXT("world_unavailable"), ControllerError);
		_PieHandler::SetInstance(Payload, Instance);
		return FUnrealMCPResult::Ok(Payload);
	}

	const FString ChannelName = FUnrealMCPUtils::GetStringParam(Params, TEXT("trace_channel"), TEXT("visibility"));
	ECollisionChannel Channel = ECC_Visibility;
	if (!FUnrealMCPUtils::ParseTraceChannel(ChannelName, Channel))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("trace_channel must be visibility, camera, world_static, or world_dynamic"));
	}

	TSharedPtr<FJsonObject> WorldJson = MakeShared<FJsonObject>();
	WorldJson->SetStringField(TEXT("trace_channel"), ChannelName.IsEmpty() ? TEXT("visibility") : ChannelName.ToLower());
	FHitResult Hit;
	if (Controller->GetHitResultAtScreenPosition(FVector2D(Pos.X, Pos.Y), Channel, true, Hit))
	{
		WorldJson->SetBoolField(TEXT("blocked"), true);
		WorldJson->SetStringField(TEXT("actor"), Hit.GetActor() ? Hit.GetActor()->GetName() : FString());
		WorldJson->SetStringField(TEXT("actor_label"), Hit.GetActor() ? Hit.GetActor()->GetActorLabel() : FString());
		WorldJson->SetStringField(TEXT("actor_class"), Hit.GetActor() && Hit.GetActor()->GetClass() ? Hit.GetActor()->GetClass()->GetName() : FString());
		WorldJson->SetStringField(TEXT("component"), Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString());
		WorldJson->SetStringField(TEXT("bone"), Hit.BoneName.ToString());
		WorldJson->SetNumberField(TEXT("distance"), Hit.Distance);
		WorldJson->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Hit.ImpactPoint));
		WorldJson->SetObjectField(TEXT("normal"), FUnrealMCPUtils::VectorToJson(Hit.ImpactNormal));
		WorldJson->SetStringField(
			TEXT("physical_material"),
			Hit.PhysMaterial.IsValid() ? Hit.PhysMaterial->GetName() : FString());
	}
	else
	{
		WorldJson->SetBoolField(TEXT("blocked"), false);
	}
	Payload->SetObjectField(TEXT("world"), WorldJson);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandlePointer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const TArray<TSharedPtr<FJsonValue>>* Events = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("events"), Events) || !Events)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("events must be an array of pointer events"));
	}
	if (Events->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("events must contain at least one event"));
	}
	if (Events->Num() > 32)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyItems"), TEXT("events accepts at most 32 entries"));
	}

	FVector2D ViewportSize(0.0, 0.0);
	if (!_PieHandler::GetViewportSize(World, ViewportSize))
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Game viewport Slate widget is unavailable"));
	}

	int32 UserIndex = 0;
	const FUnrealMCPResult PlayerResult = _PieHandler::ReadPlayerIndex(Params, UserIndex);
	if (!PlayerResult.bOk)
	{
		return PlayerResult;
	}
	auto ReadBoundedInt = [&Params](const TCHAR* Key, int32 Min, int32 Max, int32 DefaultValue, int32& OutValue) -> FUnrealMCPResult
	{
		bool bPresent = false;
		OutValue = DefaultValue;
		FString ParamError;
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, Key, bPresent, OutValue, ParamError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamError, Details);
		}
		if (bPresent && (OutValue < Min || OutValue > Max))
		{
			Details->SetNumberField(TEXT("min"), Min);
			Details->SetNumberField(TEXT("max"), Max);
			Details->SetNumberField(TEXT("got"), OutValue);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be from %d to %d"), Key, Min, Max),
				Details);
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	};

	const bool bDefaultTouch = FUnrealMCPUtils::GetBoolParam(Params, TEXT("touch"), false);
	int32 IntervalMs = 0;
	const FUnrealMCPResult IntervalResult = ReadBoundedInt(TEXT("interval_ms"), 0, 1000, 0, IntervalMs);
	if (!IntervalResult.bOk)
	{
		return IntervalResult;
	}
	int32 DefaultTouchIndex = 0;
	const FUnrealMCPResult TouchIndexResult = ReadBoundedInt(TEXT("touch_index"), 0, 9, 0, DefaultTouchIndex);
	if (!TouchIndexResult.bOk)
	{
		return TouchIndexResult;
	}
	int32 SleepBudgetMs = 2000;
	TSet<int32> ActiveTouches;
	TMap<const SWidget*, UWidget*> WidgetMap;
	_PieHandler::CollectSlateWidgetMap(World, 2000, WidgetMap);

	TSet<FKey> Pressed;
	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 EventIndex = 0;
	int32 FailedEvents = 0;
	for (const TSharedPtr<FJsonValue>& EventValue : *Events)
	{
		const TSharedPtr<FJsonObject> Event =
			EventValue.IsValid() && EventValue->Type == EJson::Object ? EventValue->AsObject() : nullptr;
		if (!Event.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("events[%d] must be an object"), EventIndex));
		}

		const FString Type = FUnrealMCPUtils::GetStringParam(Event, TEXT("type"), TEXT("click"));
		const FString ButtonName = FUnrealMCPUtils::GetStringParam(Event, TEXT("button"), TEXT("left"));
		FKey ButtonKey = EKeys::LeftMouseButton;
		if (ButtonName.Equals(TEXT("right"), ESearchCase::IgnoreCase))
		{
			ButtonKey = EKeys::RightMouseButton;
		}
		else if (!ButtonName.Equals(TEXT("left"), ESearchCase::IgnoreCase) && !ButtonName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("button must be left or right"));
		}

		const FVector2D Pos(
			FUnrealMCPUtils::GetNumberParam(Event, TEXT("x"), 0.0),
			FUnrealMCPUtils::GetNumberParam(Event, TEXT("y"), 0.0));
		if (Pos.X < 0.0 || Pos.Y < 0.0 || Pos.X > ViewportSize.X || Pos.Y > ViewportSize.Y)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("x"), Pos.X);
			Details->SetNumberField(TEXT("y"), Pos.Y);
			Details->SetNumberField(TEXT("viewport_x"), ViewportSize.X);
			Details->SetNumberField(TEXT("viewport_y"), ViewportSize.Y);
			return FUnrealMCPResult::Error(
				TEXT("OutsideViewport"),
				FString::Printf(
					TEXT("(%.1f, %.1f) is outside the %.0fx%.0f viewport"),
					Pos.X, Pos.Y, ViewportSize.X, ViewportSize.Y),
				Details);
		}

		const bool bTouch = FUnrealMCPUtils::GetBoolParam(Event, TEXT("touch"), bDefaultTouch);
		bool bTouchIndexPresent = false;
		int32 TouchIndex = DefaultTouchIndex;
		FString TouchIndexError;
		if (!FUnrealMCPUtils::TryReadPresentInt(Event, TEXT("touch_index"), bTouchIndexPresent, TouchIndex, TouchIndexError))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("touch_index"));
			Details->SetNumberField(TEXT("index"), EventIndex);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TouchIndexError, Details);
		}
		if (bTouchIndexPresent && (TouchIndex < 0 || TouchIndex > 9))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("touch_index"));
			Details->SetNumberField(TEXT("index"), EventIndex);
			Details->SetNumberField(TEXT("min"), 0);
			Details->SetNumberField(TEXT("max"), 9);
			Details->SetNumberField(TEXT("got"), TouchIndex);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("touch_index must be from 0 to 9"),
				Details);
		}

		if (Type.Equals(TEXT("wheel"), ESearchCase::IgnoreCase))
		{
			if (bTouch)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("touch"));
				Details->SetNumberField(TEXT("index"), EventIndex);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("wheel cannot be combined with touch"), Details);
			}
			double Delta = 1.0;
			if (Event->HasField(TEXT("delta")))
			{
				if (!Event->TryGetNumberField(TEXT("delta"), Delta)
					|| !FMath::IsFinite(Delta) || Delta == 0.0
					|| FMath::Abs(Delta) > 10.0)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("delta"));
					Details->SetNumberField(TEXT("index"), EventIndex);
					Details->SetNumberField(TEXT("min"), -10);
					Details->SetNumberField(TEXT("max"), 10);
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("wheel delta must be a finite number from -10 to 10 and not 0"),
						Details);
				}
			}
			FWidgetPath WheelPath;
			FVector2D WheelSlatePos(0.0, 0.0);
			FString WheelPathError;
			const bool bWheelPath =
				_PieHandler::LocatePointerPath(World, Pos, UserIndex, WheelPath, WheelSlatePos, WheelPathError);
			bool bWheelHandled = false;
			if (bWheelPath)
			{
				const FPointerEvent WheelEvent(
					static_cast<uint32>(UserIndex),
					0,
					WheelSlatePos,
					WheelSlatePos,
					Pressed,
					EKeys::Invalid,
					static_cast<float>(Delta),
					FModifierKeysState());
				bWheelHandled = FSlateApplication::Get().RouteMouseWheelOrGestureEvent(
					WheelPath, WheelEvent, nullptr).IsEventHandled();
			}
			else
			{
				++FailedEvents;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("index"), EventIndex);
			Row->SetStringField(TEXT("type"), TEXT("wheel"));
			Row->SetNumberField(TEXT("x"), Pos.X);
			Row->SetNumberField(TEXT("y"), Pos.Y);
			Row->SetNumberField(TEXT("delta"), Delta);
			Row->SetBoolField(TEXT("handled"), bWheelHandled);
			Row->SetBoolField(TEXT("touch"), false);
			Row->SetNumberField(TEXT("steps"), 0);
			Row->SetBoolField(TEXT("path_ok"), bWheelPath);
			Row->SetNumberField(TEXT("path_failures"), bWheelPath ? 0 : 1);
			if (bWheelPath && WheelPath.Widgets.Num() > 0)
			{
				Row->SetObjectField(
					TEXT("leaf"),
					_PieHandler::SlateWidgetRow(WheelPath.Widgets.Last().Widget.Get(), WidgetMap));
			}
			Rows.Add(MakeShareable(new FJsonValueObject(Row)));
			++EventIndex;
			continue;
		}

		TArray<TPair<FString, FVector2D>> Steps;
		if (Type.Equals(TEXT("move"), ESearchCase::IgnoreCase))
		{
			Steps.Emplace(TEXT("move"), Pos);
		}
		else if (Type.Equals(TEXT("down"), ESearchCase::IgnoreCase))
		{
			Steps.Emplace(TEXT("down"), Pos);
		}
		else if (Type.Equals(TEXT("up"), ESearchCase::IgnoreCase))
		{
			Steps.Emplace(TEXT("up"), Pos);
		}
		else if (Type.Equals(TEXT("click"), ESearchCase::IgnoreCase))
		{
			Steps.Emplace(TEXT("move"), Pos);
			Steps.Emplace(TEXT("down"), Pos);
			Steps.Emplace(TEXT("up"), Pos);
		}
		else if (Type.Equals(TEXT("drag"), ESearchCase::IgnoreCase))
		{
			const FVector2D To(
				FUnrealMCPUtils::GetNumberParam(Event, TEXT("to_x"), Pos.X),
				FUnrealMCPUtils::GetNumberParam(Event, TEXT("to_y"), Pos.Y));
			bool bStepsPresent = false;
			int32 StepCount = 8;
			FString StepsError;
			if (!FUnrealMCPUtils::TryReadPresentInt(Event, TEXT("steps"), bStepsPresent, StepCount, StepsError))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("steps"));
				Details->SetNumberField(TEXT("index"), EventIndex);
				Details->SetStringField(TEXT("field"), TEXT("steps"));
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), StepsError, Details);
			}
			if (bStepsPresent && (StepCount < 1 || StepCount > 32))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("steps"));
				Details->SetNumberField(TEXT("index"), EventIndex);
				Details->SetStringField(TEXT("field"), TEXT("steps"));
				Details->SetNumberField(TEXT("min"), 1);
				Details->SetNumberField(TEXT("max"), 32);
				Details->SetNumberField(TEXT("got"), StepCount);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("events[%d].steps must be from 1 to 32"), EventIndex),
					Details);
			}
			Steps.Emplace(TEXT("move"), Pos);
			Steps.Emplace(TEXT("down"), Pos);
			for (int32 Step = 1; Step <= StepCount; ++Step)
			{
				const double Alpha = static_cast<double>(Step) / static_cast<double>(StepCount);
				Steps.Emplace(
					TEXT("move"),
					FVector2D(FMath::Lerp(Pos.X, To.X, Alpha), FMath::Lerp(Pos.Y, To.Y, Alpha)));
			}
			Steps.Emplace(TEXT("up"), To);
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("type must be move, down, up, click, or drag"));
		}

		bool bHandled = false;
		int32 PathFailures = 0;
		TSharedPtr<FJsonObject> Leaf;
		for (int32 StepIndex = 0; StepIndex < Steps.Num(); ++StepIndex)
		{
			const TPair<FString, FVector2D>& Step = Steps[StepIndex];
			// A touch move carries the pressed state, so a leading "move" step of a click or
			// drag would start a touch of its own and swallow the following down/up.
			if (bTouch && Step.Key == TEXT("move") && StepIndex == 0 &&
				!Type.Equals(TEXT("move"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (StepIndex > 0 && IntervalMs > 0 && SleepBudgetMs > 0)
			{
				// Runs on the game thread, so this only separates delivery times; the loop is
				// blocked meanwhile and ticks resume after the batch returns.
				const int32 WaitMs = FMath::Min(IntervalMs, SleepBudgetMs);
				FPlatformProcess::Sleep(static_cast<float>(WaitMs) / 1000.0f);
				SleepBudgetMs -= WaitMs;
			}
			FWidgetPath Path;
			FVector2D SlatePos(0.0, 0.0);
			FString PathError;
			if (!_PieHandler::LocatePointerPath(World, Step.Value, UserIndex, Path, SlatePos, PathError))
			{
				++PathFailures;
				continue;
			}
			if (Step.Key == TEXT("down"))
			{
				Pressed.Add(ButtonKey);
				ActiveTouches.Add(TouchIndex);
			}
			else if (Step.Key == TEXT("up"))
			{
				Pressed.Remove(ButtonKey);
				ActiveTouches.Remove(TouchIndex);
			}
			bool bStepHandled = false;
			_PieHandler::SendPointerEvent(
				Path,
				SlatePos,
				Step.Key,
				Pressed,
				Step.Key == TEXT("move") ? FKey() : ButtonKey,
				UserIndex,
				bTouch,
				ActiveTouches.Contains(TouchIndex),
				TouchIndex,
				bStepHandled);
			bHandled = bHandled || bStepHandled;
			Leaf = _PieHandler::SlateWidgetRow(Path.Widgets.Last().Widget.Get(), WidgetMap);
		}

		if (PathFailures == Steps.Num())
		{
			++FailedEvents;
		}

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), EventIndex);
		Row->SetStringField(TEXT("type"), Type.ToLower());
		Row->SetStringField(TEXT("button"), ButtonName.IsEmpty() ? TEXT("left") : ButtonName.ToLower());
		Row->SetNumberField(TEXT("x"), Pos.X);
		Row->SetNumberField(TEXT("y"), Pos.Y);
		Row->SetBoolField(TEXT("handled"), bHandled);
		Row->SetBoolField(TEXT("touch"), bTouch);
		Row->SetNumberField(TEXT("touch_index"), TouchIndex);
		Row->SetNumberField(TEXT("steps"), Steps.Num());
		Row->SetBoolField(TEXT("path_ok"), PathFailures == 0);
		Row->SetNumberField(TEXT("path_failures"), PathFailures);
		if (Leaf.IsValid())
		{
			Row->SetObjectField(TEXT("leaf"), Leaf);
		}
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
		++EventIndex;
	}

	if (FailedEvents == Rows.Num())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("viewport_x"), ViewportSize.X);
		Details->SetNumberField(TEXT("viewport_y"), ViewportSize.Y);
		return FUnrealMCPResult::Error(
			TEXT("NoWidgetPath"),
			TEXT("No widget path was found for any pointer event"),
			Details);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("viewport_x"), ViewportSize.X);
	Payload->SetNumberField(TEXT("viewport_y"), ViewportSize.Y);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetNumberField(TEXT("failed"), FailedEvents);
	Payload->SetNumberField(TEXT("failed_count"), FailedEvents);
	Payload->SetBoolField(TEXT("touch"), bDefaultTouch);
	Payload->SetNumberField(TEXT("interval_ms"), IntervalMs);
	Payload->SetArrayField(TEXT("events"), Rows);
	Payload->SetNumberField(TEXT("pressed_buttons_remaining"), Pressed.Num());
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleProject(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	APlayerController* Controller = nullptr;
	FString ControllerError;
	if (!_PieHandler::ResolvePlayerController(World, Params, Controller, ControllerError))
	{
		return FUnrealMCPResult::Error(TEXT("PlayerNotFound"), ControllerError);
	}

	FVector2D ViewportSize(0.0, 0.0);
	const bool bHasViewport = _PieHandler::GetViewportSize(World, ViewportSize);
	const FString Mode = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("world_to_screen"));

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	if (bHasViewport)
	{
		TSharedPtr<FJsonObject> ViewportJson = MakeShared<FJsonObject>();
		ViewportJson->SetNumberField(TEXT("x"), ViewportSize.X);
		ViewportJson->SetNumberField(TEXT("y"), ViewportSize.Y);
		Payload->SetObjectField(TEXT("viewport"), ViewportJson);
	}
	Payload->SetStringField(TEXT("mode"), Mode.ToLower());

	if (Mode.Equals(TEXT("world_to_screen"), ESearchCase::IgnoreCase))
	{
		TArray<TSharedPtr<FJsonValue>> PointRows;
		const TArray<TSharedPtr<FJsonValue>>* Locations = nullptr;
		if (Params->TryGetArrayField(TEXT("locations"), Locations) && Locations)
		{
			int32 Index = 0;
			for (const TSharedPtr<FJsonValue>& Value : *Locations)
			{
				const TSharedPtr<FJsonObject> Point =
					Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
				if (!Point.IsValid())
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("locations[%d] must be an object with x, y, z"), Index));
				}
				const FVector WorldPoint(
					FUnrealMCPUtils::GetNumberParam(Point, TEXT("x"), 0.0),
					FUnrealMCPUtils::GetNumberParam(Point, TEXT("y"), 0.0),
					FUnrealMCPUtils::GetNumberParam(Point, TEXT("z"), 0.0));
				FVector2D Screen(0.0, 0.0);
				const bool bProjected = UGameplayStatics::ProjectWorldToScreen(Controller, WorldPoint, Screen, false);
				const bool bOnScreen = bProjected && bHasViewport &&
					Screen.X >= 0.0 && Screen.Y >= 0.0 && Screen.X <= ViewportSize.X && Screen.Y <= ViewportSize.Y;

				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetNumberField(TEXT("index"), Index);
				Row->SetObjectField(TEXT("world"), FUnrealMCPUtils::VectorToJson(WorldPoint));
				Row->SetBoolField(TEXT("projected"), bProjected);
				Row->SetNumberField(TEXT("x"), Screen.X);
				Row->SetNumberField(TEXT("y"), Screen.Y);
				Row->SetBoolField(TEXT("on_screen"), bOnScreen);
				PointRows.Add(MakeShareable(new FJsonValueObject(Row)));
				++Index;
			}
			Payload->SetNumberField(TEXT("count"), PointRows.Num());
			Payload->SetArrayField(TEXT("points"), PointRows);
			_PieHandler::SetInstance(Payload, Instance);
			return FUnrealMCPResult::Ok(Payload);
		}

		const TSharedPtr<FJsonObject> Single = FUnrealMCPUtils::GetObjectParam(Params, TEXT("location"));
		if (!Single.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("world_to_screen needs locations (array) or location (object)"));
		}
		const FVector WorldPoint(
			FUnrealMCPUtils::GetNumberParam(Single, TEXT("x"), 0.0),
			FUnrealMCPUtils::GetNumberParam(Single, TEXT("y"), 0.0),
			FUnrealMCPUtils::GetNumberParam(Single, TEXT("z"), 0.0));
		FVector2D Screen(0.0, 0.0);
		const bool bProjected = UGameplayStatics::ProjectWorldToScreen(Controller, WorldPoint, Screen, false);
		Payload->SetObjectField(TEXT("world"), FUnrealMCPUtils::VectorToJson(WorldPoint));
		Payload->SetBoolField(TEXT("projected"), bProjected);
		Payload->SetNumberField(TEXT("x"), Screen.X);
		Payload->SetNumberField(TEXT("y"), Screen.Y);
		Payload->SetBoolField(
			TEXT("on_screen"),
			bProjected && bHasViewport && Screen.X >= 0.0 && Screen.Y >= 0.0 &&
				Screen.X <= ViewportSize.X && Screen.Y <= ViewportSize.Y);
		_PieHandler::SetInstance(Payload, Instance);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!Mode.Equals(TEXT("screen_to_world"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("mode must be world_to_screen or screen_to_world"));
	}

	const FVector2D Screen(
		FUnrealMCPUtils::GetNumberParam(Params, TEXT("x"), 0.0),
		FUnrealMCPUtils::GetNumberParam(Params, TEXT("y"), 0.0));
	if (bHasViewport &&
		(Screen.X < 0.0 || Screen.Y < 0.0 || Screen.X > ViewportSize.X || Screen.Y > ViewportSize.Y))
	{
		return FUnrealMCPResult::Error(
			TEXT("OutsideViewport"),
			FString::Printf(
				TEXT("(%.1f, %.1f) is outside the %.0fx%.0f viewport"),
				Screen.X, Screen.Y, ViewportSize.X, ViewportSize.Y));
	}

	FVector WorldOrigin(ForceInitToZero);
	FVector WorldDirection(ForceInitToZero);
	if (!UGameplayStatics::DeprojectScreenToWorld(Controller, Screen, WorldOrigin, WorldDirection))
	{
		return FUnrealMCPResult::Error(
			TEXT("ProjectionFailed"),
			FString::Printf(TEXT("(%.1f, %.1f) cannot be deprojected"), Screen.X, Screen.Y));
	}

	Payload->SetNumberField(TEXT("x"), Screen.X);
	Payload->SetNumberField(TEXT("y"), Screen.Y);
	Payload->SetObjectField(TEXT("origin"), FUnrealMCPUtils::VectorToJson(WorldOrigin));
	Payload->SetObjectField(TEXT("direction"), FUnrealMCPUtils::VectorToJson(WorldDirection));

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("trace"), false))
	{
		const FString ChannelName = FUnrealMCPUtils::GetStringParam(Params, TEXT("trace_channel"), TEXT("visibility"));
		ECollisionChannel Channel = ECC_Visibility;
		if (!FUnrealMCPUtils::ParseTraceChannel(ChannelName, Channel))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("trace_channel must be visibility, camera, world_static, or world_dynamic"));
		}
		FHitResult Hit;
		TSharedPtr<FJsonObject> HitJson = MakeShared<FJsonObject>();
		if (Controller->GetHitResultAtScreenPosition(Screen, Channel, true, Hit))
		{
			HitJson->SetBoolField(TEXT("blocked"), true);
			HitJson->SetStringField(TEXT("actor"), Hit.GetActor() ? Hit.GetActor()->GetName() : FString());
			HitJson->SetStringField(TEXT("component"), Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString());
			HitJson->SetNumberField(TEXT("distance"), Hit.Distance);
			HitJson->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Hit.ImpactPoint));
			HitJson->SetObjectField(TEXT("normal"), FUnrealMCPUtils::VectorToJson(Hit.ImpactNormal));
		}
		else
		{
			HitJson->SetBoolField(TEXT("blocked"), false);
		}
		Payload->SetObjectField(TEXT("trace"), HitJson);
	}

	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}
