#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Blueprint/WidgetTree.h"
#include "Blueprint/UserWidget.h"
#include "CommonActionWidget.h"
#include "CommonActivatableWidget.h"
#include "CommonAnimatedSwitcher.h"
#include "CommonButtonBase.h"
#include "CommonDateTimeTextBlock.h"
#include "CommonLazyImage.h"
#include "CommonLazyWidget.h"
#include "CommonLoadGuard.h"
#include "CommonNumericTextBlock.h"
#include "CommonRotator.h"
#include "CommonTabListWidgetBase.h"
#include "CommonVideoPlayer.h"
#include "CommonVisibilitySwitcher.h"
#include "CommonVisibilityWidgetBase.h"
#include "CommonWidgetCarousel.h"
#include "CommonWidgetCarouselNavBar.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Input/CommonBoundActionBar.h"
#include "Materials/MaterialInterface.h"
#include "MediaSource.h"
#include "Styling/SlateBrush.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"

namespace _PieHandler
{
	FString CommonUiRotatorText(const UCommonRotator* Rotator)
	{
		if (!Rotator || !Rotator->GetWidgetFromName(TEXT("MyText")))
		{
			return FString();
		}
		return Rotator->GetSelectedText().ToString();
	}

	UWidget* FindSiblingWidget(UWidget* Widget, const FString& WidgetName)
	{
		if (!Widget || WidgetName.IsEmpty())
		{
			return nullptr;
		}
		UUserWidget* Owner = Widget->GetTypedOuter<UUserWidget>();
		if (!Owner || !Owner->WidgetTree)
		{
			return nullptr;
		}
		return Owner->WidgetTree->FindWidget(FName(*WidgetName));
	}

	bool ReadRowHandle(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		FDataTableRowHandle& OutHandle,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		if (!Object.IsValid() || !Object->HasField(Key))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> RowObject = FUnrealMCPUtils::GetObjectParam(Object, Key);
		if (!RowObject.IsValid())
		{
			OutError = FString::Printf(TEXT("%s must be an object with data_table and row"), Key);
			return false;
		}
		FString TablePath;
		FString RowName;
		if (!RowObject->TryGetStringField(TEXT("data_table"), TablePath) || TablePath.IsEmpty()
			|| !RowObject->TryGetStringField(TEXT("row"), RowName) || RowName.IsEmpty())
		{
			OutError = FString::Printf(
				TEXT("%s needs non-empty data_table and row strings"), Key);
			return false;
		}
		FString LoadError;
		UDataTable* Table = Cast<UDataTable>(FUnrealMCPUtils::LoadAsset(TablePath, LoadError));
		if (!Table)
		{
			OutError = LoadError.IsEmpty()
				? FString::Printf(TEXT("%s data_table was not found"), Key)
				: LoadError;
			return false;
		}
		const FName Row(*RowName);
		if (!Table->GetRowMap().Contains(Row))
		{
			OutError = FString::Printf(
				TEXT("%s row '%s' was not found in %s"), Key, *RowName, *TablePath);
			return false;
		}
		OutHandle.DataTable = Table;
		OutHandle.RowName = Row;
		bOutPresent = true;
		return true;
	}

	namespace CommonUi

	{
		bool ReadString(
			const TSharedPtr<FJsonObject>& Object,
			const TCHAR* Key,
			FString& OutValue,
			bool& bOutPresent,
			FString& OutError)
		{
			bOutPresent = false;
			if (!Object.IsValid() || !Object->HasField(Key))
			{
				return true;
			}
			if (!Object->TryGetStringField(Key, OutValue))
			{
				OutError = FString::Printf(TEXT("%s must be a string"), Key);
				return false;
			}
			bOutPresent = true;
			return true;
		}

