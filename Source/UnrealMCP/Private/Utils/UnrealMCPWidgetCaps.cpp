#include "Utils/UnrealMCPWidgetCaps.h"

#include "Components/Widget.h"

namespace _WidgetCaps
{
	namespace Impl
	{
		static const FWidgetCaps CapsTable[] = {
			// Base classes.
			{TEXT("Widget"), TEXT(""), TEXT("other"), EWidgetLevel::Identify, false, false},
			{TEXT("UserWidget"), TEXT(""), TEXT("user_widget"), EWidgetLevel::DesignRead, false, false},
			{TEXT("PanelWidget"), TEXT(""), TEXT("panel"), EWidgetLevel::Identify, false, false},
			{TEXT("ContentWidget"), TEXT(""), TEXT("container"), EWidgetLevel::Identify, false, false},

			// UMG containers and layout.
			{TEXT("CanvasPanel"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("Overlay"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("HorizontalBox"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("VerticalBox"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("GridPanel"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("UniformGridPanel"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("WrapBox"), TEXT(""), TEXT("panel"), EWidgetLevel::Runtime, false, false},
			{TEXT("NamedSlot"), TEXT(""), TEXT("named_slot"), EWidgetLevel::DesignRead, false, false},
			{TEXT("SizeBox"), TEXT("size_box"), TEXT("size_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("ScaleBox"), TEXT("scale_box"), TEXT("scale_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("SafeZone"), TEXT("safe_zone"), TEXT("safe_zone"), EWidgetLevel::Runtime, false, false},
			{TEXT("ScrollBox"), TEXT("scroll_box"), TEXT("scrollbox"), EWidgetLevel::Runtime, true, false},
			{TEXT("ScrollBar"), TEXT("scroll_bar"), TEXT("scrollbar"), EWidgetLevel::DesignStyle, false, false},
			{TEXT("Spacer"), TEXT(""), TEXT("spacer"), EWidgetLevel::DesignRead, false, false},
			{TEXT("WindowTitleBarArea"), TEXT("window_title_bar_area"), TEXT("window_title_bar_area"), EWidgetLevel::Runtime, false, false},
			{TEXT("BackgroundBlur"), TEXT("background_blur"), TEXT("background_blur"), EWidgetLevel::Runtime, false, false},
			{TEXT("WidgetSwitcher"), TEXT(""), TEXT("switcher"), EWidgetLevel::Runtime, true, false},
			{TEXT("RetainerBox"), TEXT("retainer_box"), TEXT("retainer_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("InvalidationBox"), TEXT("invalidation_box"), TEXT("invalidation_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("Viewport"), TEXT(""), TEXT("viewport"), EWidgetLevel::DesignRead, false, false},
			{TEXT("NativeWidgetHost"), TEXT(""), TEXT("native_widget_host"), EWidgetLevel::DesignRead, false, false},

			// UMG content and interaction.
			{TEXT("Image"), TEXT("image"), TEXT("image"), EWidgetLevel::Runtime, false, false},
			{TEXT("TextBlock"), TEXT("text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("RichTextBlock"), TEXT("rich_text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("Border"), TEXT("border"), TEXT("border"), EWidgetLevel::Runtime, false, false},
			{TEXT("Button"), TEXT("button"), TEXT("button"), EWidgetLevel::Interactive, true, false},
			{TEXT("CheckBox"), TEXT("checkbox"), TEXT("checkbox"), EWidgetLevel::Interactive, true, true},
			{TEXT("ProgressBar"), TEXT("progress"), TEXT("progress"), EWidgetLevel::Runtime, false, false},
			{TEXT("Slider"), TEXT("slider"), TEXT("slider"), EWidgetLevel::Interactive, true, false},
			{TEXT("SpinBox"), TEXT("spin_box"), TEXT("spinbox"), EWidgetLevel::Interactive, true, false},
			{TEXT("ComboBoxString"), TEXT("combobox"), TEXT("combobox"), EWidgetLevel::Interactive, true, false},
			{TEXT("ComboBox"), TEXT(""), TEXT("combobox"), EWidgetLevel::Identify, true, false},
			{TEXT("EditableText"), TEXT("editable"), TEXT("editabletext"), EWidgetLevel::Interactive, true, false},
			{TEXT("EditableTextBox"), TEXT("editable"), TEXT("editabletext"), EWidgetLevel::Interactive, true, false},
			{TEXT("MultiLineEditableTextBox"), TEXT("editable"), TEXT("multiline"), EWidgetLevel::Interactive, true, false},
			{TEXT("MultiLineEditableText"), TEXT("editable"), TEXT("multiline_text"), EWidgetLevel::Interactive, true, false},
			{TEXT("ListViewBase"), TEXT("list_view"), TEXT("listview"), EWidgetLevel::Runtime, false, false},
			{TEXT("ListView"), TEXT("list_view"), TEXT("listview"), EWidgetLevel::Interactive, true, false},
			{TEXT("TileView"), TEXT("list_view"), TEXT("listview"), EWidgetLevel::Interactive, true, false},
			{TEXT("TreeView"), TEXT("list_view"), TEXT("treeview"), EWidgetLevel::Interactive, true, false},
			{TEXT("DynamicEntryBox"), TEXT("dynamic_entry_box"), TEXT("dynamic_entry_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("ExpandableArea"), TEXT("expandable_area"), TEXT("expandable_area"), EWidgetLevel::Interactive, true, false},
			{TEXT("InputKeySelector"), TEXT("input_key_selector"), TEXT("input_key_selector"), EWidgetLevel::Interactive, true, false},
			{TEXT("Throbber"), TEXT("throbber"), TEXT("throbber"), EWidgetLevel::Runtime, false, false},
			{TEXT("CircularThrobber"), TEXT("circular_throbber"), TEXT("circular_throbber"), EWidgetLevel::Runtime, false, false},
			{TEXT("MenuAnchor"), TEXT("menu_anchor"), TEXT("menu_anchor"), EWidgetLevel::Runtime, true, false},

			// CommonUI: classes that inherit a UMG capability keep the base kind.
			{TEXT("CommonUserWidget"), TEXT(""), TEXT("user_widget"), EWidgetLevel::DesignRead, false, false},
			{TEXT("CommonButtonBase"), TEXT("common_button"), TEXT("common_button"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonRotator"), TEXT("common_rotator"), TEXT("common_rotator"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonTextBlock"), TEXT("text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonRichTextBlock"), TEXT("rich_text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonNumericTextBlock"), TEXT("text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonBorder"), TEXT("border"), TEXT("border"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonVisibilityWidgetBase"), TEXT("border"), TEXT("border"), EWidgetLevel::DesignRead, false, false},
			{TEXT("CommonListView"), TEXT("list_view"), TEXT("listview"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonTileView"), TEXT("list_view"), TEXT("listview"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonTreeView"), TEXT("list_view"), TEXT("treeview"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonHierarchicalScrollBox"), TEXT("scroll_box"), TEXT("scrollbox"), EWidgetLevel::Runtime, true, false},
			{TEXT("CommonAnimatedSwitcher"), TEXT(""), TEXT("switcher"), EWidgetLevel::Runtime, true, false},
			{TEXT("CommonActivatableWidgetSwitcher"), TEXT(""), TEXT("switcher"), EWidgetLevel::Runtime, true, false},
			{TEXT("CommonVisibilitySwitcher"), TEXT(""), TEXT("switcher"), EWidgetLevel::Runtime, true, false},
			{TEXT("AnalogSlider"), TEXT("slider"), TEXT("slider"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonTabListWidgetBase"), TEXT(""), TEXT("common_tab_list"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonActivatableWidget"), TEXT("common_activatable"), TEXT("common_activatable"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonActivatableWidgetContainerBase"), TEXT(""), TEXT("common_container"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonActivatableWidgetStack"), TEXT(""), TEXT("common_stack"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonActivatableWidgetQueue"), TEXT(""), TEXT("common_queue"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonWidgetCarousel"), TEXT(""), TEXT("common_carousel"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonWidgetCarouselNavBar"), TEXT(""), TEXT("common_nav_bar"), EWidgetLevel::Interactive, true, false},
			{TEXT("CommonActionWidget"), TEXT(""), TEXT("common_action"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonLazyImage"), TEXT("image"), TEXT("image"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonLazyWidget"), TEXT(""), TEXT("common_lazy_widget"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonLoadGuard"), TEXT(""), TEXT("common_load_guard"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonVideoPlayer"), TEXT(""), TEXT("common_video_player"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonDateTimeTextBlock"), TEXT("text"), TEXT("text"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonCustomNavigation"), TEXT("border"), TEXT("border"), EWidgetLevel::DesignStyle, false, false},
			{TEXT("CommonVisualAttachment"), TEXT("size_box"), TEXT("size_box"), EWidgetLevel::Runtime, false, false},
			{TEXT("CommonBoundActionBar"), TEXT(""), TEXT("common_bound_action_bar"), EWidgetLevel::DesignRead, false, false},
			{TEXT("CommonBoundActionButton"), TEXT("common_button"), TEXT("common_button"), EWidgetLevel::Interactive, true, false},
		};

		static const TMap<FString, const FWidgetCaps*>& Index()
		{
			static const TMap<FString, const FWidgetCaps*> Cached = []()
			{
				TMap<FString, const FWidgetCaps*> Result;
				for (const FWidgetCaps& Caps : CapsTable)
				{
					Result.Add(Caps.ClassName, &Caps);
				}
				return Result;
			}();
			return Cached;
		}
	}

	const FWidgetCaps* FindByClassName(const FString& ClassName)
	{
		return Impl::Index().FindRef(ClassName);
	}

	const FWidgetCaps* FindForClass(const UClass* Class)
	{
		for (const UClass* Current = Class; Current; Current = Current->GetSuperClass())
		{
			if (const FWidgetCaps* Caps = FindByClassName(Current->GetName()))
			{
				return Caps;
			}
		}
		return nullptr;
	}

	const FWidgetCaps* FindForWidget(const UWidget* Widget)
	{
		return Widget ? FindForClass(Widget->GetClass()) : nullptr;
	}

	FString StyleKindFor(const UWidget* Widget)
	{
		const FWidgetCaps* Caps = FindForWidget(Widget);
		return Caps ? FString(Caps->StyleKind) : FString();
	}

	bool IsUmgOrCommonUiClass(const UClass* Class)
	{
		if (!Class)
		{
			return false;
		}
		const FString Path = Class->GetPathName();
		return Path.StartsWith(TEXT("/Script/UMG.")) || Path.StartsWith(TEXT("/Script/CommonUI."));
	}

	FString ControlKindFor(const UWidget* Widget)
	{
		if (!Widget)
		{
			return TEXT("other");
		}
		if (const FWidgetCaps* Caps = FindForWidget(Widget))
		{
			return FString(Caps->ControlKind);
		}
		return IsUmgOrCommonUiClass(Widget->GetClass()) ? TEXT("other") : TEXT("custom");
	}

	bool IsInteractive(const UWidget* Widget)
	{
		const FWidgetCaps* Caps = FindForWidget(Widget);
		return Caps && Caps->bInteractive;
	}

	TArray<FString> AllStyleKinds()
	{
		TArray<FString> Result;
		for (const FWidgetCaps& Caps : Impl::CapsTable)
		{
			const FString Kind(Caps.StyleKind);
			if (!Kind.IsEmpty() && !Result.Contains(Kind))
			{
				Result.Add(Kind);
			}
		}
		Result.Sort();
		return Result;
	}

	TArray<FString> AllControlKinds()
	{
		TArray<FString> Result;
		for (const FWidgetCaps& Caps : Impl::CapsTable)
		{
			const FString Kind(Caps.ControlKind);
			if (!Kind.IsEmpty() && !Result.Contains(Kind))
			{
				Result.Add(Kind);
			}
		}
		Result.Sort();
		return Result;
	}

	bool IsExtendedStyleKind(const FString& Kind)
	{
		static const TSet<FString> Extended = {
			TEXT("size_box"),
			TEXT("scale_box"),
			TEXT("safe_zone"),
			TEXT("window_title_bar_area"),
			TEXT("retainer_box"),
			TEXT("invalidation_box"),
			TEXT("circular_throbber"),
			TEXT("menu_anchor"),
			TEXT("common_button"),
			TEXT("common_activatable"),
			TEXT("common_rotator")};
		return Extended.Contains(Kind);
	}

	TArray<FString> SlotKeysFor(const FString& SlotClassName)
	{
		if (SlotClassName == TEXT("CanvasPanelSlot"))
		{
			return {
				TEXT("position"),
				TEXT("size"),
				TEXT("anchors"),
				TEXT("offsets"),
				TEXT("alignment"),
				TEXT("auto_size"),
				TEXT("z_order")};
		}
		if (SlotClassName == TEXT("GridSlot"))
		{
			return {
				TEXT("padding"),
				TEXT("horizontal_alignment"),
				TEXT("vertical_alignment"),
				TEXT("row"),
				TEXT("column"),
				TEXT("row_span"),
				TEXT("column_span"),
				TEXT("layer"),
				TEXT("nudge")};
		}
		if (SlotClassName == TEXT("UniformGridSlot"))
		{
			return {
				TEXT("horizontal_alignment"),
				TEXT("vertical_alignment"),
				TEXT("row"),
				TEXT("column")};
		}
		if (SlotClassName == TEXT("HorizontalBoxSlot") || SlotClassName == TEXT("VerticalBoxSlot"))
		{
			return {
				TEXT("padding"),
				TEXT("horizontal_alignment"),
				TEXT("vertical_alignment"),
				TEXT("size")};
		}
		if (SlotClassName == TEXT("WrapBoxSlot"))
		{
			return {
				TEXT("padding"),
				TEXT("horizontal_alignment"),
				TEXT("vertical_alignment"),
				TEXT("fill_empty_space"),
				TEXT("fill_span_when_less_than")};
		}
		if (SlotClassName == TEXT("SafeZoneSlot"))
		{
			return {
				TEXT("padding"),
				TEXT("horizontal_alignment"),
				TEXT("vertical_alignment"),
				TEXT("title_safe"),
				TEXT("safe_area_scale")};
		}
		return {
			TEXT("padding"),
			TEXT("horizontal_alignment"),
			TEXT("vertical_alignment")};
	}
}
