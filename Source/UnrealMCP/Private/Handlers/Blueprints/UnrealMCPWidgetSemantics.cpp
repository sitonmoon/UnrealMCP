#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "CommonActivatableWidget.h"
#include "CommonActionWidget.h"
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
#include "Input/CommonBoundActionBar.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Components/Border.h"
#include "Components/CircularThrobber.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/InputKeySelector.h"
#include "Components/InvalidationBox.h"
#include "Components/MenuAnchor.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/NamedSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/RetainerBox.h"
#include "Components/RichTextBlock.h"
#include "Components/SafeZone.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Viewport.h"
#include "Components/WindowTitleBarArea.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Utils/UnrealMCPUtils.h"

namespace _WidgetSemantics
{
	namespace Impl
	{
		void CopyProperty(
			const UWidget* Widget,
			const TSharedPtr<FJsonObject>& Block,
			const TCHAR* PropertyName,
			const TCHAR* Key)
		{
			if (!Block.IsValid() || !Widget)
			{
				return;
			}
			TSharedPtr<FJsonValue> Value;
			FString Error;
			if (FUnrealMCPUtils::EditablePropertyToJson(Widget, PropertyName, Value, Error)
				&& Value.IsValid())
			{
				Block->SetField(Key, Value);
			}
		}

		void AddBlockIfAny(
			const TSharedPtr<FJsonObject>& Payload,
			const TCHAR* BlockName,
			const TSharedPtr<FJsonObject>& Block)
		{
			if (Block.IsValid() && Block->Values.Num() > 0)
			{
				Payload->SetObjectField(BlockName, Block);
			}
		}

		TSharedPtr<FJsonObject> KeyChordToJson(const FInputChord& Chord)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("key"), Chord.Key.GetFName().ToString());
			Json->SetBoolField(TEXT("ctrl"), Chord.bCtrl);
			Json->SetBoolField(TEXT("shift"), Chord.bShift);
			Json->SetBoolField(TEXT("alt"), Chord.bAlt);
			Json->SetBoolField(TEXT("cmd"), Chord.bCmd);
			return Json;
		}

		FString RotatorText(const UCommonRotator* Rotator)
		{
			if (!Rotator || !Rotator->GetWidgetFromName(TEXT("MyText")))
			{
				return FString();
			}
			return Rotator->GetSelectedText().ToString();
		}

		TSharedPtr<FJsonObject> DataTableRowToJson(const FDataTableRowHandle& Handle)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(
				TEXT("data_table"),
				Handle.DataTable ? Handle.DataTable->GetPathName() : FString());
			Json->SetStringField(TEXT("row"), Handle.RowName.ToString());
			return Json;
		}
	}

	void Append(UWidget* Widget, const TSharedPtr<FJsonObject>& Payload)
	{
		if (!Widget || !Payload.IsValid())
		{
			return;
		}

#if WITH_EDITORONLY_DATA
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetBoolField(TEXT("override_defaults"), Widget->bOverrideAccessibleDefaults != 0);
			Block->SetBoolField(
				TEXT("can_children_be_accessible"), Widget->bCanChildrenBeAccessible != 0);
			if (const UEnum* BehaviorEnum = StaticEnum<ESlateAccessibleBehavior>())
			{
				Block->SetStringField(
					TEXT("behavior"),
					BehaviorEnum->GetNameStringByValue(static_cast<int64>(Widget->AccessibleBehavior)));
				Block->SetStringField(
					TEXT("summary_behavior"),
					BehaviorEnum->GetNameStringByValue(
						static_cast<int64>(Widget->AccessibleSummaryBehavior)));
				Block->SetNumberField(
					TEXT("behavior_value"), static_cast<int32>(Widget->AccessibleBehavior));
				Block->SetNumberField(
					TEXT("summary_behavior_value"),
					static_cast<int32>(Widget->AccessibleSummaryBehavior));
			}
			Block->SetStringField(TEXT("text"), Widget->AccessibleText.ToString());
			Block->SetStringField(TEXT("summary_text"), Widget->AccessibleSummaryText.ToString());
#if WITH_ACCESSIBILITY
			Block->SetStringField(TEXT("effective_text"), Widget->GetAccessibleText().ToString());
			Block->SetStringField(
				TEXT("effective_summary_text"),
				Widget->GetAccessibleSummaryText().ToString());
#endif
			Impl::AddBlockIfAny(Payload, TEXT("accessibility"), Block);
		}