		bool ValidateKeys(
			const TSharedPtr<FJsonObject>& Object,
			const TArray<FString>& Allowed,
			FUnrealMCPResult& OutError)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
			{
				if (!Allowed.Contains(Pair.Key))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("common_ui"));
					Details->SetStringField(TEXT("unknown"), Pair.Key);
					TArray<TSharedPtr<FJsonValue>> Values;
					for (const FString& Key : Allowed)
					{
						Values.Add(MakeShared<FJsonValueString>(Key));
					}
					Details->SetArrayField(TEXT("allowed"), Values);
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("'%s' is not supported by this CommonUI action set"), *Pair.Key),
						Details);
					return false;
				}
			}
			return true;
		}

		bool LoadButtonStyle(
			const FString& ClassPath,
			TSubclassOf<UCommonButtonStyle>& OutStyle,
			FUnrealMCPResult& OutError)
		{
			FString LoadError;
			UClass* Loaded = FUnrealMCPUtils::ResolveClass(ClassPath, LoadError);
			if (!Loaded || !Loaded->IsChildOf(UCommonButtonStyle::StaticClass()))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("style_asset"));
				Details->SetStringField(TEXT("class"), ClassPath);
				Details->SetStringField(TEXT("expected"), TEXT("UCommonButtonStyle"));
				OutError = FUnrealMCPResult::Error(
					TEXT("StyleAssetMismatch"),
					LoadError.IsEmpty() ? TEXT("style_asset must be a UCommonButtonStyle class") : LoadError,
					Details);
				return false;
			}
			if (Loaded->HasAnyClassFlags(CLASS_Abstract))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("style_asset"));
				Details->SetStringField(TEXT("class"), Loaded->GetPathName());
				OutError = FUnrealMCPResult::Error(
					TEXT("StyleAssetAbstract"),
					TEXT("style_asset must be a concrete UCommonButtonStyle subclass"),
					Details);
				return false;
			}
			OutStyle = Loaded;
			return true;
		}
	}

	void AppendCommonUiControlJson(UWidget* Widget, TSharedPtr<FJsonObject>& Row)
	{
		if (!Widget || !Row.IsValid())
		{
			return;
		}
		TSharedPtr<FJsonObject> Common = MakeShared<FJsonObject>();
		if (UCommonRotator* Rotator = Cast<UCommonRotator>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("rotator"));
			Common->SetNumberField(TEXT("selected_index"), Rotator->GetSelectedIndex());
			Common->SetStringField(TEXT("selected_text"), CommonUiRotatorText(Rotator));
			Common->SetBoolField(TEXT("selected"), Rotator->GetSelected());
			Common->SetBoolField(TEXT("interaction_enabled"), Rotator->IsInteractionEnabled());
		}
		else if (UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("button"));
			Common->SetBoolField(TEXT("selected"), Button->GetSelected());
			Common->SetBoolField(TEXT("interaction_enabled"), Button->IsInteractionEnabled());
			UCommonButtonStyle* Style = Button->GetStyle();
			Common->SetStringField(
				TEXT("style_asset"),
				Style && Style->GetClass() ? Style->GetClass()->GetPathName() : FString());
			FDataTableRowHandle InputActionRow;
			if (Button->GetInputAction(InputActionRow))
			{
				TSharedPtr<FJsonObject> InputActionJson = MakeShared<FJsonObject>();
				InputActionJson->SetStringField(
					TEXT("data_table"),
					InputActionRow.DataTable ? InputActionRow.DataTable->GetPathName() : FString());
				InputActionJson->SetStringField(
					TEXT("row"), InputActionRow.RowName.ToString());
				Common->SetObjectField(TEXT("input_action"), InputActionJson);
			}
		}
		else if (UCommonTabListWidgetBase* Tabs = Cast<UCommonTabListWidgetBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("tab_list"));
			Common->SetNumberField(TEXT("tab_count"), Tabs->GetTabCount());
			Common->SetStringField(TEXT("selected_tab_id"), Tabs->GetSelectedTabId().ToString());
			TArray<TSharedPtr<FJsonValue>> TabIds;
			for (int32 Index = 0; Index < Tabs->GetTabCount() && Index < 50; ++Index)
			{
				TabIds.Add(MakeShared<FJsonValueString>(Tabs->GetTabIdAtIndex(Index).ToString()));
			}
			Common->SetArrayField(TEXT("tab_ids"), TabIds);
			Common->SetBoolField(TEXT("tab_ids_truncated"), Tabs->GetTabCount() > TabIds.Num());
			const UCommonAnimatedSwitcher* Linked = Tabs->GetLinkedSwitcher();
			Common->SetStringField(
				TEXT("linked_switcher"), Linked ? Linked->GetName() : FString());

			const FMapProperty* MapProperty = FindFProperty<FMapProperty>(
				UCommonTabListWidgetBase::StaticClass(), TEXT("RegisteredTabsByID"));
			if (MapProperty)
			{
				FScriptMapHelper Helper(MapProperty, MapProperty->ContainerPtrToValuePtr<void>(Tabs));
				TArray<TSharedPtr<FJsonValue>> TabRows;
				const int32 MaxIndex = Helper.GetMaxIndex();
				for (int32 Index = 0; Index < MaxIndex && TabRows.Num() < 50; ++Index)
				{
					if (!Helper.IsValidIndex(Index))
					{
						continue;
					}
					FCommonRegisteredTabInfo* Info =
						reinterpret_cast<FCommonRegisteredTabInfo*>(Helper.GetValuePtr(Index));
					if (!Info)
					{
						continue;
					}
					const FName* TabId = reinterpret_cast<const FName*>(Helper.GetKeyPtr(Index));
					TSharedPtr<FJsonObject> TabRow = MakeShared<FJsonObject>();
					TabRow->SetStringField(TEXT("id"), TabId ? TabId->ToString() : FString());
					TabRow->SetNumberField(TEXT("index"), Info->TabIndex);
					TabRow->SetStringField(
						TEXT("button"), Info->TabButton ? Info->TabButton->GetName() : FString());
					TabRow->SetStringField(
						TEXT("content"), Info->ContentInstance ? Info->ContentInstance->GetName() : FString());
					TabRow->SetStringField(
						TEXT("content_class"),
						Info->ContentInstance && Info->ContentInstance->GetClass()
							? Info->ContentInstance->GetClass()->GetName()
							: FString());
					TabRows.Add(MakeShareable(new FJsonValueObject(TabRow)));
				}
				Common->SetArrayField(TEXT("tabs"), TabRows);
				Common->SetBoolField(TEXT("tabs_truncated"), Helper.Num() > TabRows.Num());
				Common->SetStringField(TEXT("tabs_source"), TEXT("registered"));
			}
			else
			{
				Common->SetStringField(TEXT("tabs_source"), TEXT("unavailable"));
			}
		}
		else if (UCommonActivatableWidget* Activatable = Cast<UCommonActivatableWidget>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("activatable"));
			Common->SetBoolField(TEXT("is_activated"), Activatable->IsActivated());
		}
		else if (UCommonActivatableWidgetContainerBase* Container =
			Cast<UCommonActivatableWidgetContainerBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("container"));
			Common->SetNumberField(TEXT("num_widgets"), Container->GetNumWidgets());
			UCommonActivatableWidget* Active = Container->GetActiveWidget();
			Common->SetStringField(TEXT("active_widget"), Active ? Active->GetName() : FString());
		}
		else if (UCommonWidgetCarousel* Carousel = Cast<UCommonWidgetCarousel>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("carousel"));
			Common->SetNumberField(TEXT("active_index"), Carousel->GetActiveWidgetIndex());
		}
		else if (UCommonWidgetCarouselNavBar* NavBar = Cast<UCommonWidgetCarouselNavBar>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("nav_bar"));
			TSharedPtr<FJsonValue> CarouselValue;
			FString CarouselError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("LinkedCarousel"), CarouselValue, CarouselError)
				&& CarouselValue.IsValid() && !CarouselValue->IsNull())
			{
				Common->SetField(TEXT("linked_carousel"), CarouselValue);
			}
			else
			{
				Common->SetStringField(TEXT("linked_carousel"), FString());
			}
			TSharedPtr<FJsonValue> ButtonsValue;
			FString ButtonsError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("Buttons"), ButtonsValue, ButtonsError)
				&& ButtonsValue.IsValid() && ButtonsValue->Type == EJson::Array)
			{
				Common->SetNumberField(TEXT("button_count"), ButtonsValue->AsArray().Num());
			}
		}
		else if (UCommonAnimatedSwitcher* Switcher = Cast<UCommonAnimatedSwitcher>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("switcher"));
			Common->SetNumberField(TEXT("active_index"), Switcher->GetActiveWidgetIndex());
			Common->SetNumberField(TEXT("widget_count"), Switcher->GetNumWidgets());
		}
		else if (UCommonVisibilitySwitcher* VisibilitySwitcher =
			Cast<UCommonVisibilitySwitcher>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("switcher"));
			Common->SetNumberField(TEXT("active_index"), VisibilitySwitcher->GetActiveWidgetIndex());
			Common->SetNumberField(
				TEXT("widget_count"), VisibilitySwitcher->GetChildrenCount());
		}
		else if (UCommonVisibilityWidgetBase* Visibility = Cast<UCommonVisibilityWidgetBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("visibility"));
			TSharedPtr<FJsonValue> ControlsValue;
			FString ControlsError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("VisibilityControls"), ControlsValue, ControlsError)
				&& ControlsValue.IsValid())
			{
				Common->SetField(TEXT("visibility_controls"), ControlsValue);
			}
			Common->SetBoolField(TEXT("show_for_gamepad"), Visibility->bShowForGamepad);
			Common->SetBoolField(
				TEXT("show_for_mouse_keyboard"), Visibility->bShowForMouseAndKeyboard);
			Common->SetBoolField(TEXT("show_for_touch"), Visibility->bShowForTouch);
		}
		else if (UCommonVideoPlayer* Video = Cast<UCommonVideoPlayer>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("video_player"));
			TSharedPtr<FJsonValue> VideoValue;
			FString VideoError;
			const bool bHasVideo = FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("Video"), VideoValue, VideoError)
				&& VideoValue.IsValid() && !VideoValue->IsNull();
			Common->SetBoolField(TEXT("available"), bHasVideo);
			if (bHasVideo)
			{
				Common->SetField(TEXT("video"), VideoValue);
			}
			Common->SetNumberField(TEXT("duration"), Video->GetVideoDuration());
			Common->SetNumberField(TEXT("playback_time"), Video->GetPlaybackTime());
			Common->SetBoolField(TEXT("is_playing"), Video->IsPlaying());
			Common->SetBoolField(TEXT("is_paused"), Video->IsPaused());
			Common->SetBoolField(TEXT("is_looping"), Video->IsLooping());
			Common->SetBoolField(TEXT("is_muted"), Video->IsMuted());
		}
		else if (UCommonBoundActionBar* BoundBar = Cast<UCommonBoundActionBar>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("bound_action_bar"));
			Common->SetNumberField(TEXT("num_entries"), BoundBar->GetNumEntries());
			const TArray<UUserWidget*>& Entries = BoundBar->GetAllEntries();
			TArray<TSharedPtr<FJsonValue>> EntryRows;
			for (int32 Index = 0; Index < Entries.Num() && EntryRows.Num() < 20; ++Index)
			{
				const UUserWidget* Entry = Entries[Index];
				if (!Entry)
				{
					continue;
				}
				TSharedPtr<FJsonObject> EntryRow = MakeShared<FJsonObject>();
				EntryRow->SetStringField(TEXT("name"), Entry->GetName());
				EntryRow->SetStringField(
					TEXT("class"), Entry->GetClass() ? Entry->GetClass()->GetName() : FString());
				EntryRow->SetBoolField(TEXT("is_visible"), Entry->IsVisible());
				EntryRow->SetBoolField(TEXT("is_enabled"), Entry->GetIsEnabled());
				if (const UTextBlock* Label = Cast<UTextBlock>(
						Entry->GetWidgetFromName(TEXT("Text_ActionName"))))
				{
					EntryRow->SetStringField(TEXT("text"), Label->GetText().ToString());
				}
				EntryRows.Add(MakeShareable(new FJsonValueObject(EntryRow)));
			}
			Common->SetArrayField(TEXT("entries"), EntryRows);
			Common->SetNumberField(TEXT("entries_total"), Entries.Num());
			Common->SetBoolField(TEXT("entries_truncated"), Entries.Num() > EntryRows.Num());
		}
		else if (UCommonActionWidget* Action = Cast<UCommonActionWidget>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("action"));
			Common->SetStringField(TEXT("display_text"), Action->GetDisplayText().ToString());
			Common->SetBoolField(TEXT("is_held"), Action->IsHeldAction());
			const FSlateBrush Icon = Action->GetIcon();
			UObject* IconResource = Icon.GetResourceObject();
			if (IconResource)
			{
				TSharedPtr<FJsonObject> IconJson = MakeShared<FJsonObject>();
				IconJson->SetStringField(TEXT("path"), IconResource->GetPathName());
				IconJson->SetStringField(
					TEXT("class"), IconResource->GetClass()->GetPathName());
				Common->SetObjectField(TEXT("icon"), IconJson);
			}
			TSharedPtr<FJsonValue> ActionsValue;
			FString ActionsError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("InputActions"), ActionsValue, ActionsError)
				&& ActionsValue.IsValid())
			{
				Common->SetField(TEXT("input_actions"), ActionsValue);
			}
		}
		else if (UCommonLazyWidget* Lazy = Cast<UCommonLazyWidget>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("lazy_widget"));
			Common->SetBoolField(TEXT("is_loading"), Lazy->IsLoading());
			Common->SetStringField(
				TEXT("content"), Lazy->GetContent() ? Lazy->GetContent()->GetName() : FString());
		}
		else if (UCommonLoadGuard* Guard = Cast<UCommonLoadGuard>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("load_guard"));
			Common->SetBoolField(TEXT("is_loading"), Guard->IsLoading());
		}
		else if (UCommonNumericTextBlock* Numeric = Cast<UCommonNumericTextBlock>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("numeric"));
			Common->SetNumberField(TEXT("target_value"), Numeric->GetTargetValue());
			Common->SetBoolField(TEXT("is_interpolating"), Numeric->IsInterpolatingNumericValue());
		}
		else if (UCommonDateTimeTextBlock* DateTime = Cast<UCommonDateTimeTextBlock>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("date_time"));
			Common->SetStringField(TEXT("date_time"), DateTime->GetDateTime().ToIso8601());
		}
		else if (UCommonLazyImage* LazyImage = Cast<UCommonLazyImage>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("lazy_image"));
			Common->SetBoolField(TEXT("is_loading"), LazyImage->IsLoading());
		}
		else if (Widget->GetClass()
			&& Widget->GetClass()->GetPathName().StartsWith(TEXT("/Script/CommonUI.")))
		{
			Common->SetStringField(TEXT("family"), TEXT("common_widget"));
			Common->SetStringField(TEXT("widget_class"), Widget->GetClass()->GetName());
		}
		if (Common->Values.Num() > 0)
		{
			Row->SetObjectField(TEXT("common_ui"), Common);
		}
	}

	bool ApplyCommonUIWrite(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& CommonUiParams,
		TSharedPtr<FJsonObject>& Payload,
		TArray<FString>& Applied,
		TArray<FString>& Broadcasted,
		FUnrealMCPResult& OutError)
	{
		if (!Target || !CommonUiParams.IsValid())
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("common_ui must be an object"));
			return false;
		}
		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
		FString Error;
		if (UCommonRotator* Rotator = Cast<UCommonRotator>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("selected_index"), TEXT("shift_left"), TEXT("shift_right")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			double Index = 0.0;
			bool bHasIndex = false;
			bool bShiftLeft = false;
			bool bHasShiftLeft = false;
			bool bShiftRight = false;
			bool bHasShiftRight = false;
			if (!_PieHandler::ReadNumber(CommonUiParams, TEXT("selected_index"), Index, bHasIndex, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("shift_left"), bShiftLeft, bHasShiftLeft, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("shift_right"), bShiftRight, bHasShiftRight, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetNumberField(TEXT("selected_index_before"), Rotator->GetSelectedIndex());
			if (bHasIndex)
			{
				Rotator->SetSelectedItem(static_cast<int32>(Index));
				Applied.Add(TEXT("selected_index"));
			}
			if (bHasShiftLeft && bShiftLeft)
			{
				Rotator->ShiftTextLeft();
				Broadcasted.Add(TEXT("shift_left"));
				Applied.Add(TEXT("shift_left"));
			}
			if (bHasShiftRight && bShiftRight)
			{
				Rotator->ShiftTextRight();
				Broadcasted.Add(TEXT("shift_right"));
				Applied.Add(TEXT("shift_right"));
			}
			Readback->SetNumberField(TEXT("selected_index_after"), Rotator->GetSelectedIndex());
			Readback->SetStringField(TEXT("selected_text"), CommonUiRotatorText(Rotator));
		}
		else if (UCommonButtonBase* Button = Cast<UCommonButtonBase>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("selected"),
				TEXT("interaction_enabled"),
				TEXT("style_asset"),
				TEXT("is_selectable"),
				TEXT("is_toggleable"),
				TEXT("min_width"),
				TEXT("min_height"),
				TEXT("input_action")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			bool bSelected = false;
			bool bHasSelected = false;
			bool bInteraction = false;
			bool bHasInteraction = false;
			bool bSelectable = false;
			bool bHasSelectable = false;
			bool bToggleable = false;
			bool bHasToggleable = false;
			FString StylePath;
			bool bHasStyle = false;
			double MinWidth = 0.0;
			double MinHeight = 0.0;
			bool bHasMinWidth = false;
			bool bHasMinHeight = false;
			if (!_PieHandler::ReadBool(CommonUiParams, TEXT("selected"), bSelected, bHasSelected, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("interaction_enabled"), bInteraction, bHasInteraction, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("is_selectable"), bSelectable, bHasSelectable, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("is_toggleable"), bToggleable, bHasToggleable, Error)
				|| !CommonUi::ReadString(CommonUiParams, TEXT("style_asset"), StylePath, bHasStyle, Error)
				|| !_PieHandler::ReadNumber(CommonUiParams, TEXT("min_width"), MinWidth, bHasMinWidth, Error)
				|| !_PieHandler::ReadNumber(CommonUiParams, TEXT("min_height"), MinHeight, bHasMinHeight, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			FDataTableRowHandle ButtonInputAction;
			bool bHasButtonInputAction = false;
			if (!ReadRowHandle(
					CommonUiParams,
					TEXT("input_action"),
					ButtonInputAction,
					bHasButtonInputAction,
					Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			TSubclassOf<UCommonButtonStyle> StyleClass;
			if (bHasStyle && !CommonUi::LoadButtonStyle(StylePath, StyleClass, OutError))
			{
				return false;
			}
			Readback->SetBoolField(TEXT("selected_before"), Button->GetSelected());
			Readback->SetBoolField(TEXT("interaction_enabled_before"), Button->IsInteractionEnabled());
			if (bHasSelectable)
			{
				Button->SetIsSelectable(bSelectable);
				Applied.Add(TEXT("is_selectable"));
			}
			if (bHasToggleable)
			{
				Button->SetIsToggleable(bToggleable);
				Applied.Add(TEXT("is_toggleable"));
			}
			if (bHasSelected)
			{
				Button->SetIsSelected(bSelected);
				Applied.Add(TEXT("selected"));
			}
			if (bHasInteraction)
			{
				Button->SetIsInteractionEnabled(bInteraction);
				Applied.Add(TEXT("interaction_enabled"));
			}
			if (bHasStyle)
			{
				Button->SetStyle(StyleClass);
				Applied.Add(TEXT("style_asset"));
			}
			if (bHasMinWidth || bHasMinHeight)
			{
				Button->SetMinDimensions(
					bHasMinWidth ? static_cast<int32>(MinWidth) : 0,
					bHasMinHeight ? static_cast<int32>(MinHeight) : 0);
				Applied.Add(TEXT("min_dimensions"));
			}
			if (bHasButtonInputAction)
			{
				Button->SetTriggeringInputAction(ButtonInputAction);
				Applied.Add(TEXT("input_action"));
			}
			Readback->SetBoolField(TEXT("selected_after"), Button->GetSelected());
			Readback->SetBoolField(TEXT("interaction_enabled_after"), Button->IsInteractionEnabled());
			Readback->SetStringField(
				TEXT("style_asset"),
				Button->GetStyle() && Button->GetStyle()->GetClass()
					? Button->GetStyle()->GetClass()->GetPathName()
					: FString());
		}
		else if (UCommonTabListWidgetBase* Tabs = Cast<UCommonTabListWidgetBase>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("select_tab"),
				TEXT("register_tab"),
				TEXT("remove_tab"),
				TEXT("button_class"),
				TEXT("content_widget"),
				TEXT("content_widget_class"),
				TEXT("linked_switcher")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FString TabId;
			bool bHasTab = false;
			FString RegisterTabId;
			bool bHasRegisterTab = false;
			FString RemoveTabId;
			bool bHasRemoveTab = false;
			FString ButtonClassPath;
			bool bHasButtonClass = false;
			FString ContentWidgetName;
			bool bHasContentWidget = false;
			FString ContentWidgetClassPath;
			bool bHasContentWidgetClass = false;
			FString LinkedSwitcherName;
			bool bHasLinkedSwitcher = false;
			if (!CommonUi::ReadString(CommonUiParams, TEXT("select_tab"), TabId, bHasTab, Error)
				|| !CommonUi::ReadString(
					CommonUiParams, TEXT("register_tab"), RegisterTabId, bHasRegisterTab, Error)
				|| !CommonUi::ReadString(
					CommonUiParams, TEXT("remove_tab"), RemoveTabId, bHasRemoveTab, Error)
				|| !CommonUi::ReadString(
					CommonUiParams, TEXT("button_class"), ButtonClassPath, bHasButtonClass, Error)
				|| !CommonUi::ReadString(
					CommonUiParams,
					TEXT("content_widget"),
					ContentWidgetName,
					bHasContentWidget,
					Error)
				|| !CommonUi::ReadString(
					CommonUiParams,
					TEXT("content_widget_class"),
					ContentWidgetClassPath,
					bHasContentWidgetClass,
					Error)
				|| !CommonUi::ReadString(
					CommonUiParams,
					TEXT("linked_switcher"),
					LinkedSwitcherName,
					bHasLinkedSwitcher,
					Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetStringField(TEXT("selected_tab_before"), Tabs->GetSelectedTabId().ToString());
			Readback->SetNumberField(TEXT("tab_count_before"), Tabs->GetTabCount());
			if (bHasRegisterTab)
			{
				if (!bHasButtonClass)
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("register_tab requires button_class (a concrete UCommonButtonBase subclass)"));
					return false;
				}
				FString ClassError;
				UClass* ButtonClass =
					FUnrealMCPUtils::ResolveClass(ButtonClassPath, ClassError);
				if (!ButtonClass
					|| !ButtonClass->IsChildOf(UCommonButtonBase::StaticClass())
					|| ButtonClass->HasAnyClassFlags(CLASS_Abstract))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("button_class must be a concrete UCommonButtonBase subclass"));
					return false;
				}
				if (bHasContentWidget && bHasContentWidgetClass)
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("content_widget and content_widget_class are mutually exclusive"));
					return false;
				}
				UWidget* ContentWidget = nullptr;
				if (bHasContentWidget)
				{
					ContentWidget = FindSiblingWidget(Target, ContentWidgetName);
					if (!ContentWidget)
					{
						TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
						Details->SetStringField(TEXT("parameter"), TEXT("content_widget"));
						Details->SetStringField(TEXT("widget"), ContentWidgetName);
						OutError = FUnrealMCPResult::Error(
							TEXT("WidgetNotFound"),
							FString::Printf(
								TEXT("content_widget '%s' is not a sibling widget"),
								*ContentWidgetName),
							Details);
						return false;
					}
				}
				else if (bHasContentWidgetClass)
				{
					FString ContentClassError;
					UClass* ContentClass =
						FUnrealMCPUtils::ResolveClass(ContentWidgetClassPath, ContentClassError);
					if (!ContentClass
						|| !ContentClass->IsChildOf(UUserWidget::StaticClass())
						|| ContentClass->HasAnyClassFlags(CLASS_Abstract))
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("ContentWidgetInvalid"),
							TEXT("content_widget_class must be a concrete UUserWidget subclass"));
						return false;
					}
					APlayerController* Player = Target->GetOwningPlayer();
					if (!Player && Target->GetWorld())
					{
						Player = Target->GetWorld()->GetFirstPlayerController();
					}
					if (!Player)
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("ContentWidgetInvalid"),
							TEXT("content_widget_class requires an owning player"));
						return false;
					}
					ContentWidget = CreateWidget<UUserWidget>(Player, ContentClass);
					if (!ContentWidget)
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("ContentWidgetInvalid"),
							TEXT("CreateWidget failed for content_widget_class"));
						return false;
					}
				}
				if (!Tabs->RegisterTab(
						FName(*RegisterTabId), ButtonClass, ContentWidget))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(
							TEXT("register_tab '%s' failed"), *RegisterTabId));
					return false;
				}
				if (ContentWidget)
				{
					Readback->SetStringField(TEXT("tab_content"), ContentWidget->GetName());
					Readback->SetStringField(
						TEXT("tab_content_class"),
						ContentWidget->GetClass() ? ContentWidget->GetClass()->GetName() : FString());
					Applied.Add(TEXT("content_widget"));
				}
				Applied.Add(TEXT("register_tab"));
			}
			if (bHasRemoveTab && !Tabs->RemoveTab(FName(*RemoveTabId)))
			{
				OutError = FUnrealMCPResult::Error(
					TEXT("TabNotFound"),
					FString::Printf(TEXT("tab '%s' is not registered"), *RemoveTabId));
				return false;
			}
			if (bHasRemoveTab)
			{
				Applied.Add(TEXT("remove_tab"));
			}
			if (bHasLinkedSwitcher)
			{
				UWidget* Found = FindSiblingWidget(Target, LinkedSwitcherName);
				UCommonAnimatedSwitcher* Switcher = Cast<UCommonAnimatedSwitcher>(Found);
				if (!Switcher)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("linked_switcher"));
					Details->SetStringField(TEXT("widget"), LinkedSwitcherName);
					Details->SetStringField(TEXT("expected"), TEXT("CommonAnimatedSwitcher"));
					OutError = FUnrealMCPResult::Error(
						TEXT("WidgetNotFound"),
						FString::Printf(
							TEXT("linked_switcher '%s' is not a CommonAnimatedSwitcher sibling"),
							*LinkedSwitcherName),
						Details);
					return false;
				}
				Tabs->SetLinkedSwitcher(Switcher);
				Applied.Add(TEXT("linked_switcher"));
			}
			if (bHasTab)
			{
				if (!Tabs->SelectTabByID(FName(*TabId)))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("TabNotFound"),
						FString::Printf(TEXT("tab '%s' was not found"), *TabId));
					return false;
				}
				Broadcasted.Add(TEXT("select_tab"));
				Applied.Add(TEXT("select_tab"));
			}
			Readback->SetStringField(TEXT("selected_tab_after"), Tabs->GetSelectedTabId().ToString());
			Readback->SetNumberField(TEXT("tab_count"), Tabs->GetTabCount());
			const UCommonAnimatedSwitcher* Linked = Tabs->GetLinkedSwitcher();
			Readback->SetStringField(
				TEXT("linked_switcher"), Linked ? Linked->GetName() : FString());
		}
		else if (UCommonActivatableWidget* Activatable = Cast<UCommonActivatableWidget>(Target))
		{
			const TArray<FString> Allowed = {TEXT("activate"), TEXT("deactivate")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			bool bActivate = false;
			bool bHasActivate = false;
			bool bDeactivate = false;
			bool bHasDeactivate = false;
			if (!_PieHandler::ReadBool(CommonUiParams, TEXT("activate"), bActivate, bHasActivate, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("deactivate"), bDeactivate, bHasDeactivate, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasActivate && bHasDeactivate)
			{
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("activate and deactivate are mutually exclusive"));
				return false;
			}
			Readback->SetBoolField(TEXT("is_activated_before"), Activatable->IsActivated());
			if (bHasActivate && bActivate)
			{
				Activatable->ActivateWidget();
				Applied.Add(TEXT("activate"));
			}
			if (bHasDeactivate && bDeactivate)
			{
				Activatable->DeactivateWidget();
				Applied.Add(TEXT("deactivate"));
			}
			Readback->SetBoolField(TEXT("is_activated_after"), Activatable->IsActivated());
		}
		else if (UCommonActivatableWidgetContainerBase* Container =
			Cast<UCommonActivatableWidgetContainerBase>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("push_widget_class"), TEXT("pop_widget"), TEXT("clear_widgets")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FString PushClass;
			bool bHasPush = false;
			bool bPop = false;
			bool bHasPop = false;
			bool bClear = false;
			bool bHasClear = false;
			if (!CommonUi::ReadString(CommonUiParams, TEXT("push_widget_class"), PushClass, bHasPush, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("pop_widget"), bPop, bHasPop, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("clear_widgets"), bClear, bHasClear, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetNumberField(TEXT("num_widgets_before"), Container->GetNumWidgets());
			if (bHasPush)
			{
				FString ClassError;
				UClass* WidgetClass = FUnrealMCPUtils::ResolveClass(PushClass, ClassError);
				if (!WidgetClass || !WidgetClass->IsChildOf(UCommonActivatableWidget::StaticClass()))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("push_widget_class must be a UCommonActivatableWidget subclass"));
					return false;
				}
				UCommonActivatableWidget* Added = Container->AddWidget<UCommonActivatableWidget>(WidgetClass);
				if (!Added)
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("UnsupportedApi"), TEXT("AddWidget did not create a widget"));
					return false;
				}
				Applied.Add(TEXT("push_widget_class"));
			}
			if (bHasPop && bPop)
			{
				if (UCommonActivatableWidget* Active = Container->GetActiveWidget())
				{
					Container->RemoveWidget(*Active);
					Applied.Add(TEXT("pop_widget"));
				}
			}
			if (bHasClear && bClear)
			{
				Container->ClearWidgets();
				Applied.Add(TEXT("clear_widgets"));
			}
			Readback->SetNumberField(TEXT("num_widgets_after"), Container->GetNumWidgets());
			UCommonActivatableWidget* Active = Container->GetActiveWidget();
			Readback->SetStringField(TEXT("active_widget"), Active ? Active->GetName() : FString());
		}
		else if (UCommonWidgetCarousel* Carousel = Cast<UCommonWidgetCarousel>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("page_index"),
				TEXT("next_page"),
				TEXT("previous_page"),
				TEXT("begin_auto_scroll"),
				TEXT("end_auto_scroll")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			double Page = 0.0;
			bool bHasPage = false;
			bool bNext = false;
			bool bHasNext = false;
			bool bPrevious = false;
			bool bHasPrevious = false;
			double AutoScrollSeconds = 10.0;
			bool bHasAutoScroll = false;
			bool bEndAutoScroll = false;
			bool bHasEndAutoScroll = false;
			if (!_PieHandler::ReadNumber(CommonUiParams, TEXT("page_index"), Page, bHasPage, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("next_page"), bNext, bHasNext, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("previous_page"), bPrevious, bHasPrevious, Error)
				|| !_PieHandler::ReadNumber(
					CommonUiParams,
					TEXT("begin_auto_scroll"),
					AutoScrollSeconds,
					bHasAutoScroll,
					Error)
				|| !_PieHandler::ReadBool(
					CommonUiParams,
					TEXT("end_auto_scroll"),
					bEndAutoScroll,
					bHasEndAutoScroll,
					Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetNumberField(TEXT("page_before"), Carousel->GetActiveWidgetIndex());
			if (bHasPage)
			{
				Carousel->SetActiveWidgetIndex(static_cast<int32>(Page));
				Applied.Add(TEXT("page_index"));
			}
			if (bHasNext && bNext)
			{
				Carousel->NextPage();
				Applied.Add(TEXT("next_page"));
			}
			if (bHasPrevious && bPrevious)
			{
				Carousel->PreviousPage();
				Applied.Add(TEXT("previous_page"));
			}
			if (bHasAutoScroll)
			{
				Carousel->BeginAutoScrolling(static_cast<float>(AutoScrollSeconds));
				Applied.Add(TEXT("begin_auto_scroll"));
			}
			if (bHasEndAutoScroll && bEndAutoScroll)
			{
				Carousel->EndAutoScrolling();
				Applied.Add(TEXT("end_auto_scroll"));
			}
			Readback->SetNumberField(TEXT("page_after"), Carousel->GetActiveWidgetIndex());
		}
		else if (UCommonLoadGuard* Guard = Cast<UCommonLoadGuard>(Target))
		{
			const TArray<FString> Allowed = {TEXT("is_loading"), TEXT("loading_text")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			bool bLoading = false;
			bool bHasLoading = false;
			FString LoadingText;
			bool bHasLoadingText = false;
			if (!_PieHandler::ReadBool(CommonUiParams, TEXT("is_loading"), bLoading, bHasLoading, Error)
				|| !CommonUi::ReadString(CommonUiParams, TEXT("loading_text"), LoadingText, bHasLoadingText, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetBoolField(TEXT("is_loading_before"), Guard->IsLoading());
			if (bHasLoading)
			{
				Guard->SetIsLoading(bLoading);
				Applied.Add(TEXT("is_loading"));
			}
			if (bHasLoadingText)
			{
				Guard->SetLoadingText(FText::FromString(LoadingText));
				Applied.Add(TEXT("loading_text"));
			}
			Readback->SetBoolField(TEXT("is_loading_after"), Guard->IsLoading());
		}
		else if (UCommonNumericTextBlock* Numeric = Cast<UCommonNumericTextBlock>(Target))
		{
			const TArray<FString> Allowed = {TEXT("current_value"), TEXT("interpolate_value")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			double Current = 0.0;
			bool bHasCurrent = false;
			double Interpolate = 0.0;
			bool bHasInterpolate = false;
			if (!_PieHandler::ReadNumber(CommonUiParams, TEXT("current_value"), Current, bHasCurrent, Error)
				|| !_PieHandler::ReadNumber(CommonUiParams, TEXT("interpolate_value"), Interpolate, bHasInterpolate, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetNumberField(TEXT("target_value_before"), Numeric->GetTargetValue());
			if (bHasCurrent)
			{
				Numeric->SetCurrentValue(static_cast<float>(Current));
				Applied.Add(TEXT("current_value"));
			}
			if (bHasInterpolate)
			{
				Numeric->InterpolateToValue(static_cast<float>(Interpolate));
				Applied.Add(TEXT("interpolate_value"));
			}
			Readback->SetNumberField(TEXT("target_value_after"), Numeric->GetTargetValue());
			Readback->SetBoolField(TEXT("is_interpolating"), Numeric->IsInterpolatingNumericValue());
		}
		else if (UCommonDateTimeTextBlock* DateTime = Cast<UCommonDateTimeTextBlock>(Target))
		{
			const TArray<FString> Allowed = {TEXT("timespan_seconds")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			double Seconds = 0.0;
			bool bHasSeconds = false;
			if (!_PieHandler::ReadNumber(CommonUiParams, TEXT("timespan_seconds"), Seconds, bHasSeconds, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasSeconds)
			{
				DateTime->SetTimespanValue(FTimespan::FromSeconds(Seconds));
				Applied.Add(TEXT("timespan_seconds"));
			}
			Readback->SetStringField(TEXT("date_time"), DateTime->GetDateTime().ToIso8601());
		}
		else if (UCommonLazyWidget* Lazy = Cast<UCommonLazyWidget>(Target))
		{
			const TArray<FString> Allowed = {TEXT("lazy_content")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FString ContentClass;
			bool bHasContent = false;
			if (!CommonUi::ReadString(CommonUiParams, TEXT("lazy_content"), ContentClass, bHasContent, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetBoolField(TEXT("is_loading_before"), Lazy->IsLoading());
			if (bHasContent)
			{
				Lazy->SetLazyContent(TSoftClassPtr<UUserWidget>(FSoftObjectPath(ContentClass)));
				Applied.Add(TEXT("lazy_content"));
			}
			Readback->SetBoolField(TEXT("is_loading_after"), Lazy->IsLoading());
		}
		else if (UCommonWidgetCarouselNavBar* NavBar =
			Cast<UCommonWidgetCarouselNavBar>(Target))
		{
			const TArray<FString> Allowed = {TEXT("linked_carousel")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FString CarouselName;
			bool bHasCarousel = false;
			if (!CommonUi::ReadString(
					CommonUiParams, TEXT("linked_carousel"), CarouselName, bHasCarousel, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (!bHasCarousel)
			{
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("linked_carousel is required"));
				return false;
			}
			UWidget* FoundNavCarousel = FindSiblingWidget(Target, CarouselName);
			UCommonWidgetCarousel* LinkedCarouselWidget =
				Cast<UCommonWidgetCarousel>(FoundNavCarousel);
			if (!LinkedCarouselWidget)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("linked_carousel"));
				Details->SetStringField(TEXT("widget"), CarouselName);
				Details->SetStringField(TEXT("expected"), TEXT("CommonWidgetCarousel"));
				OutError = FUnrealMCPResult::Error(
					TEXT("WidgetNotFound"),
					FString::Printf(
						TEXT("linked_carousel '%s' is not a CommonWidgetCarousel sibling"),
						*CarouselName),
					Details);
				return false;
			}
			NavBar->SetLinkedCarousel(LinkedCarouselWidget);
			Applied.Add(TEXT("linked_carousel"));
			Readback->SetStringField(TEXT("linked_carousel"), LinkedCarouselWidget->GetName());
		}
		else if (UCommonVisibilityWidgetBase* Visibility =
			Cast<UCommonVisibilityWidgetBase>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("visibility_controls"),
				TEXT("show_for_gamepad"),
				TEXT("show_for_mouse_keyboard"),
				TEXT("show_for_touch")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			bool bShowGamepad = false;
			bool bHasShowGamepad = false;
			bool bShowMouseKeyboard = false;
			bool bHasShowMouseKeyboard = false;
			bool bShowTouch = false;
			bool bHasShowTouch = false;
			if (!_PieHandler::ReadBool(
					CommonUiParams, TEXT("show_for_gamepad"), bShowGamepad, bHasShowGamepad, Error)
				|| !_PieHandler::ReadBool(
					CommonUiParams,
					TEXT("show_for_mouse_keyboard"),
					bShowMouseKeyboard,
					bHasShowMouseKeyboard,
					Error)
				|| !_PieHandler::ReadBool(
					CommonUiParams, TEXT("show_for_touch"), bShowTouch, bHasShowTouch, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (CommonUiParams->HasField(TEXT("visibility_controls")))
			{
				const TSharedPtr<FJsonObject> Controls =
					FUnrealMCPUtils::GetObjectParam(CommonUiParams, TEXT("visibility_controls"));
				if (!Controls.IsValid())
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("visibility_controls must be an object of platform: bool"));
					return false;
				}
				if (Controls->Values.Num() > 32)
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("visibility_controls has more than 32 entries"));
					return false;
				}
				Visibility->VisibilityControls.Reset();
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Controls->Values)
				{
					bool bValue = false;
					if (!Pair.Value.IsValid() || !Pair.Value->TryGetBool(bValue))
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("InvalidRequest"),
							FString::Printf(
								TEXT("visibility_controls.%s must be a bool"), *Pair.Key));
						return false;
					}
					Visibility->VisibilityControls.Add(FName(*Pair.Key), bValue);
				}
				Applied.Add(TEXT("visibility_controls"));
			}
			if (bHasShowGamepad)
			{
				Visibility->bShowForGamepad = bShowGamepad;
				Applied.Add(TEXT("show_for_gamepad"));
			}
			if (bHasShowMouseKeyboard)
			{
				Visibility->bShowForMouseAndKeyboard = bShowMouseKeyboard;
				Applied.Add(TEXT("show_for_mouse_keyboard"));
			}
			if (bHasShowTouch)
			{
				Visibility->bShowForTouch = bShowTouch;
				Applied.Add(TEXT("show_for_touch"));
			}
			Readback->SetBoolField(TEXT("show_for_gamepad"), Visibility->bShowForGamepad);
			Readback->SetBoolField(
				TEXT("show_for_mouse_keyboard"), Visibility->bShowForMouseAndKeyboard);
			Readback->SetBoolField(TEXT("show_for_touch"), Visibility->bShowForTouch);
		}
		else if (UCommonVideoPlayer* Video = Cast<UCommonVideoPlayer>(Target))
		{
			const TArray<FString> Allowed = {
				TEXT("video"),
				TEXT("play"),
				TEXT("pause"),
				TEXT("play_from_start"),
				TEXT("seek"),
				TEXT("playback_rate"),
				TEXT("looping"),
				TEXT("muted")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FString VideoPath;
			bool bHasVideoSource = false;
			bool bPlay = false;
			bool bHasPlay = false;
			bool bPause = false;
			bool bHasPause = false;
			bool bPlayFromStart = false;
			bool bHasPlayFromStart = false;
			double SeekTime = 0.0;
			bool bHasSeek = false;
			double PlaybackRate = 1.0;
			bool bHasPlaybackRate = false;
			bool bLooping = false;
			bool bHasLooping = false;
			bool bMuted = false;
			bool bHasMuted = false;
			if (!CommonUi::ReadString(CommonUiParams, TEXT("video"), VideoPath, bHasVideoSource, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("play"), bPlay, bHasPlay, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("pause"), bPause, bHasPause, Error)
				|| !_PieHandler::ReadBool(
					CommonUiParams,
					TEXT("play_from_start"),
					bPlayFromStart,
					bHasPlayFromStart,
					Error)
				|| !_PieHandler::ReadNumber(CommonUiParams, TEXT("seek"), SeekTime, bHasSeek, Error)
				|| !_PieHandler::ReadNumber(
					CommonUiParams,
					TEXT("playback_rate"),
					PlaybackRate,
					bHasPlaybackRate,
					Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("looping"), bLooping, bHasLooping, Error)
				|| !_PieHandler::ReadBool(CommonUiParams, TEXT("muted"), bMuted, bHasMuted, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			Readback->SetBoolField(TEXT("available"), !VideoPath.IsEmpty());
			Readback->SetNumberField(TEXT("playback_time_before"), Video->GetPlaybackTime());
			if (bHasVideoSource)
			{
				FString LoadError;
				UMediaSource* Source = Cast<UMediaSource>(
					FUnrealMCPUtils::LoadAsset(VideoPath, LoadError));
				if (!Source)
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("AssetNotFound"),
						LoadError.IsEmpty() ? TEXT("video was not found") : LoadError);
					return false;
				}
				Video->SetVideo(Source);
				Applied.Add(TEXT("video"));
			}
			if (bHasPlaybackRate)
			{
				Video->SetPlaybackRate(static_cast<float>(PlaybackRate));
				Applied.Add(TEXT("playback_rate"));
			}
			if (bHasLooping)
			{
				Video->SetLooping(bLooping);
				Applied.Add(TEXT("looping"));
			}
			if (bHasMuted)
			{
				Video->SetIsMuted(bMuted);
				Applied.Add(TEXT("muted"));
			}
			if (bHasSeek)
			{
				Video->Seek(static_cast<float>(SeekTime));
				Applied.Add(TEXT("seek"));
			}
			if (bHasPlayFromStart && bPlayFromStart)
			{
				Video->PlayFromStart();
				Applied.Add(TEXT("play_from_start"));
			}
			if (bHasPlay && bPlay)
			{
				Video->Play();
				Applied.Add(TEXT("play"));
			}
			if (bHasPause && bPause)
			{
				Video->Pause();
				Applied.Add(TEXT("pause"));
			}
			Readback->SetNumberField(TEXT("playback_time_after"), Video->GetPlaybackTime());
			Readback->SetBoolField(TEXT("is_playing"), Video->IsPlaying());
			Readback->SetBoolField(TEXT("is_paused"), Video->IsPaused());
			Readback->SetBoolField(TEXT("is_looping"), Video->IsLooping());
			Readback->SetBoolField(TEXT("is_muted"), Video->IsMuted());
		}
		else if (UCommonActionWidget* Action = Cast<UCommonActionWidget>(Target))
		{
			const TArray<FString> Allowed = {TEXT("input_action"), TEXT("icon_rim_brush")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			FDataTableRowHandle InputActionRow;
			bool bHasInputAction = false;
			if (!ReadRowHandle(
					CommonUiParams,
					TEXT("input_action"),
					InputActionRow,
					bHasInputAction,
					Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasInputAction)
			{
				Action->SetInputAction(InputActionRow);
				Applied.Add(TEXT("input_action"));
			}
			const TSharedPtr<FJsonObject> BrushObject =
				FUnrealMCPUtils::GetObjectParam(CommonUiParams, TEXT("icon_rim_brush"));
			if (CommonUiParams->HasField(TEXT("icon_rim_brush")))
			{
				if (!BrushObject.IsValid())
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("icon_rim_brush must be an object"));
					return false;
				}
				FSlateBrush Brush;
				UObject* Resource = nullptr;
				FString ResourcePath;
				if (BrushObject->TryGetStringField(TEXT("texture"), ResourcePath)
					&& !ResourcePath.IsEmpty())
				{
					FString LoadError;
					Resource = FUnrealMCPUtils::LoadAsset(ResourcePath, LoadError);
					if (!Resource || !Resource->IsA(UTexture2D::StaticClass()))
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("AssetNotFound"),
							LoadError.IsEmpty() ? TEXT("icon_rim_brush texture was not found") : LoadError);
						return false;
					}
				}
				else if (BrushObject->TryGetStringField(TEXT("material"), ResourcePath)
					&& !ResourcePath.IsEmpty())
				{
					FString LoadError;
					Resource = FUnrealMCPUtils::LoadAsset(ResourcePath, LoadError);
					if (!Resource || !Resource->IsA(UMaterialInterface::StaticClass()))
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("AssetNotFound"),
							LoadError.IsEmpty() ? TEXT("icon_rim_brush material was not found") : LoadError);
						return false;
					}
				}
				Brush.SetResourceObject(Resource);
				const TSharedPtr<FJsonObject> TintObject =
					FUnrealMCPUtils::GetObjectParam(BrushObject, TEXT("tint"));
				FLinearColor Tint = FLinearColor::White;
				if (TintObject.IsValid())
				{
					double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
					if (!TintObject->TryGetNumberField(TEXT("r"), R)
						|| !TintObject->TryGetNumberField(TEXT("g"), G)
						|| !TintObject->TryGetNumberField(TEXT("b"), B))
					{
						OutError = FUnrealMCPResult::Error(
							TEXT("InvalidRequest"), TEXT("icon_rim_brush tint needs numeric r, g, and b"));
						return false;
					}
					TintObject->TryGetNumberField(TEXT("a"), A);
					Tint = FLinearColor(R, G, B, A);
				}
				Brush.TintColor = FSlateColor(Tint);
				Action->SetIconRimBrush(Brush);
				Applied.Add(TEXT("icon_rim_brush"));
			}
		}
		else if (UCommonBoundActionBar* BoundBar = Cast<UCommonBoundActionBar>(Target))
		{
			const TArray<FString> Allowed = {TEXT("display_owning_player_actions_only")};
			if (!CommonUi::ValidateKeys(CommonUiParams, Allowed, OutError))
			{
				return false;
			}
			bool bOnlyOwning = false;
			bool bHasOnlyOwning = false;
			if (!_PieHandler::ReadBool(
					CommonUiParams,
					TEXT("display_owning_player_actions_only"),
					bOnlyOwning,
					bHasOnlyOwning,
					Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasOnlyOwning)
			{
				BoundBar->SetDisplayOwningPlayerActionsOnly(bOnlyOwning);
				Applied.Add(TEXT("display_owning_player_actions_only"));
			}
			Readback->SetNumberField(TEXT("num_entries"), BoundBar->GetNumEntries());
		}
		else
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(
				TEXT("widget_class"),
				Target->GetClass() ? Target->GetClass()->GetName() : FString());
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("CommonButtonBase")),
				 MakeShared<FJsonValueString>(TEXT("CommonRotator")),
				 MakeShared<FJsonValueString>(TEXT("CommonTabListWidgetBase")),
				 MakeShared<FJsonValueString>(TEXT("CommonActivatableWidget")),
				 MakeShared<FJsonValueString>(TEXT("CommonActivatableWidgetContainerBase")),
				 MakeShared<FJsonValueString>(TEXT("CommonWidgetCarousel")),
				 MakeShared<FJsonValueString>(TEXT("CommonWidgetCarouselNavBar")),
				 MakeShared<FJsonValueString>(TEXT("CommonVisibilityWidgetBase")),
				 MakeShared<FJsonValueString>(TEXT("CommonVideoPlayer")),
				 MakeShared<FJsonValueString>(TEXT("CommonActionWidget")),
				 MakeShared<FJsonValueString>(TEXT("CommonBoundActionBar")),
				 MakeShared<FJsonValueString>(TEXT("CommonLoadGuard")),
				 MakeShared<FJsonValueString>(TEXT("CommonNumericTextBlock")),
				 MakeShared<FJsonValueString>(TEXT("CommonDateTimeTextBlock")),
				 MakeShared<FJsonValueString>(TEXT("CommonLazyWidget"))});
			OutError = FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("'%s' has no common_ui writer"), *Target->GetName()),
				Details);
			return false;
		}

		Payload->SetObjectField(TEXT("common_ui_readback"), Readback);
		return true;
	}
}