#endif

		if (const UImage* Image = Cast<UImage>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Brush"), TEXT("brush"));
			Impl::CopyProperty(Widget, Block, TEXT("ColorAndOpacity"), TEXT("color_and_opacity"));
			Impl::AddBlockIfAny(Payload, TEXT("image"), Block);
		}
		else if (const UBorder* Border = Cast<UBorder>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Background"), TEXT("background"));
			Impl::CopyProperty(Widget, Block, TEXT("Padding"), TEXT("padding"));
			Impl::CopyProperty(Widget, Block, TEXT("HorizontalAlignment"), TEXT("horizontal_alignment"));
			Impl::CopyProperty(Widget, Block, TEXT("VerticalAlignment"), TEXT("vertical_alignment"));
			Impl::CopyProperty(Widget, Block, TEXT("ContentColorAndOpacity"), TEXT("content_color_and_opacity"));
			Impl::CopyProperty(Widget, Block, TEXT("DesiredSizeScale"), TEXT("desired_size_scale"));
			Impl::AddBlockIfAny(Payload, TEXT("border"), Block);
		}
		else if (const UComboBoxString* Combo = Cast<UComboBoxString>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Impl::CopyProperty(Widget, Block, TEXT("ItemStyle"), TEXT("item_style"));
			Impl::CopyProperty(Widget, Block, TEXT("ContentPadding"), TEXT("content_padding"));
			Impl::CopyProperty(Widget, Block, TEXT("MaxListHeight"), TEXT("max_list_height"));
			Impl::CopyProperty(Widget, Block, TEXT("HasDownArrow"), TEXT("has_down_arrow"));
			Block->SetStringField(TEXT("selected_option"), Combo->GetSelectedOption());
			Block->SetNumberField(TEXT("option_count"), Combo->GetOptionCount());
			TArray<TSharedPtr<FJsonValue>> Options;
			for (int32 Index = 0; Index < Combo->GetOptionCount() && Index < 50; ++Index)
			{
				Options.Add(MakeShared<FJsonValueString>(Combo->GetOptionAtIndex(Index)));
			}
			Block->SetArrayField(TEXT("options"), Options);
			Block->SetBoolField(TEXT("options_truncated"), Combo->GetOptionCount() > Options.Num());
			Impl::AddBlockIfAny(Payload, TEXT("combo"), Block);
		}
		else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("TextStyleSet"), TEXT("text_style_set"));
			Impl::CopyProperty(Widget, Block, TEXT("DecoratorClasses"), TEXT("decorator_classes"));
			const FTextBlockStyle& Style = RichText->GetDefaultTextStyle();
			Block->SetNumberField(TEXT("font_size"), Style.Font.Size);
			const FString FontPath =
				Style.Font.FontObject ? Style.Font.FontObject->GetPathName() : FString();
			Block->SetStringField(TEXT("font"), FontPath);
			Block->SetStringField(TEXT("typeface"), Style.Font.TypefaceFontName.ToString());
			Impl::AddBlockIfAny(Payload, TEXT("rich_text"), Block);
		}
		else if (const UEditableText* EditableText = Cast<UEditableText>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Block->SetBoolField(TEXT("is_read_only"), EditableText->IsReadOnly);
			Impl::AddBlockIfAny(Payload, TEXT("editable"), Block);
		}
		else if (const UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Block->SetBoolField(TEXT("is_read_only"), EditableBox->IsReadOnly);
			Impl::AddBlockIfAny(Payload, TEXT("editable"), Block);
		}
		else if (const UMultiLineEditableTextBox* MultiLineBox = Cast<UMultiLineEditableTextBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Block->SetBoolField(TEXT("is_read_only"), MultiLineBox->bIsReadOnly);
			Impl::AddBlockIfAny(Payload, TEXT("editable"), Block);
		}
		else if (const UMultiLineEditableText* MultiLineText = Cast<UMultiLineEditableText>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Block->SetBoolField(TEXT("is_read_only"), MultiLineText->bIsReadOnly);
			Impl::AddBlockIfAny(Payload, TEXT("editable"), Block);
		}
		else if (const UInputKeySelector* Selector = Cast<UInputKeySelector>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidgetStyle"), TEXT("widget_style"));
			Impl::CopyProperty(Widget, Block, TEXT("TextStyle"), TEXT("text_style"));
			Impl::CopyProperty(Widget, Block, TEXT("bAllowModifierKeys"), TEXT("allow_modifier_keys"));
			Impl::CopyProperty(Widget, Block, TEXT("bAllowGamepadKeys"), TEXT("allow_gamepad_keys"));
			Impl::CopyProperty(Widget, Block, TEXT("EscapeKeys"), TEXT("escape_keys"));
			Impl::CopyProperty(Widget, Block, TEXT("KeySelectionText"), TEXT("key_selection_text"));
			Impl::CopyProperty(Widget, Block, TEXT("NoKeySpecifiedText"), TEXT("no_key_specified_text"));
			Block->SetObjectField(TEXT("selected_key"), Impl::KeyChordToJson(Selector->SelectedKey));
			Impl::AddBlockIfAny(Payload, TEXT("input_key"), Block);
		}
		else if (const UScrollBox* Scroll = Cast<UScrollBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("ScrollBarVisibility"), TEXT("scroll_bar_visibility"));
			Impl::CopyProperty(Widget, Block, TEXT("bAlwaysShowScrollbar"), TEXT("always_show_scrollbar"));
			Impl::CopyProperty(Widget, Block, TEXT("ScrollbarThickness"), TEXT("scrollbar_thickness"));
			Impl::CopyProperty(Widget, Block, TEXT("WidgetBarStyle"), TEXT("widget_bar_style"));
			Block->SetNumberField(TEXT("scroll_offset"), Scroll->GetScrollOffset());
			Block->SetNumberField(TEXT("scroll_offset_of_end"), Scroll->GetScrollOffsetOfEnd());
			Impl::AddBlockIfAny(Payload, TEXT("scroll_box"), Block);
		}
		else if (const URetainerBox* Retainer = Cast<URetainerBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Phase"), TEXT("phase"));
			Impl::CopyProperty(Widget, Block, TEXT("PhaseCount"), TEXT("phase_count"));
			Impl::CopyProperty(Widget, Block, TEXT("bRetainRender"), TEXT("retain_render"));
			Impl::CopyProperty(Widget, Block, TEXT("RenderOnInvalidation"), TEXT("render_on_invalidation"));
			Impl::CopyProperty(Widget, Block, TEXT("RenderOnPhase"), TEXT("render_on_phase"));
			Impl::CopyProperty(Widget, Block, TEXT("EffectMaterial"), TEXT("effect_material"));
			Impl::CopyProperty(Widget, Block, TEXT("TextureParameter"), TEXT("texture_parameter"));
			if (const UMaterialInstanceDynamic* EffectMaterial = Retainer->GetEffectMaterial())
			{
				Block->SetStringField(TEXT("effect_material_class"), EffectMaterial->GetClass()->GetPathName());
				Block->SetBoolField(TEXT("is_dynamic_material"), true);
			}
			Impl::AddBlockIfAny(Payload, TEXT("retainer"), Block);
		}
		else if (const UInvalidationBox* Invalidation = Cast<UInvalidationBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("bCanCache"), TEXT("can_cache"));
			Block->SetBoolField(TEXT("can_cache"), Invalidation->GetCanCache());
			Impl::AddBlockIfAny(Payload, TEXT("invalidation"), Block);
		}
		else if (const USizeBox* Size = Cast<USizeBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("WidthOverride"), TEXT("width_override"));
			Impl::CopyProperty(Widget, Block, TEXT("HeightOverride"), TEXT("height_override"));
			Impl::CopyProperty(Widget, Block, TEXT("MinDesiredWidth"), TEXT("min_desired_width"));
			Impl::CopyProperty(Widget, Block, TEXT("MinDesiredHeight"), TEXT("min_desired_height"));
			Impl::CopyProperty(Widget, Block, TEXT("MaxDesiredWidth"), TEXT("max_desired_width"));
			Impl::CopyProperty(Widget, Block, TEXT("MaxDesiredHeight"), TEXT("max_desired_height"));
			Impl::CopyProperty(Widget, Block, TEXT("MinAspectRatio"), TEXT("min_aspect_ratio"));
			Impl::CopyProperty(Widget, Block, TEXT("MaxAspectRatio"), TEXT("max_aspect_ratio"));
			Impl::AddBlockIfAny(Payload, TEXT("size_box"), Block);
		}
		else if (const UScaleBox* Scale = Cast<UScaleBox>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Stretch"), TEXT("stretch"));
			Impl::CopyProperty(Widget, Block, TEXT("StretchDirection"), TEXT("stretch_direction"));
			Impl::CopyProperty(Widget, Block, TEXT("UserSpecifiedScale"), TEXT("user_specified_scale"));
			Impl::CopyProperty(Widget, Block, TEXT("IgnoreInheritedScale"), TEXT("ignore_inherited_scale"));
			Impl::AddBlockIfAny(Payload, TEXT("scale_box"), Block);
		}
		else if (const USafeZone* Safe = Cast<USafeZone>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetBoolField(TEXT("pad_left"), Safe->PadLeft);
			Block->SetBoolField(TEXT("pad_right"), Safe->PadRight);
			Block->SetBoolField(TEXT("pad_top"), Safe->PadTop);
			Block->SetBoolField(TEXT("pad_bottom"), Safe->PadBottom);
			Impl::AddBlockIfAny(Payload, TEXT("safe_zone"), Block);
		}
		else if (const UWindowTitleBarArea* TitleBar = Cast<UWindowTitleBarArea>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Padding"), TEXT("padding"));
			Impl::CopyProperty(Widget, Block, TEXT("HorizontalAlignment"), TEXT("horizontal_alignment"));
			Impl::CopyProperty(Widget, Block, TEXT("VerticalAlignment"), TEXT("vertical_alignment"));
			Impl::CopyProperty(Widget, Block, TEXT("bWindowButtonsEnabled"), TEXT("window_buttons_enabled"));
			Impl::CopyProperty(Widget, Block, TEXT("bDoubleClickTogglesFullscreen"), TEXT("double_click_toggles_fullscreen"));
			Impl::AddBlockIfAny(Payload, TEXT("window_title_bar_area"), Block);
		}
		else if (const UCircularThrobber* Circular = Cast<UCircularThrobber>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetNumberField(TEXT("number_of_pieces"), Circular->NumberOfPieces);
			Block->SetNumberField(TEXT("period"), Circular->Period);
			Block->SetNumberField(TEXT("radius"), Circular->Radius);
			Impl::AddBlockIfAny(Payload, TEXT("circular_throbber"), Block);
		}
		else if (const UMenuAnchor* Anchor = Cast<UMenuAnchor>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Impl::CopyProperty(Widget, Block, TEXT("Placement"), TEXT("placement"));
			Impl::CopyProperty(Widget, Block, TEXT("bFitInWindow"), TEXT("fit_in_window"));
			Impl::CopyProperty(Widget, Block, TEXT("MenuClass"), TEXT("menu_class"));
			Block->SetBoolField(TEXT("is_open"), Anchor->IsOpen());
			Impl::AddBlockIfAny(Payload, TEXT("menu_anchor"), Block);
		}
		else if (const UNamedSlot* NamedSlot = Cast<UNamedSlot>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetStringField(TEXT("slot_name"), Widget->GetName());
			const UWidget* Content = NamedSlot->GetContent();
			Block->SetBoolField(TEXT("has_content"), Content != nullptr);
			Block->SetStringField(TEXT("content"), Content ? Content->GetName() : FString());
			Block->SetStringField(
				TEXT("content_class"),
				Content && Content->GetClass() ? Content->GetClass()->GetName() : FString());
			Impl::AddBlockIfAny(Payload, TEXT("named_slot"), Block);
		}
		else if (const UViewport* Viewport = Cast<UViewport>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetBoolField(TEXT("experimental"), true);
			Impl::CopyProperty(Widget, Block, TEXT("BackgroundColor"), TEXT("background_color"));
			const UWorld* ViewportWorld = Viewport->GetViewportWorld();
			Block->SetBoolField(TEXT("has_world"), ViewportWorld != nullptr);
			if (ViewportWorld)
			{
				Block->SetStringField(TEXT("world_name"), ViewportWorld->GetName());
			}
			Impl::AddBlockIfAny(Payload, TEXT("viewport"), Block);
		}
		else if (Cast<UNativeWidgetHost>(Widget))
		{
			TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
			Block->SetStringField(TEXT("content_type"), TEXT("slate_widget"));
			Block->SetStringField(
				TEXT("unsupported_reason"),
				TEXT("NativeWidgetHost content is a TSharedRef<SWidget> and cannot be built from JSON; only the widget itself is addressable."));
			Impl::AddBlockIfAny(Payload, TEXT("native_widget_host"), Block);
		}

		TSharedPtr<FJsonObject> Common = MakeShared<FJsonObject>();
		if (const UCommonRotator* Rotator = Cast<UCommonRotator>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("rotator"));
			Common->SetNumberField(TEXT("selected_index"), Rotator->GetSelectedIndex());
			Common->SetStringField(TEXT("selected_text"), Impl::RotatorText(Rotator));
			Common->SetBoolField(TEXT("selected"), Rotator->GetSelected());
			Common->SetBoolField(TEXT("interaction_enabled"), Rotator->IsInteractionEnabled());
			if (const FObjectProperty* TextProperty =
					FindFProperty<FObjectProperty>(UCommonRotator::StaticClass(), TEXT("MyText")))
			{
				if (const UCommonTextBlock* Text =
						Cast<UCommonTextBlock>(TextProperty->GetObjectPropertyValue_InContainer(Rotator)))
				{
					Common->SetStringField(TEXT("text_widget"), Text->GetName());
					Impl::CopyProperty(Text, Common, TEXT("Style"), TEXT("style_asset"));
				}
			}
		}
		else if (const UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("button"));
			Common->SetBoolField(TEXT("selected"), Button->GetSelected());
			Common->SetBoolField(TEXT("interaction_enabled"), Button->IsInteractionEnabled());
			Impl::CopyProperty(Widget, Common, TEXT("Style"), TEXT("style_asset"));
			FDataTableRowHandle InputActionRow;
			if (Button->GetInputAction(InputActionRow))
			{
				Common->SetObjectField(
					TEXT("input_action"), Impl::DataTableRowToJson(InputActionRow));
			}
		}
		else if (const UCommonTabListWidgetBase* Tabs = Cast<UCommonTabListWidgetBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("tab_list"));
			Common->SetNumberField(TEXT("tab_count"), Tabs->GetTabCount());
			Common->SetStringField(TEXT("selected_tab_id"), Tabs->GetSelectedTabId().ToString());
			const UCommonAnimatedSwitcher* Linked = Tabs->GetLinkedSwitcher();
			Common->SetStringField(
				TEXT("linked_switcher"), Linked ? Linked->GetName() : FString());
		}
		else if (const UCommonActivatableWidget* Activatable = Cast<UCommonActivatableWidget>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("activatable"));
			Common->SetBoolField(TEXT("is_activated"), Activatable->IsActivated());
		}
		else if (const UCommonActivatableWidgetContainerBase* Container =
			Cast<UCommonActivatableWidgetContainerBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("container"));
			Common->SetNumberField(TEXT("num_widgets"), Container->GetNumWidgets());
			const UCommonActivatableWidget* Active = Container->GetActiveWidget();
			Common->SetStringField(TEXT("active_widget"), Active ? Active->GetName() : FString());
		}
		else if (const UCommonWidgetCarousel* Carousel = Cast<UCommonWidgetCarousel>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("carousel"));
			Common->SetNumberField(TEXT("active_index"), Carousel->GetActiveWidgetIndex());
		}
		else if (const UCommonWidgetCarouselNavBar* NavBar = Cast<UCommonWidgetCarouselNavBar>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("nav_bar"));
			Impl::CopyProperty(Widget, Common, TEXT("LinkedCarousel"), TEXT("linked_carousel"));
			Impl::CopyProperty(Widget, Common, TEXT("ButtonWidgetType"), TEXT("button_widget_type"));
			TSharedPtr<FJsonValue> ButtonsValue;
			FString ButtonsError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Widget, TEXT("Buttons"), ButtonsValue, ButtonsError)
				&& ButtonsValue.IsValid() && ButtonsValue->Type == EJson::Array)
			{
				Common->SetNumberField(TEXT("button_count"), ButtonsValue->AsArray().Num());
			}
		}
		else if (const UCommonAnimatedSwitcher* Switcher = Cast<UCommonAnimatedSwitcher>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("switcher"));
			Common->SetNumberField(TEXT("active_index"), Switcher->GetActiveWidgetIndex());
			Common->SetNumberField(TEXT("widget_count"), Switcher->GetNumWidgets());
		}
		else if (const UCommonVisibilitySwitcher* VisibilitySwitcher =
			Cast<UCommonVisibilitySwitcher>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("switcher"));
			Common->SetNumberField(TEXT("active_index"), VisibilitySwitcher->GetActiveWidgetIndex());
			Common->SetNumberField(
				TEXT("widget_count"), VisibilitySwitcher->GetChildrenCount());
		}
		else if (const UCommonVisibilityWidgetBase* Visibility =
			Cast<UCommonVisibilityWidgetBase>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("visibility"));
			Impl::CopyProperty(Widget, Common, TEXT("VisibilityControls"), TEXT("visibility_controls"));
			Common->SetBoolField(TEXT("show_for_gamepad"), Visibility->bShowForGamepad);
			Common->SetBoolField(
				TEXT("show_for_mouse_keyboard"), Visibility->bShowForMouseAndKeyboard);
			Common->SetBoolField(TEXT("show_for_touch"), Visibility->bShowForTouch);
		}
		else if (const UCommonVideoPlayer* Video = Cast<UCommonVideoPlayer>(Widget))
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
		else if (const UCommonBoundActionBar* BoundBar = Cast<UCommonBoundActionBar>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("bound_action_bar"));
			Common->SetNumberField(TEXT("num_entries"), BoundBar->GetNumEntries());
			Impl::CopyProperty(
				Widget,
				Common,
				TEXT("bDisplayOwningPlayerActionsOnly"),
				TEXT("display_owning_player_actions_only"));
		}
		else if (const UCommonNumericTextBlock* Numeric = Cast<UCommonNumericTextBlock>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("numeric"));
			Common->SetNumberField(TEXT("target_value"), Numeric->GetTargetValue());
			Common->SetBoolField(TEXT("is_interpolating"), Numeric->IsInterpolatingNumericValue());
		}
		else if (const UCommonDateTimeTextBlock* DateTime = Cast<UCommonDateTimeTextBlock>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("date_time"));
			Common->SetStringField(TEXT("date_time"), DateTime->GetDateTime().ToIso8601());
		}
		else if (const UCommonLazyImage* LazyImage = Cast<UCommonLazyImage>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("lazy_image"));
			Common->SetBoolField(TEXT("is_loading"), LazyImage->IsLoading());
		}
		else if (const UCommonLazyWidget* Lazy = Cast<UCommonLazyWidget>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("lazy_widget"));
			Common->SetBoolField(TEXT("is_loading"), Lazy->IsLoading());
		}
		else if (const UCommonLoadGuard* Guard = Cast<UCommonLoadGuard>(Widget))
		{
			Common->SetStringField(TEXT("family"), TEXT("load_guard"));
			Common->SetBoolField(TEXT("is_loading"), Guard->IsLoading());
		}
		else if (!Common->Values.Num() && Widget->GetClass()
			&& Widget->GetClass()->GetPathName().StartsWith(TEXT("/Script/CommonUI.")))
		{
			Common->SetStringField(TEXT("family"), TEXT("common_widget"));
			Common->SetStringField(TEXT("widget_class"), Widget->GetClass()->GetName());
		}
		Impl::AddBlockIfAny(Payload, TEXT("common_ui"), Common);
	}
}
