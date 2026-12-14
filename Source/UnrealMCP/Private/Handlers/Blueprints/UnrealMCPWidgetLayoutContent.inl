// Split from UnrealMCPWidgetLayout.cpp. Method definitions for content styles; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetStyle(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(
			WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code,
			WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind")).ToLower();
	if (Kind.IsEmpty())
	{
		Kind = _WidgetCaps::StyleKindFor(Widget).ToLower();
	}
	if (_WidgetCaps::IsExtendedStyleKind(Kind)
		|| (Params.IsValid() && Params->HasField(TEXT("style_asset"))))
	{
		return HandleExtendedStyle(WidgetBlueprint, Widget, Kind, Params);
	}
	auto NotSupported = [Widget]()
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(
			TEXT("widget_class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		TArray<TSharedPtr<FJsonValue>> AllowedValues;
		for (const FString& AllowedKind : _WidgetCaps::AllStyleKinds())
		{
			AllowedValues.Add(MakeShared<FJsonValueString>(AllowedKind));
		}
		Details->SetArrayField(TEXT("allowed"), AllowedValues);
		Details->SetArrayField(TEXT("allowed_kinds"), AllowedValues);
		return FUnrealMCPResult::Error(
			TEXT("NotSupportedForWidget"),
			FString::Printf(TEXT("kind '%s' cannot be applied to %s"), *Widget->GetName(), *Details->GetStringField(TEXT("widget_class"))),
			Details);
	};

	TArray<FString> Allowed;
	if (Kind == TEXT("image"))
	{
		if (!Cast<UImage>(Widget)) return NotSupported();
		Allowed = {TEXT("texture"), TEXT("material"), TEXT("tint"), TEXT("draw_as"), TEXT("margin"), TEXT("image_size"), TEXT("color_and_opacity"), TEXT("opacity")};
	}
	else if (Kind == TEXT("button"))
	{
		if (!Cast<UButton>(Widget)) return NotSupported();
		Allowed = {TEXT("texture"), TEXT("material"), TEXT("tint"), TEXT("draw_as"), TEXT("margin"), TEXT("image_size"), TEXT("state"), TEXT("color_and_opacity"), TEXT("background_color")};
	}
	else if (Kind == TEXT("text"))
	{
		if (!Cast<UTextBlock>(Widget)) return NotSupported();
		Allowed = {
			TEXT("font"),
			TEXT("typeface"),
			TEXT("font_size"),
			TEXT("color"),
			TEXT("shadow_color"),
			TEXT("shadow_offset"),
			TEXT("justification"),
			TEXT("outline_color"),
			TEXT("outline_size"),
			TEXT("letter_spacing"),
			TEXT("strike_texture"),
			TEXT("strike_color"),
			TEXT("auto_wrap"),
			TEXT("wrap_text_at"),
			TEXT("line_height_percentage"),
			TEXT("min_desired_width"),
			TEXT("text_transform_policy"),
		};
	}
	else if (Kind == TEXT("progress"))
	{
		if (!Cast<UProgressBar>(Widget)) return NotSupported();
		Allowed = {TEXT("fill_color"), TEXT("background_texture"), TEXT("fill_texture"), TEXT("bar_fill_type"), TEXT("border_padding"), TEXT("is_marquee")};
	}
	else if (Kind == TEXT("border"))
	{
		if (!Cast<UBorder>(Widget)) return NotSupported();
		Allowed = {
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("padding"),
			TEXT("horizontal_alignment"),
			TEXT("vertical_alignment")};
	}
	else if (Kind == TEXT("slider"))
	{
		if (!Cast<USlider>(Widget)) return NotSupported();
		Allowed = {TEXT("bar_color"), TEXT("handle_color")};
	}
	else if (Kind == TEXT("editable"))
	{
		if (!Cast<UEditableText>(Widget) && !Cast<UEditableTextBox>(Widget)
			&& !Cast<UMultiLineEditableTextBox>(Widget)
			&& !Cast<UMultiLineEditableText>(Widget))
		{
			return NotSupported();
		}
		Allowed = {
			TEXT("font"),
			TEXT("typeface"),
			TEXT("font_size"),
			TEXT("color_and_opacity"),
			TEXT("justification"),
			TEXT("shadow_color"),
			TEXT("shadow_offset"),
			TEXT("outline_color"),
			TEXT("outline_size"),
			TEXT("strike_texture"),
			TEXT("strike_color"),
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("scroll_box"))
	{
		if (!Cast<UScrollBox>(Widget)) return NotSupported();
		Allowed = {
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("scroll_bar"))
	{
		if (!Cast<UScrollBar>(Widget)) return NotSupported();
		Allowed = {
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("spin_box"))
	{
		if (!Cast<USpinBox>(Widget)) return NotSupported();
		Allowed = {
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("expandable_area"))
	{
		if (!Cast<UExpandableArea>(Widget)) return NotSupported();
		Allowed = {
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size"),
			TEXT("border_color"),
			TEXT("rollout_animation_seconds")};
	}
	else if (Kind == TEXT("rich_text"))
	{
		if (!Cast<URichTextBlock>(Widget)) return NotSupported();
		Allowed = {
			TEXT("font"),
			TEXT("typeface"),
			TEXT("font_size"),
			TEXT("color_and_opacity"),
			TEXT("shadow_color"),
			TEXT("shadow_offset"),
			TEXT("outline_color"),
			TEXT("outline_size"),
			TEXT("strike_texture"),
			TEXT("strike_color"),
			TEXT("justification"),
			TEXT("text_style_set"),
			TEXT("decorator_classes")};
	}
	else if (Kind == TEXT("checkbox"))
	{
		if (!Cast<UCheckBox>(Widget)) return NotSupported();
		Allowed = {
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size"),
			TEXT("state"),
			TEXT("color_and_opacity"),
			TEXT("padding")};
	}
	else if (Kind == TEXT("combobox"))
	{
		if (!Cast<UComboBoxString>(Widget)) return NotSupported();
		Allowed = {
			TEXT("font"),
			TEXT("typeface"),
			TEXT("font_size"),
			TEXT("color_and_opacity"),
			TEXT("content_padding"),
			TEXT("max_list_height"),
			TEXT("has_down_arrow"),
			TEXT("options_add"),
			TEXT("options_remove"),
			TEXT("options_clear"),
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("margin"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("list_view"))
	{
		if (!Cast<UListViewBase>(Widget)) return NotSupported();
		Allowed = {
			TEXT("entry_widget_class"),
			TEXT("num_designer_preview_entries"),
			TEXT("selection_mode"),
			TEXT("orientation"),
			TEXT("entry_spacing"),
			TEXT("entry_height"),
			TEXT("entry_width"),
			TEXT("tile_alignment")};
	}
	else if (Kind == TEXT("input_key_selector"))
	{
		if (!Cast<UInputKeySelector>(Widget)) return NotSupported();
		Allowed = {
			TEXT("key_selection_text"),
			TEXT("no_key_specified_text"),
			TEXT("margin"),
			TEXT("font"),
			TEXT("typeface"),
			TEXT("font_size"),
			TEXT("color_and_opacity"),
			TEXT("shadow_color"),
			TEXT("shadow_offset"),
			TEXT("target"),
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("draw_as"),
			TEXT("image_size")};
	}
	else if (Kind == TEXT("dynamic_entry_box"))
	{
		if (!Cast<UDynamicEntryBox>(Widget)) return NotSupported();
		Allowed = {
			TEXT("entry_widget_class"),
			TEXT("num_designer_preview_entries")};
	}
	else if (Kind == TEXT("background_blur"))
	{
		if (!Cast<UBackgroundBlur>(Widget)) return NotSupported();
		Allowed = {
			TEXT("blur_strength"),
			TEXT("padding"),
			TEXT("horizontal_alignment"),
			TEXT("vertical_alignment"),
			TEXT("apply_alpha_to_blur")};
	}
	else if (Kind == TEXT("throbber"))
	{
		if (!Cast<UThrobber>(Widget)) return NotSupported();
		Allowed = {
			TEXT("number_of_pieces"),
			TEXT("animate_horizontally"),
			TEXT("animate_vertically"),
			TEXT("animate_opacity")};
	}
	else
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("kind"));
		Details->SetStringField(TEXT("unknown"), Kind);
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& AllowedKind : _WidgetCaps::AllStyleKinds())
		{
			Values.Add(MakeShared<FJsonValueString>(AllowedKind));
		}
		Details->SetArrayField(TEXT("allowed"), Values);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("kind '%s' is not a supported style kind"), *Kind),
			Details);
	}

	static const TSet<FString> Common = {TEXT("path"), TEXT("name"), TEXT("kind"), TEXT("compile"), TEXT("save")};
	if (Params.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Params->Values)
		{
			if (Common.Contains(Pair.Key) || Allowed.Contains(Pair.Key))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Pair.Key);
			Details->SetStringField(
				TEXT("widget_class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const FString& Key : Allowed)
			{
				Values.Add(MakeShared<FJsonValueString>(Key));
			}
			Details->SetArrayField(TEXT("allowed"), Values);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("'%s' is not supported by kind=%s"), *Pair.Key, *Kind),
				Details);
		}
	}

	if (Kind == TEXT("background_blur"))
	{
		return HandleBackgroundBlurStyle(WidgetBlueprint, Widget, Kind, Params);
	}

	if (Kind == TEXT("throbber"))
	{
		return HandleThrobberStyle(WidgetBlueprint, Widget, Kind, Params);
	}


	if (Kind == TEXT("dynamic_entry_box"))
	{
		return HandleDynamicEntryBoxStyle(WidgetBlueprint, Widget, Kind, Params);
	}

	if (Kind == TEXT("list_view"))
	{
		auto HasParam = [&Params](const TCHAR* Key)
		{
			return Params.IsValid() && Params->HasField(Key);
		};
		const bool bHasEntryClass = HasParam(TEXT("entry_widget_class"));
		const bool bHasPreviewEntries = HasParam(TEXT("num_designer_preview_entries"));
		const bool bHasSelectionMode = HasParam(TEXT("selection_mode"));
		const bool bHasOrientation = HasParam(TEXT("orientation"));
		const bool bHasEntrySpacing = HasParam(TEXT("entry_spacing"));
		const bool bHasEntryHeight = HasParam(TEXT("entry_height"));
		const bool bHasEntryWidth = HasParam(TEXT("entry_width"));
		const bool bHasTileAlignment = HasParam(TEXT("tile_alignment"));
		if (!(bHasEntryClass || bHasPreviewEntries || bHasSelectionMode || bHasOrientation
			|| bHasEntrySpacing || bHasEntryHeight || bHasEntryWidth || bHasTileAlignment))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("at least one list_view style field is required"));
		}
		UListView* List = Cast<UListView>(Widget);
		UTileView* Tile = Cast<UTileView>(Widget);
		if ((bHasSelectionMode || bHasOrientation || bHasEntrySpacing) && !List)
		{
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(
					TEXT("%s is only supported on ListView, TileView, and TreeView"),
					*Widget->GetName()));
		}
		if ((bHasEntryHeight || bHasEntryWidth || bHasTileAlignment) && !Tile)
		{
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("%s is only supported on TileView"), *Widget->GetName()));
		}
		UClass* EntryClass = nullptr;
		if (bHasEntryClass)
		{
			const FString ClassName =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("entry_widget_class"));
			FString ClassError;
			EntryClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
			if (!EntryClass || !EntryClass->IsChildOf(UUserWidget::StaticClass()))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("entry_widget_class"));
				Details->SetStringField(TEXT("class"), ClassName);
				Details->SetStringField(TEXT("expected"), TEXT("UUserWidget subclass"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					ClassError.IsEmpty()
						? TEXT("entry_widget_class must be a UUserWidget subclass")
						: ClassError,
					Details);
			}
			if (!EntryClass->ImplementsInterface(UUserListEntry::StaticClass()))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("entry_widget_class"));
				Details->SetStringField(TEXT("class"), EntryClass->GetPathName());
				Details->SetStringField(TEXT("required_interface"), TEXT("/Script/UMG.UserListEntry"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("entry_widget_class must implement UserListEntry"),
					Details);
			}
		}
		FUnrealMCPResult FieldError;
		int32 PreviewEntries = 5;
		if (bHasPreviewEntries
			&& !FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("num_designer_preview_entries"), 5, 0, 20, PreviewEntries, FieldError))
		{
			return FieldError;
		}
		uint8 SelectionModeValue = 1;
		if (bHasSelectionMode)
		{
			const FString Mode =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("selection_mode")).ToLower();
			if (Mode == TEXT("none")) SelectionModeValue = 0;
			else if (Mode == TEXT("single")) SelectionModeValue = 1;
			else if (Mode == TEXT("toggle")) SelectionModeValue = 2;
			else if (Mode == TEXT("multi")) SelectionModeValue = 3;
			else
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("selection_mode"));
				Details->SetStringField(TEXT("unknown"), Mode);
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("none")),
					 MakeShared<FJsonValueString>(TEXT("single")),
					 MakeShared<FJsonValueString>(TEXT("toggle")),
					 MakeShared<FJsonValueString>(TEXT("multi"))});
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("selection_mode must be none, single, toggle, or multi"),
					Details);
			}
		}
		uint8 OrientationValue = 1;
		if (bHasOrientation)
		{
			const FString Value =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("orientation")).ToLower();
			if (Value == TEXT("horizontal")) OrientationValue = 0;
			else if (Value == TEXT("vertical")) OrientationValue = 1;
			else
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("orientation"));
				Details->SetStringField(TEXT("unknown"), Value);
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("horizontal")),
					 MakeShared<FJsonValueString>(TEXT("vertical"))});
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("orientation must be horizontal or vertical"),
					Details);
			}
		}
		double EntrySpacingValue = 0.0;
		if (bHasEntrySpacing
			&& !FUnrealMCPUtils::ReadNumberRange(
				Params, TEXT("entry_spacing"), 0.0, 0.0, 1000.0, EntrySpacingValue, FieldError))
		{
			return FieldError;
		}
		double EntryHeightValue = 0.0;
		double EntryWidthValue = 0.0;
		if (bHasEntryHeight
			&& !FUnrealMCPUtils::ReadNumberRange(
				Params, TEXT("entry_height"), 128.0, 1.0, 4096.0, EntryHeightValue, FieldError))
		{
			return FieldError;
		}
		if (bHasEntryWidth
			&& !FUnrealMCPUtils::ReadNumberRange(
				Params, TEXT("entry_width"), 128.0, 1.0, 4096.0, EntryWidthValue, FieldError))
		{
			return FieldError;
		}
		uint8 TileAlignmentValue = 0;
		if (bHasTileAlignment)
		{
			const FString Value =
				FUnrealMCPUtils::GetStringParam(Params, TEXT("tile_alignment")).ToLower();
			if (Value == TEXT("evenly_distributed")) TileAlignmentValue = 0;
			else if (Value == TEXT("evenly_size")) TileAlignmentValue = 1;
			else if (Value == TEXT("evenly_wide")) TileAlignmentValue = 2;
			else if (Value == TEXT("left")) TileAlignmentValue = 3;
			else if (Value == TEXT("right")) TileAlignmentValue = 4;
			else if (Value == TEXT("center")) TileAlignmentValue = 5;
			else if (Value == TEXT("fill")) TileAlignmentValue = 6;
			else
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("tile_alignment"));
				Details->SetStringField(TEXT("unknown"), Value);
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("evenly_distributed")),
					 MakeShared<FJsonValueString>(TEXT("evenly_size")),
					 MakeShared<FJsonValueString>(TEXT("evenly_wide")),
					 MakeShared<FJsonValueString>(TEXT("left")),
					 MakeShared<FJsonValueString>(TEXT("right")),
					 MakeShared<FJsonValueString>(TEXT("center")),
					 MakeShared<FJsonValueString>(TEXT("fill"))});
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("tile_alignment must be evenly_distributed, evenly_size, evenly_wide, left, right, center, or fill"),
					Details);
			}
		}

		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		TSharedPtr<FJsonObject> Payload;
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set List View Style")));
			FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
			FUnrealMCPUtils::PrepareTransactional(Widget);
			TArray<TSharedPtr<FJsonValue>> AppliedValues;
			if (bHasEntryClass)
			{
				if (FClassProperty* Property = FindFProperty<FClassProperty>(
						UListViewBase::StaticClass(), TEXT("EntryWidgetClass")))
				{
					Property->SetPropertyValue_InContainer(Widget, EntryClass);
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("entry_widget_class")));
				}
			}
			if (bHasPreviewEntries)
			{
				if (FIntProperty* Property = FindFProperty<FIntProperty>(
						UListViewBase::StaticClass(), TEXT("NumDesignerPreviewEntries")))
				{
					Property->SetPropertyValue_InContainer(Widget, PreviewEntries);
					AppliedValues.Add(
						MakeShared<FJsonValueString>(TEXT("num_designer_preview_entries")));
				}
			}
			if (bHasSelectionMode)
			{
				FByteProperty* Property =
					FindFProperty<FByteProperty>(UListView::StaticClass(), TEXT("SelectionMode"));
				if (Property)
				{
					Property->SetPropertyValue_InContainer(Widget, SelectionModeValue);
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("selection_mode")));
				}
			}
			if (bHasOrientation)
			{
				FByteProperty* Property =
					FindFProperty<FByteProperty>(UListView::StaticClass(), TEXT("Orientation"));
				if (Property)
				{
					Property->SetPropertyValue_InContainer(Widget, OrientationValue);
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("orientation")));
				}
			}
			if (bHasEntrySpacing)
			{
				if (FFloatProperty* Property = FindFProperty<FFloatProperty>(
						UListView::StaticClass(), TEXT("EntrySpacing")))
				{
					Property->SetPropertyValue_InContainer(Widget, static_cast<float>(EntrySpacingValue));
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("entry_spacing")));
				}
			}
			if (bHasEntryHeight && Tile)
			{
				if (FFloatProperty* Property = FindFProperty<FFloatProperty>(
						UTileView::StaticClass(), TEXT("EntryHeight")))
				{
					Property->SetPropertyValue_InContainer(Tile, static_cast<float>(EntryHeightValue));
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("entry_height")));
				}
			}
			if (bHasEntryWidth && Tile)
			{
				if (FFloatProperty* Property = FindFProperty<FFloatProperty>(
						UTileView::StaticClass(), TEXT("EntryWidth")))
				{
					Property->SetPropertyValue_InContainer(Tile, static_cast<float>(EntryWidthValue));
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("entry_width")));
				}
			}
			if (bHasTileAlignment && Tile)
			{
				if (FByteProperty* Property = FindFProperty<FByteProperty>(
						UTileView::StaticClass(), TEXT("TileAlignment")))
				{
					Property->SetPropertyValue_InContainer(Tile, TileAlignmentValue);
					AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("tile_alignment")));
				}
			}

			TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
			for (const TCHAR* PropertyName : {
					TEXT("EntryWidgetClass"),
					TEXT("NumDesignerPreviewEntries"),
					TEXT("SelectionMode"),
					TEXT("Orientation"),
					TEXT("EntrySpacing"),
					TEXT("EntryHeight"),
					TEXT("EntryWidth"),
					TEXT("TileAlignment")})
			{
				TSharedPtr<FJsonValue> Value;
				FString ReadError;
				if (FUnrealMCPUtils::EditablePropertyToJson(Widget, PropertyName, Value, ReadError)
					&& Value.IsValid())
				{
					Readback->SetField(PropertyName, Value);
				}
			}
			Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
			Payload->SetStringField(TEXT("name"), Widget->GetName());
			Payload->SetStringField(TEXT("kind"), Kind);
			Payload->SetStringField(
				TEXT("widget_class"),
				Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
			Payload->SetArrayField(TEXT("applied"), AppliedValues);
			Payload->SetObjectField(TEXT("readback"), Readback);
		}
		return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	}

	TArray<FString> Applied;
	auto Has = [&Params](const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	};
	auto LoadResource = [&](const TCHAR* Key, UClass* Expected, UObject*& OutObject, FUnrealMCPResult& OutFailure)
	{
		OutFailure = FUnrealMCPResult::Ok();
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, Key);
		FString LoadError;
		UObject* Loaded = FUnrealMCPUtils::LoadAsset(Path, LoadError);
		if (!Loaded)
		{
			OutFailure = FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError);
			return false;
		}
		if (!Loaded->IsA(Expected))
		{
			OutFailure = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be a %s"), Key, *Expected->GetName()));
			return false;
		}
		OutObject = Loaded;
		return true;
	};

	UObject* TextureObject = nullptr;
	UObject* MaterialObject = nullptr;
	if (Has(TEXT("texture")) && Has(TEXT("material")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("texture and material are mutually exclusive"));
	}
	if (Has(TEXT("texture")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("texture"), UTexture2D::StaticClass(), TextureObject, LoadFailure))
		{
			return LoadFailure;
		}
	}
	if (Has(TEXT("material")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("material"), UMaterialInterface::StaticClass(), MaterialObject, LoadFailure))
		{
			return LoadFailure;
		}
	}
	UObject* FontObject = nullptr;
	if (Has(TEXT("font")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("font"), UFont::StaticClass(), FontObject, LoadFailure))
		{
			return LoadFailure;
		}
	}
	FString Typeface;
	bool bHasTypeface = false;
	if (Has(TEXT("typeface")))
	{
		Typeface = FUnrealMCPUtils::GetStringParam(Params, TEXT("typeface"));
		if (Typeface.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("typeface must not be empty"));
		}
		bHasTypeface = true;
	}
	UObject* BackgroundTexture = nullptr;
	if (Has(TEXT("background_texture")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("background_texture"), UTexture2D::StaticClass(), BackgroundTexture, LoadFailure))
		{
			return LoadFailure;
		}
	}
	UObject* FillTexture = nullptr;
	if (Has(TEXT("fill_texture")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("fill_texture"), UTexture2D::StaticClass(), FillTexture, LoadFailure))
		{
			return LoadFailure;
		}
	}
	FString ButtonState;
	if (Has(TEXT("state")))
	{
		ButtonState = FUnrealMCPUtils::GetStringParam(Params, TEXT("state")).ToLower();
		if (Kind == TEXT("checkbox"))
		{
			if (ButtonState != TEXT("all")
				&& ButtonState != TEXT("unchecked")
				&& ButtonState != TEXT("checked")
				&& ButtonState != TEXT("undetermined"))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("state must be all, unchecked, checked, or undetermined for kind=checkbox"));
			}
		}
		else if (ButtonState != TEXT("all")
			&& ButtonState != TEXT("normal")
			&& ButtonState != TEXT("hovered")
			&& ButtonState != TEXT("pressed")
			&& ButtonState != TEXT("disabled"))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("state must be all, normal, hovered, pressed, or disabled"));
		}
	}

	FLinearColor TintColor;
	bool bHasTint = false;
	if (Has(TEXT("tint")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("tint")), TintColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasTint = true;
	}
	ESlateBrushDrawType::Type DrawAs = ESlateBrushDrawType::Image;
	bool bHasDrawAs = false;
	if (Has(TEXT("draw_as")))
	{
		const FString Value = FUnrealMCPUtils::GetStringParam(Params, TEXT("draw_as")).ToLower();
		if (Value == TEXT("image")) DrawAs = ESlateBrushDrawType::Image;
		else if (Value == TEXT("box")) DrawAs = ESlateBrushDrawType::Box;
		else if (Value == TEXT("border")) DrawAs = ESlateBrushDrawType::Border;
		else if (Value == TEXT("none")) DrawAs = ESlateBrushDrawType::NoDrawType;
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("draw_as must be image, box, border, or none"));
		}
		bHasDrawAs = true;
	}
	FMargin BrushMargin;
	bool bHasMargin = false;
	if (Has(TEXT("margin")))
	{
		if (!_WidgetLayoutHandler::ReadMargin(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("margin")),
				FMargin(),
				true,
				BrushMargin,
				Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasMargin = true;
	}
	FVector2D ImageSize;
	bool bHasImageSize = false;
	if (Has(TEXT("image_size")))
	{
		const TSharedPtr<FJsonObject> SizeObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("image_size"));
		double X = 0.0;
		double Y = 0.0;
		if (!_WidgetLayoutHandler::ReadNumber(SizeObject, TEXT("x"), X, Error)
			|| !_WidgetLayoutHandler::ReadNumber(SizeObject, TEXT("y"), Y, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		ImageSize = FVector2D(X, Y);
		bHasImageSize = true;
	}
	FLinearColor FillColor;
	bool bHasFillColor = false;
	if (Has(TEXT("fill_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("fill_color")), FillColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasFillColor = true;
	}
	FLinearColor TextColor;
	bool bHasTextColor = false;
	if (Has(TEXT("color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("color")), TextColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasTextColor = true;
	}
	FLinearColor ShadowColor;
	bool bHasShadowColor = false;
	if (Has(TEXT("shadow_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("shadow_color")), ShadowColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasShadowColor = true;
	}
	FVector2D ShadowOffset;
	bool bHasShadowOffset = false;
	if (Has(TEXT("shadow_offset")))
	{
		const TSharedPtr<FJsonObject> OffsetObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("shadow_offset"));
		double X = 0.0;
		double Y = 0.0;
		if (!_WidgetLayoutHandler::ReadNumber(OffsetObject, TEXT("x"), X, Error)
			|| !_WidgetLayoutHandler::ReadNumber(OffsetObject, TEXT("y"), Y, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		ShadowOffset = FVector2D(X, Y);
		bHasShadowOffset = true;
	}
	int32 FontSize = 0;
	bool bHasFontSize = false;
	if (Has(TEXT("font_size")))
	{
		if (!_WidgetLayoutHandler::ReadInt(Params, TEXT("font_size"), FontSize, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (FontSize < 1 || FontSize > 1000)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("font_size must be from 1 to 1000"));
		}
		bHasFontSize = true;
	}
	int32 OutlineSize = 0;
	bool bHasOutlineSize = false;
	if (Has(TEXT("outline_size")))
	{
		if (!_WidgetLayoutHandler::ReadInt(Params, TEXT("outline_size"), OutlineSize, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (OutlineSize < 0 || OutlineSize > 1000)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("outline_size must be from 0 to 1000"));
		}
		bHasOutlineSize = true;
	}
	FLinearColor OutlineColor;
	bool bHasOutlineColor = false;
	if (Has(TEXT("outline_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("outline_color")), OutlineColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasOutlineColor = true;
	}
	ETextJustify::Type Justification = ETextJustify::Left;
	bool bHasJustification = false;
	if (Has(TEXT("justification")))
	{
		const FString Value = FUnrealMCPUtils::GetStringParam(Params, TEXT("justification")).ToLower();
		if (Value == TEXT("left")) Justification = ETextJustify::Left;
		else if (Value == TEXT("center")) Justification = ETextJustify::Center;
		else if (Value == TEXT("right")) Justification = ETextJustify::Right;
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("justification must be left, center, or right"));
		}
		bHasJustification = true;
	}

	FLinearColor ImageColor;
	bool bHasImageColor = false;
	if (Has(TEXT("color_and_opacity")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("color_and_opacity")), ImageColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasImageColor = true;
	}
	FString StyleTarget;
	if (Has(TEXT("target")))
	{
		StyleTarget = FUnrealMCPUtils::GetStringParam(Params, TEXT("target")).ToLower();
	}
	const bool bHasStyleTarget = !StyleTarget.IsEmpty();
	FLinearColor BorderColor;
	bool bHasBorderColor = false;
	if (Has(TEXT("border_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("border_color")),
				BorderColor,
				Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasBorderColor = true;
	}
	double RolloutSeconds = 0.0;
	bool bHasRolloutSeconds = false;
	if (Has(TEXT("rollout_animation_seconds")))
	{
		if (!_WidgetLayoutHandler::ReadNumber(
				Params, TEXT("rollout_animation_seconds"), RolloutSeconds, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (RolloutSeconds < 0.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("rollout_animation_seconds must be >= 0"));
		}
		bHasRolloutSeconds = true;
	}
	FLinearColor BarColor;
	bool bHasBarColor = false;
	if (Has(TEXT("bar_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("bar_color")), BarColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasBarColor = true;
	}
	FLinearColor HandleColor;
	bool bHasHandleColor = false;
	if (Has(TEXT("handle_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("handle_color")), HandleColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasHandleColor = true;
	}
	FMargin StylePadding;
	bool bHasStylePadding = false;
	if (Has(TEXT("padding")))
	{
		if (!_WidgetLayoutHandler::ReadMargin(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("padding")),
				FMargin(),
				true,
				StylePadding,
				Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasStylePadding = true;
	}
	EHorizontalAlignment StyleHAlign = HAlign_Fill;
	bool bHasStyleHAlign = false;
	if (Has(TEXT("horizontal_alignment")))
	{
		const FString Value =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("horizontal_alignment")).ToLower();
		if (Value == TEXT("fill")) StyleHAlign = HAlign_Fill;
		else if (Value == TEXT("left")) StyleHAlign = HAlign_Left;
		else if (Value == TEXT("center")) StyleHAlign = HAlign_Center;
		else if (Value == TEXT("right")) StyleHAlign = HAlign_Right;
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("horizontal_alignment must be fill, left, center, or right"));
		}
		bHasStyleHAlign = true;
	}
	EVerticalAlignment StyleVAlign = VAlign_Fill;
	bool bHasStyleVAlign = false;
	if (Has(TEXT("vertical_alignment")))
	{
		const FString Value =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("vertical_alignment")).ToLower();
		if (Value == TEXT("fill")) StyleVAlign = VAlign_Fill;
		else if (Value == TEXT("top")) StyleVAlign = VAlign_Top;
		else if (Value == TEXT("center")) StyleVAlign = VAlign_Center;
		else if (Value == TEXT("bottom")) StyleVAlign = VAlign_Bottom;
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("vertical_alignment must be fill, top, center, or bottom"));
		}
		bHasStyleVAlign = true;
	}
	FLinearColor BackgroundColor;
	bool bHasBackgroundColor = false;
	if (Has(TEXT("background_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("background_color")), BackgroundColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasBackgroundColor = true;
	}
	double Opacity = 1.0;
	bool bHasOpacity = false;
	if (Has(TEXT("opacity")))
	{
		Opacity = FUnrealMCPUtils::GetNumberParam(Params, TEXT("opacity"), 1.0);
		if (Opacity < 0.0 || Opacity > 1.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("opacity must be from 0 to 1"));
		}
		bHasOpacity = true;
	}
	int32 LetterSpacing = 0;
	bool bHasLetterSpacing = false;
	if (Has(TEXT("letter_spacing")))
	{
		if (!_WidgetLayoutHandler::ReadInt(Params, TEXT("letter_spacing"), LetterSpacing, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (LetterSpacing < -1000 || LetterSpacing > 10000)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("letter_spacing must be from -1000 to 10000"));
		}
		bHasLetterSpacing = true;
	}
	bool bAutoWrap = false;
	bool bHasAutoWrap = false;
	if (Has(TEXT("auto_wrap")))
	{
		if (!_WidgetLayoutHandler::ReadBool(Params, TEXT("auto_wrap"), bAutoWrap, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasAutoWrap = true;
	}
	double WrapTextAt = 0.0;
	bool bHasWrapTextAt = false;
	if (Has(TEXT("wrap_text_at")))
	{
		if (!_WidgetLayoutHandler::ReadNumber(Params, TEXT("wrap_text_at"), WrapTextAt, Error)
			|| WrapTextAt < 0.0 || WrapTextAt > 1000000.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("wrap_text_at must be a finite number from 0 to 1000000"));
		}
		bHasWrapTextAt = true;
	}
	double LineHeightPercentage = 1.0;
	bool bHasLineHeightPercentage = false;
	if (Has(TEXT("line_height_percentage")))
	{
		if (!_WidgetLayoutHandler::ReadNumber(
				Params, TEXT("line_height_percentage"), LineHeightPercentage, Error)
			|| LineHeightPercentage < 0.0 || LineHeightPercentage > 10.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("line_height_percentage must be a finite number from 0 to 10"));
		}
		bHasLineHeightPercentage = true;
	}
	double MinDesiredWidth = 0.0;
	bool bHasMinDesiredWidth = false;
	if (Has(TEXT("min_desired_width")))
	{
		if (!_WidgetLayoutHandler::ReadNumber(
				Params, TEXT("min_desired_width"), MinDesiredWidth, Error)
			|| MinDesiredWidth < 0.0 || MinDesiredWidth > 1000000.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("min_desired_width must be a finite number from 0 to 1000000"));
		}
		bHasMinDesiredWidth = true;
	}
	int32 TextTransformPolicy = 0;
	bool bHasTextTransformPolicy = false;
	if (Has(TEXT("text_transform_policy")))
	{
		const FString Policy =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("text_transform_policy")).ToLower();
		if (Policy == TEXT("none"))
		{
			TextTransformPolicy = 0;
		}
		else if (Policy == TEXT("lower") || Policy == TEXT("to_lower"))
		{
			TextTransformPolicy = 1;
		}
		else if (Policy == TEXT("upper") || Policy == TEXT("to_upper"))
		{
			TextTransformPolicy = 2;
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("text_transform_policy must be none, lower, or upper"));
		}
		bHasTextTransformPolicy = true;
	}
	UObject* StrikeTexture = nullptr;
	if (Has(TEXT("strike_texture")))
	{
		FUnrealMCPResult LoadFailure;
		if (!LoadResource(TEXT("strike_texture"), UTexture2D::StaticClass(), StrikeTexture, LoadFailure))
		{
			return LoadFailure;
		}
	}
	FLinearColor StrikeColor;
	bool bHasStrikeColor = false;
	if (Has(TEXT("strike_color")))
	{
		if (!_WidgetLayoutHandler::ParseColor(
				FUnrealMCPUtils::GetObjectParam(Params, TEXT("strike_color")), StrikeColor, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasStrikeColor = true;
	}
	EProgressBarFillType::Type BarFillType = EProgressBarFillType::LeftToRight;
	bool bHasBarFillType = false;
	if (Has(TEXT("bar_fill_type")))
	{
		const FString Value = FUnrealMCPUtils::GetStringParam(Params, TEXT("bar_fill_type")).ToLower();
		if (Value == TEXT("left_to_right")) BarFillType = EProgressBarFillType::LeftToRight;
		else if (Value == TEXT("right_to_left")) BarFillType = EProgressBarFillType::RightToLeft;
		else if (Value == TEXT("top_to_bottom")) BarFillType = EProgressBarFillType::TopToBottom;
		else if (Value == TEXT("bottom_to_top")) BarFillType = EProgressBarFillType::BottomToTop;
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("bar_fill_type must be left_to_right, right_to_left, top_to_bottom, or bottom_to_top"));
		}
		bHasBarFillType = true;
	}
	FVector2D BorderPadding = FVector2D::ZeroVector;
	bool bHasBorderPadding = false;
	if (Has(TEXT("border_padding")))
	{
		const TSharedPtr<FJsonObject> PaddingObject =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("border_padding"));
		double X = 0.0;
		double Y = 0.0;
		if (!_WidgetLayoutHandler::ReadNumber(PaddingObject, TEXT("x"), X, Error)
			|| !_WidgetLayoutHandler::ReadNumber(PaddingObject, TEXT("y"), Y, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		BorderPadding = FVector2D(X, Y);
		bHasBorderPadding = true;
	}
	bool bIsMarquee = false;
	bool bHasMarquee = false;
	if (Has(TEXT("is_marquee")))
	{
		if (!_WidgetLayoutHandler::ReadBool(Params, TEXT("is_marquee"), bIsMarquee, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasMarquee = true;
	}

	FString TextStyleSetPath;
	bool bHasTextStyleSet = false;
	if (Has(TEXT("text_style_set")))
	{
		TextStyleSetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("text_style_set"));
		bHasTextStyleSet = true;
	}

	FMargin ComboContentPadding;
	bool bHasComboContentPadding = false;
	if (Has(TEXT("content_padding")))
	{
		const TSharedPtr<FJsonObject> PaddingObject =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("content_padding"));
		double Values[4] = {0.0, 0.0, 0.0, 0.0};
		const TCHAR* Names[4] = {TEXT("left"), TEXT("top"), TEXT("right"), TEXT("bottom")};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (PaddingObject.IsValid() && PaddingObject->HasField(Names[Index])
				&& !_WidgetLayoutHandler::ReadNumber(PaddingObject, Names[Index], Values[Index], Error))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("content_padding fields must be numbers"));
			}
		}
		ComboContentPadding = FMargin(Values[0], Values[1], Values[2], Values[3]);
		bHasComboContentPadding = true;
	}
	double ComboMaxListHeight = 0.0;
	bool bHasComboMaxListHeight = false;
	if (Has(TEXT("max_list_height")))
	{
		if (!_WidgetLayoutHandler::ReadNumber(
				Params, TEXT("max_list_height"), ComboMaxListHeight, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasComboMaxListHeight = true;
	}
	bool ComboHasDownArrow = true;
	bool bHasComboDownArrow = false;
	if (Has(TEXT("has_down_arrow")))
	{
		if (!_WidgetLayoutHandler::ReadBool(Params, TEXT("has_down_arrow"), ComboHasDownArrow, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bHasComboDownArrow = true;
	}
	TArray<FString> ComboOptionsAdd;
	TArray<FString> ComboOptionsRemove;
	bool bComboOptionsClear = false;
	bool bHasComboOptions = Has(TEXT("options_add")) || Has(TEXT("options_remove"))
		|| Has(TEXT("options_clear"));
	if (bHasComboOptions)
	{
		auto ReadOptionList = [&Params](const TCHAR* Key, TArray<FString>& OutOptions) -> FUnrealMCPResult
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Params.IsValid() || !Params->TryGetArrayField(Key, Values) || !Values
				|| Values->Num() == 0)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s must be a non-empty array"), Key));
			}
			if (Values->Num() > 64)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s has more than 64 entries"), Key));
			}
			for (int32 Index = 0; Index < Values->Num(); ++Index)
			{
				FString Option;
				if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetString(Option)
					|| Option.IsEmpty())
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("%s[%d] must be a non-empty string"), Key, Index));
				}
				OutOptions.Add(Option);
			}
			return FUnrealMCPResult::Ok();
		};
		if (Has(TEXT("options_add")))
		{
			const FUnrealMCPResult OptionResult =
				ReadOptionList(TEXT("options_add"), ComboOptionsAdd);
			if (!OptionResult.bOk)
			{
				return OptionResult;
			}
		}
		if (Has(TEXT("options_remove")))
		{
			const FUnrealMCPResult OptionResult =
				ReadOptionList(TEXT("options_remove"), ComboOptionsRemove);
			if (!OptionResult.bOk)
			{
				return OptionResult;
			}
		}
		if (Has(TEXT("options_clear"))
			&& !_WidgetLayoutHandler::ReadBool(Params, TEXT("options_clear"), bComboOptionsClear, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	TArray<UClass*> RichDecoratorClasses;
	bool bHasRichDecoratorClasses = false;
	if (Has(TEXT("decorator_classes")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("decorator_classes"), Values)
			|| !Values)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("decorator_classes must be an array of class paths"));
		}
		if (Values->Num() > 16)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("decorator_classes has more than 16 entries"));
		}
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			FString ClassPath;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetString(ClassPath)
				|| ClassPath.IsEmpty())
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(
						TEXT("decorator_classes[%d] must be a non-empty class path"), Index));
			}
			FString ClassError;
			UClass* DecoratorClass = FUnrealMCPUtils::ResolveClass(ClassPath, ClassError);
			if (!DecoratorClass
				|| !DecoratorClass->IsChildOf(URichTextBlockDecorator::StaticClass()))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("class"), ClassPath);
				Details->SetStringField(TEXT("expected"), TEXT("URichTextBlockDecorator"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("decorator_classes entries must be URichTextBlockDecorator subclasses"),
					Details);
			}
			RichDecoratorClasses.Add(DecoratorClass);
		}
		bHasRichDecoratorClasses = true;
	}

	if (Kind == TEXT("image") && !(TextureObject || MaterialObject || bHasTint || bHasDrawAs || bHasMargin || bHasImageSize || bHasImageColor || bHasOpacity))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one image style field is required"));
	}
	if (Kind == TEXT("button") && !(TextureObject || MaterialObject || bHasTint || bHasDrawAs || bHasMargin || bHasImageSize || bHasImageColor || bHasBackgroundColor))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one button style field is required"));
	}
	if (Kind == TEXT("text")
		&& !(FontObject || bHasTypeface || bHasFontSize || bHasTextColor || bHasShadowColor
			|| bHasShadowOffset || bHasJustification || bHasOutlineColor || bHasOutlineSize
			|| bHasLetterSpacing || StrikeTexture || bHasStrikeColor || bHasAutoWrap
			|| bHasWrapTextAt || bHasLineHeightPercentage || bHasMinDesiredWidth
			|| bHasTextTransformPolicy))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one text style field is required"));
	}
	if (Kind == TEXT("progress")
		&& !(bHasFillColor || BackgroundTexture || FillTexture || bHasBarFillType
			|| bHasBorderPadding || bHasMarquee))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("fill_color, background_texture, or fill_texture is required"));
	}
	if (Kind == TEXT("border")
		&& !(TextureObject || MaterialObject || bHasTint || bHasStylePadding
			|| bHasStyleHAlign || bHasStyleVAlign))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("at least one border style field is required"));
	}
	if (Kind == TEXT("slider") && !(bHasBarColor || bHasHandleColor))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("bar_color or handle_color is required"));
	}
	if (Kind == TEXT("editable")
		&& !(FontObject || bHasTypeface || bHasFontSize || bHasImageColor
			|| bHasJustification || bHasShadowColor || bHasShadowOffset
			|| bHasOutlineColor || bHasOutlineSize || StrikeTexture || bHasStrikeColor
			|| TextureObject || MaterialObject || bHasTint || bHasDrawAs || bHasMargin
			|| bHasImageSize))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("font, typeface, font_size, color_and_opacity, or a brush with target is required"));
	}
	if (Kind == TEXT("rich_text")
		&& !(FontObject || bHasTypeface || bHasFontSize || bHasImageColor
			|| bHasShadowColor || bHasShadowOffset || bHasOutlineColor || bHasOutlineSize
			|| StrikeTexture || bHasStrikeColor || bHasJustification || bHasTextStyleSet
			|| bHasRichDecoratorClasses))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("at least one rich text style field is required"));
	}
	if (Kind == TEXT("checkbox")
		&& !(TextureObject || MaterialObject || bHasTint || bHasDrawAs || bHasMargin
			|| bHasImageSize || !ButtonState.IsEmpty() || bHasImageColor || bHasStylePadding))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("at least one checkbox style field is required"));
	}
	if (Kind == TEXT("combobox")
		&& !(FontObject || bHasTypeface || bHasFontSize || bHasImageColor
			|| bHasComboContentPadding || bHasComboMaxListHeight || bHasComboDownArrow
			|| bHasComboOptions || bHasStyleTarget))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("font, typeface, font_size, color_and_opacity, content_padding, max_list_height, has_down_arrow, options, or target is required"));
	}

	auto TargetError = [&](const FString& Message, const TArray<FString>& Targets)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("target"));
		Details->SetStringField(TEXT("kind"), Kind);
		TArray<TSharedPtr<FJsonValue>> TargetValues;
		for (const FString& Target : Targets)
		{
			TargetValues.Add(MakeShared<FJsonValueString>(Target));
		}
		Details->SetArrayField(TEXT("allowed"), TargetValues);
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Message, Details);
	};
	const bool bHasBrushField = TextureObject || MaterialObject || bHasTint || bHasDrawAs
		|| bHasMargin || bHasImageSize;
	if (_WidgetLayoutHandler::IsExtendedStyleKind(Kind))
	{
		TArray<FString> Targets;
		_WidgetLayoutHandler::StyleTargetsForKind(Kind, Targets);
		if (!bHasStyleTarget && Kind != TEXT("expandable_area")
			&& Kind != TEXT("combobox") && Kind != TEXT("input_key_selector"))
		{
			return TargetError(
				FString::Printf(TEXT("target is required for kind=%s"), *Kind), Targets);
		}
		if (bHasStyleTarget && !Targets.Contains(StyleTarget))
		{
			return TargetError(
				FString::Printf(TEXT("target '%s' is not supported for kind=%s"), *StyleTarget, *Kind),
				Targets);
		}
		if (bHasStyleTarget && !bHasBrushField)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("texture, material, tint, draw_as, margin, or image_size is required with target"));
		}
		if (!bHasStyleTarget && Kind != TEXT("combobox") && Kind != TEXT("input_key_selector")
			&& !(Kind == TEXT("expandable_area") && (bHasBorderColor || bHasRolloutSeconds)))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("at least one brush style field is required"));
		}
	}
	if (Kind == TEXT("editable") && (bHasStyleTarget || bHasBrushField))
	{
		TArray<FString> Targets;
		if (Cast<UEditableText>(Widget))
		{
			Targets = {
				TEXT("selected_background"),
				TEXT("composing_background"),
				TEXT("caret")};
		}
		else
		{
			Targets = {
				TEXT("background_normal"),
				TEXT("background_hovered"),
				TEXT("background_focused"),
				TEXT("background_readonly")};
		}
		if (!bHasStyleTarget)
		{
			return TargetError(TEXT("target is required when brush fields are used for kind=editable"), Targets);
		}
		if (!Targets.Contains(StyleTarget))
		{
			return TargetError(
				FString::Printf(TEXT("target '%s' is not supported for kind=editable"), *StyleTarget),
				Targets);
		}
		if (!bHasBrushField)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("texture, material, tint, draw_as, margin, or image_size is required with target"));
		}
	}

	auto ApplyBrush = [&](FSlateBrush& Brush)
	{
		if (TextureObject)
		{
			Brush.SetResourceObject(TextureObject);
			Applied.Add(TEXT("texture"));
		}
		if (MaterialObject)
		{
			Brush.SetResourceObject(MaterialObject);
			Applied.Add(TEXT("material"));
		}
		if (bHasTint)
		{
			Brush.TintColor = FSlateColor(TintColor);
			Applied.Add(TEXT("tint"));
		}
		if (bHasDrawAs)
		{
			Brush.DrawAs = DrawAs;
			Applied.Add(TEXT("draw_as"));
		}
		if (bHasMargin)
		{
			Brush.Margin = BrushMargin;
			Applied.Add(TEXT("margin"));
		}
		if (bHasImageSize)
		{
			Brush.ImageSize = ImageSize;
			Applied.Add(TEXT("image_size"));
		}
	};

	UDataTable* TextStyleSetAsset = nullptr;
	if (Kind == TEXT("rich_text") && bHasTextStyleSet && !TextStyleSetPath.IsEmpty())
	{
		FString LoadError;
		UObject* Loaded = FUnrealMCPUtils::LoadAsset(TextStyleSetPath, LoadError);
		TextStyleSetAsset = Cast<UDataTable>(Loaded);
		if (!TextStyleSetAsset)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("text_style_set"));
			Details->SetStringField(TEXT("asset"), TextStyleSetPath);
			Details->SetStringField(TEXT("expected"), TEXT("DataTable"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("text_style_set must be a DataTable asset path"),
				Details);
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Style")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		FString StylePropertyName;
		if (Kind == TEXT("image"))
		{
			UImage* Image = CastChecked<UImage>(Widget);
			FSlateBrush Brush = Image->Brush;
			ApplyBrush(Brush);
			Image->SetBrush(Brush);
			if (bHasImageColor)
			{
				Image->SetColorAndOpacity(ImageColor);
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasOpacity)
			{
				Image->SetOpacity(static_cast<float>(Opacity));
				Applied.Add(TEXT("opacity"));
			}
		}
		else if (Kind == TEXT("button"))
		{
			UButton* Button = CastChecked<UButton>(Widget);
			FButtonStyle Style = Button->WidgetStyle;
			auto ApplyState = [&](const TCHAR* StateName, FSlateBrush& Brush)
			{
				if (ButtonState.IsEmpty()
					|| ButtonState == TEXT("all")
					|| ButtonState == StateName)
				{
					ApplyBrush(Brush);
				}
			};
			ApplyState(TEXT("normal"), Style.Normal);
			ApplyState(TEXT("hovered"), Style.Hovered);
			ApplyState(TEXT("pressed"), Style.Pressed);
			ApplyState(TEXT("disabled"), Style.Disabled);
			Button->SetStyle(Style);
			if (bHasImageColor)
			{
				Button->SetColorAndOpacity(ImageColor);
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasBackgroundColor)
			{
				Button->SetBackgroundColor(BackgroundColor);
				Applied.Add(TEXT("background_color"));
			}
		}
		else if (Kind == TEXT("text"))
		{
			UTextBlock* Text = CastChecked<UTextBlock>(Widget);
			FSlateFontInfo Font = Text->Font;
			if (FontObject)
			{
				Font.FontObject = FontObject;
				Applied.Add(TEXT("font"));
			}
			if (bHasTypeface)
			{
				Font.TypefaceFontName = FName(*Typeface);
				Applied.Add(TEXT("typeface"));
			}
			if (bHasFontSize)
			{
				Font.Size = FontSize;
				Applied.Add(TEXT("font_size"));
			}
			if (bHasLetterSpacing)
			{
				Font.LetterSpacing = LetterSpacing;
				Applied.Add(TEXT("letter_spacing"));
			}
			if (bHasOutlineSize)
			{
				Font.OutlineSettings.OutlineSize = OutlineSize;
				Applied.Add(TEXT("outline_size"));
			}
			if (bHasOutlineColor)
			{
				Font.OutlineSettings.OutlineColor = OutlineColor;
				Applied.Add(TEXT("outline_color"));
			}
			if (FontObject || bHasTypeface || bHasFontSize || bHasLetterSpacing
				|| bHasOutlineSize || bHasOutlineColor)
			{
				Text->SetFont(Font);
			}
			if (StrikeTexture || bHasStrikeColor)
			{
				FSlateBrush Strike = Text->StrikeBrush;
				if (StrikeTexture)
				{
					Strike.SetResourceObject(StrikeTexture);
					Applied.Add(TEXT("strike_texture"));
				}
				if (bHasStrikeColor)
				{
					Strike.TintColor = FSlateColor(StrikeColor);
					Applied.Add(TEXT("strike_color"));
				}
				Text->SetStrikeBrush(Strike);
			}
			if (bHasAutoWrap)
			{
				Text->SetAutoWrapText(bAutoWrap);
				Applied.Add(TEXT("auto_wrap"));
			}
			if (bHasWrapTextAt || bHasLineHeightPercentage || bHasMinDesiredWidth
				|| bHasTextTransformPolicy)
			{
				TSharedPtr<FJsonObject> TextValues = MakeShared<FJsonObject>();
				if (bHasWrapTextAt)
				{
					TextValues->SetNumberField(TEXT("wrapTextAt"), WrapTextAt);
				}
				if (bHasLineHeightPercentage)
				{
					TextValues->SetNumberField(TEXT("lineHeightPercentage"), LineHeightPercentage);
				}
				if (bHasMinDesiredWidth)
				{
					Text->SetMinDesiredWidth(static_cast<float>(MinDesiredWidth));
					Applied.Add(TEXT("min_desired_width"));
				}
				if (bHasTextTransformPolicy)
				{
					TextValues->SetNumberField(TEXT("textTransformPolicy"), TextTransformPolicy);
				}
				if (TextValues->Values.Num() > 0)
				{
					TArray<FString> TextApplied;
					if (!FUnrealMCPUtils::PatchEditableObjectProperties(
							Text, TextValues, Error, &TextApplied))
					{
						Transaction.Cancel();
						return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
					}
					if (bHasWrapTextAt)
					{
						Applied.Add(TEXT("wrap_text_at"));
					}
					if (bHasLineHeightPercentage)
					{
						Applied.Add(TEXT("line_height_percentage"));
					}
					if (bHasTextTransformPolicy)
					{
						Applied.Add(TEXT("text_transform_policy"));
					}
				}
			}
			if (bHasTextColor)
			{
				Text->SetColorAndOpacity(FSlateColor(TextColor));
				Applied.Add(TEXT("color"));
			}
			if (bHasShadowColor)
			{
				Text->SetShadowColorAndOpacity(ShadowColor);
				Applied.Add(TEXT("shadow_color"));
			}
			if (bHasShadowOffset)
			{
				Text->SetShadowOffset(ShadowOffset);
				Applied.Add(TEXT("shadow_offset"));
			}
			if (bHasJustification)
			{
				Text->SetJustification(Justification);
				Applied.Add(TEXT("justification"));
			}
		}
		else if (Kind == TEXT("progress"))
		{
			UProgressBar* Progress = CastChecked<UProgressBar>(Widget);
			if (bHasFillColor)
			{
				Progress->SetFillColorAndOpacity(FillColor);
				Applied.Add(TEXT("fill_color"));
			}
			if (bHasBarFillType)
			{
				Progress->BarFillType = BarFillType;
				Applied.Add(TEXT("bar_fill_type"));
			}
			if (bHasBorderPadding)
			{
				Progress->BorderPadding = BorderPadding;
				Applied.Add(TEXT("border_padding"));
			}
			if (bHasMarquee)
			{
				Progress->SetIsMarquee(bIsMarquee);
				Applied.Add(TEXT("is_marquee"));
			}
			if (BackgroundTexture || FillTexture)
			{
				FProgressBarStyle Style = Progress->WidgetStyle;
				if (BackgroundTexture)
				{
					Style.BackgroundImage.SetResourceObject(BackgroundTexture);
					Applied.Add(TEXT("background_texture"));
				}
				if (FillTexture)
				{
					Style.FillImage.SetResourceObject(FillTexture);
					Applied.Add(TEXT("fill_texture"));
				}
				Progress->WidgetStyle = Style;
			}
		}
		else if (Kind == TEXT("border"))
		{
			UBorder* Border = CastChecked<UBorder>(Widget);
			if (TextureObject)
			{
				Border->SetBrushFromTexture(CastChecked<UTexture2D>(TextureObject));
				Applied.Add(TEXT("texture"));
			}
			if (MaterialObject)
			{
				Border->SetBrushFromMaterial(CastChecked<UMaterialInterface>(MaterialObject));
				Applied.Add(TEXT("material"));
			}
			if (bHasTint)
			{
				Border->SetBrushColor(TintColor);
				Applied.Add(TEXT("tint"));
			}
			if (bHasStylePadding)
			{
				Border->SetPadding(StylePadding);
				Applied.Add(TEXT("padding"));
			}
			if (bHasStyleHAlign)
			{
				Border->SetHorizontalAlignment(StyleHAlign);
				Applied.Add(TEXT("horizontal_alignment"));
			}
			if (bHasStyleVAlign)
			{
				Border->SetVerticalAlignment(StyleVAlign);
				Applied.Add(TEXT("vertical_alignment"));
			}
		}
		else if (Kind == TEXT("slider"))
		{
			USlider* Slider = CastChecked<USlider>(Widget);
			if (bHasBarColor)
			{
				Slider->SetSliderBarColor(BarColor);
				Applied.Add(TEXT("bar_color"));
			}
			if (bHasHandleColor)
			{
				Slider->SetSliderHandleColor(HandleColor);
				Applied.Add(TEXT("handle_color"));
			}
		}
		else if (Kind == TEXT("checkbox"))
		{
			UCheckBox* CheckBox = CastChecked<UCheckBox>(Widget);
			FCheckBoxStyle Style = CheckBox->WidgetStyle;
			auto ApplyGroup = [&](
				const TCHAR* GroupName,
				FSlateBrush& Normal,
				FSlateBrush& Hovered,
				FSlateBrush& Pressed)
			{
				if (ButtonState.IsEmpty()
					|| ButtonState == TEXT("all")
					|| ButtonState == GroupName)
				{
					ApplyBrush(Normal);
					ApplyBrush(Hovered);
					ApplyBrush(Pressed);
				}
			};
			ApplyGroup(
				TEXT("unchecked"),
				Style.UncheckedImage,
				Style.UncheckedHoveredImage,
				Style.UncheckedPressedImage);
			ApplyGroup(
				TEXT("checked"),
				Style.CheckedImage,
				Style.CheckedHoveredImage,
				Style.CheckedPressedImage);
			ApplyGroup(
				TEXT("undetermined"),
				Style.UndeterminedImage,
				Style.UndeterminedHoveredImage,
				Style.UndeterminedPressedImage);
			if (bHasImageColor)
			{
				Style.ForegroundColor = FSlateColor(ImageColor);
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasStylePadding)
			{
				Style.Padding = StylePadding;
				Applied.Add(TEXT("padding"));
			}
			CheckBox->WidgetStyle = Style;
		}
		else if (Kind == TEXT("combobox"))
		{
			UComboBoxString* ComboBox = CastChecked<UComboBoxString>(Widget);
			if (bHasStyleTarget)
			{
				if (StyleTarget.StartsWith(TEXT("item_")))
				{
					FTableRowStyle RowStyle = ComboBox->ItemStyle;
					if (StyleTarget == TEXT("item_normal"))
					{
						ApplyBrush(RowStyle.InactiveBrush);
						StylePropertyName = TEXT("ItemStyle.InactiveBrush");
					}
					else if (StyleTarget == TEXT("item_hovered"))
					{
						ApplyBrush(RowStyle.InactiveHoveredBrush);
						StylePropertyName = TEXT("ItemStyle.InactiveHoveredBrush");
					}
					else
					{
						ApplyBrush(RowStyle.ActiveBrush);
						StylePropertyName = TEXT("ItemStyle.ActiveBrush");
					}
					ComboBox->ItemStyle = RowStyle;
				}
				else
				{
					FComboBoxStyle Style = ComboBox->WidgetStyle;
					if (StyleTarget == TEXT("combo_button_normal"))
					{
						ApplyBrush(Style.ComboButtonStyle.ButtonStyle.Normal);
						StylePropertyName = TEXT("WidgetStyle.ComboButtonStyle.ButtonStyle.Normal");
					}
					else if (StyleTarget == TEXT("combo_button_hovered"))
					{
						ApplyBrush(Style.ComboButtonStyle.ButtonStyle.Hovered);
						StylePropertyName = TEXT("WidgetStyle.ComboButtonStyle.ButtonStyle.Hovered");
					}
					else if (StyleTarget == TEXT("combo_button_pressed"))
					{
						ApplyBrush(Style.ComboButtonStyle.ButtonStyle.Pressed);
						StylePropertyName = TEXT("WidgetStyle.ComboButtonStyle.ButtonStyle.Pressed");
					}
					else
					{
						ApplyBrush(Style.ComboButtonStyle.ButtonStyle.Disabled);
						StylePropertyName = TEXT("WidgetStyle.ComboButtonStyle.ButtonStyle.Disabled");
					}
					ComboBox->WidgetStyle = Style;
				}
				Applied.Add(TEXT("target"));
			}
			if (FontObject || bHasTypeface || bHasFontSize)
			{
				FSlateFontInfo Font = ComboBox->Font;
				if (FontObject)
				{
					Font.FontObject = FontObject;
					Applied.Add(TEXT("font"));
				}
				if (bHasTypeface)
				{
					Font.TypefaceFontName = FName(*Typeface);
					Applied.Add(TEXT("typeface"));
				}
				if (bHasFontSize)
				{
					Font.Size = static_cast<uint16>(FontSize);
					Applied.Add(TEXT("font_size"));
				}
				ComboBox->Font = Font;
			}
			if (bHasImageColor)
			{
				ComboBox->ForegroundColor = FSlateColor(ImageColor);
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasComboContentPadding)
			{
				ComboBox->ContentPadding = ComboContentPadding;
				Applied.Add(TEXT("content_padding"));
			}
			if (bHasComboMaxListHeight)
			{
				ComboBox->MaxListHeight = static_cast<float>(ComboMaxListHeight);
				Applied.Add(TEXT("max_list_height"));
			}
			if (bHasComboDownArrow)
			{
				ComboBox->HasDownArrow = ComboHasDownArrow;
				Applied.Add(TEXT("has_down_arrow"));
			}
			if (bHasComboOptions)
			{
				FArrayProperty* OptionsProperty = FindFProperty<FArrayProperty>(
					UComboBoxString::StaticClass(), TEXT("DefaultOptions"));
				FStrProperty* SelectedProperty = FindFProperty<FStrProperty>(
					UComboBoxString::StaticClass(), TEXT("SelectedOption"));
				if (!OptionsProperty || !SelectedProperty)
				{
					return FUnrealMCPResult::Error(
						TEXT("UnsupportedApi"),
						TEXT("ComboBoxString DefaultOptions or SelectedOption is unavailable"));
				}
				FScriptArrayHelper Options(OptionsProperty, OptionsProperty->ContainerPtrToValuePtr<void>(ComboBox));
				FString* Selected = SelectedProperty->GetPropertyValuePtr_InContainer(ComboBox);
				const FString PreviousOption = Selected ? *Selected : FString();
				auto HasOption = [&Options](const FString& Option) -> bool
				{
					for (int32 Index = 0; Index < Options.Num(); ++Index)
					{
						if (*reinterpret_cast<FString*>(Options.GetRawPtr(Index)) == Option)
						{
							return true;
						}
					}
					return false;
				};
				if (bComboOptionsClear)
				{
					Options.EmptyValues();
					Applied.Add(TEXT("options_clear"));
				}
				int32 Removed = 0;
				for (const FString& Option : ComboOptionsRemove)
				{
					for (int32 Index = Options.Num() - 1; Index >= 0; --Index)
					{
						if (*reinterpret_cast<FString*>(Options.GetRawPtr(Index)) == Option)
						{
							Options.RemoveValues(Index, 1);
							++Removed;
						}
					}
				}
				if (Removed > 0)
				{
					Applied.Add(TEXT("options_remove"));
				}
				int32 Added = 0;
				for (const FString& Option : ComboOptionsAdd)
				{
					if (!HasOption(Option))
					{
						const int32 Index = Options.AddValue();
						*reinterpret_cast<FString*>(Options.GetRawPtr(Index)) = Option;
						++Added;
					}
				}
				if (Added > 0)
				{
					Applied.Add(TEXT("options_add"));
				}
				if (Selected && !HasOption(*Selected))
				{
					*Selected = Options.Num() > 0
						? *reinterpret_cast<FString*>(Options.GetRawPtr(0))
						: FString();
				}
				if (Selected && PreviousOption != *Selected)
				{
					Applied.Add(TEXT("selected_option"));
				}
			}
		}
		else if (Kind == TEXT("input_key_selector"))
		{
			UInputKeySelector* Selector = CastChecked<UInputKeySelector>(Widget);
			if (bHasStyleTarget)
			{
				FButtonStyle Style = Selector->WidgetStyle;
				if (StyleTarget == TEXT("button_normal"))
				{
					ApplyBrush(Style.Normal);
					StylePropertyName = TEXT("WidgetStyle.Normal");
				}
				else if (StyleTarget == TEXT("button_hovered"))
				{
					ApplyBrush(Style.Hovered);
					StylePropertyName = TEXT("WidgetStyle.Hovered");
				}
				else if (StyleTarget == TEXT("button_pressed"))
				{
					ApplyBrush(Style.Pressed);
					StylePropertyName = TEXT("WidgetStyle.Pressed");
				}
				else
				{
					ApplyBrush(Style.Disabled);
					StylePropertyName = TEXT("WidgetStyle.Disabled");
				}
				Selector->WidgetStyle = Style;
				Applied.Add(TEXT("target"));
			}
			FTextBlockStyle TextStyle = Selector->TextStyle;
			FSlateFontInfo Font = TextStyle.Font;
			if (FontObject)
			{
				Font.FontObject = FontObject;
				Applied.Add(TEXT("font"));
			}
			if (bHasTypeface)
			{
				Font.TypefaceFontName = FName(*Typeface);
				Applied.Add(TEXT("typeface"));
			}
			if (bHasFontSize)
			{
				Font.Size = static_cast<uint16>(FontSize);
				Applied.Add(TEXT("font_size"));
			}
			TextStyle.Font = Font;
			if (bHasImageColor)
			{
				TextStyle.ColorAndOpacity = FSlateColor(ImageColor);
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasShadowColor)
			{
				TextStyle.ShadowColorAndOpacity = ShadowColor;
				Applied.Add(TEXT("shadow_color"));
			}
			if (bHasShadowOffset)
			{
				TextStyle.ShadowOffset = ShadowOffset;
				Applied.Add(TEXT("shadow_offset"));
			}
			Selector->TextStyle = TextStyle;
		}
		else if (Kind == TEXT("scroll_box"))
		{
			UScrollBox* ScrollBox = CastChecked<UScrollBox>(Widget);
			if (StyleTarget.StartsWith(TEXT("bar_")))
			{
				FScrollBarStyle BarStyle = ScrollBox->WidgetBarStyle;
				FSlateBrush* Brush = nullptr;
				const FString BarTarget = StyleTarget.RightChop(4);
				if (BarTarget == TEXT("horizontal_background"))
				{
					Brush = &BarStyle.HorizontalBackgroundImage;
					StylePropertyName = TEXT("WidgetBarStyle.HorizontalBackgroundImage");
				}
				else if (BarTarget == TEXT("vertical_background"))
				{
					Brush = &BarStyle.VerticalBackgroundImage;
					StylePropertyName = TEXT("WidgetBarStyle.VerticalBackgroundImage");
				}
				else if (BarTarget == TEXT("vertical_top_slot"))
				{
					Brush = &BarStyle.VerticalTopSlotImage;
					StylePropertyName = TEXT("WidgetBarStyle.VerticalTopSlotImage");
				}
				else if (BarTarget == TEXT("horizontal_top_slot"))
				{
					Brush = &BarStyle.HorizontalTopSlotImage;
					StylePropertyName = TEXT("WidgetBarStyle.HorizontalTopSlotImage");
				}
				else if (BarTarget == TEXT("vertical_bottom_slot"))
				{
					Brush = &BarStyle.VerticalBottomSlotImage;
					StylePropertyName = TEXT("WidgetBarStyle.VerticalBottomSlotImage");
				}
				else if (BarTarget == TEXT("horizontal_bottom_slot"))
				{
					Brush = &BarStyle.HorizontalBottomSlotImage;
					StylePropertyName = TEXT("WidgetBarStyle.HorizontalBottomSlotImage");
				}
				else if (BarTarget == TEXT("normal_thumb"))
				{
					Brush = &BarStyle.NormalThumbImage;
					StylePropertyName = TEXT("WidgetBarStyle.NormalThumbImage");
				}
				else if (BarTarget == TEXT("hovered_thumb"))
				{
					Brush = &BarStyle.HoveredThumbImage;
					StylePropertyName = TEXT("WidgetBarStyle.HoveredThumbImage");
				}
				else if (BarTarget == TEXT("dragged_thumb"))
				{
					Brush = &BarStyle.DraggedThumbImage;
					StylePropertyName = TEXT("WidgetBarStyle.DraggedThumbImage");
				}
				if (Brush)
				{
					ApplyBrush(*Brush);
					ScrollBox->WidgetBarStyle = BarStyle;
					Applied.Add(TEXT("target"));
				}
			}
			else
			{
				FScrollBoxStyle Style = ScrollBox->WidgetStyle;
				FSlateBrush* Brush = nullptr;
				if (StyleTarget == TEXT("top_shadow"))
				{
					Brush = &Style.TopShadowBrush;
					StylePropertyName = TEXT("WidgetStyle.TopShadowBrush");
				}
				else if (StyleTarget == TEXT("bottom_shadow"))
				{
					Brush = &Style.BottomShadowBrush;
					StylePropertyName = TEXT("WidgetStyle.BottomShadowBrush");
				}
				else if (StyleTarget == TEXT("left_shadow"))
				{
					Brush = &Style.LeftShadowBrush;
					StylePropertyName = TEXT("WidgetStyle.LeftShadowBrush");
				}
				else if (StyleTarget == TEXT("right_shadow"))
				{
					Brush = &Style.RightShadowBrush;
					StylePropertyName = TEXT("WidgetStyle.RightShadowBrush");
				}
				if (Brush)
				{
					ApplyBrush(*Brush);
					ScrollBox->WidgetStyle = Style;
					Applied.Add(TEXT("target"));
				}
			}
		}
		else if (Kind == TEXT("scroll_bar"))
		{
			UScrollBar* ScrollBar = CastChecked<UScrollBar>(Widget);
			FScrollBarStyle Style = ScrollBar->WidgetStyle;
			FSlateBrush* Brush = nullptr;
			if (StyleTarget == TEXT("horizontal_background"))
			{
				Brush = &Style.HorizontalBackgroundImage;
				StylePropertyName = TEXT("WidgetStyle.HorizontalBackgroundImage");
			}
			else if (StyleTarget == TEXT("vertical_background"))
			{
				Brush = &Style.VerticalBackgroundImage;
				StylePropertyName = TEXT("WidgetStyle.VerticalBackgroundImage");
			}
			else if (StyleTarget == TEXT("vertical_top_slot"))
			{
				Brush = &Style.VerticalTopSlotImage;
				StylePropertyName = TEXT("WidgetStyle.VerticalTopSlotImage");
			}
			else if (StyleTarget == TEXT("horizontal_top_slot"))
			{
				Brush = &Style.HorizontalTopSlotImage;
				StylePropertyName = TEXT("WidgetStyle.HorizontalTopSlotImage");
			}
			else if (StyleTarget == TEXT("vertical_bottom_slot"))
			{
				Brush = &Style.VerticalBottomSlotImage;
				StylePropertyName = TEXT("WidgetStyle.VerticalBottomSlotImage");
			}
			else if (StyleTarget == TEXT("horizontal_bottom_slot"))
			{
				Brush = &Style.HorizontalBottomSlotImage;
				StylePropertyName = TEXT("WidgetStyle.HorizontalBottomSlotImage");
			}
			else if (StyleTarget == TEXT("normal_thumb"))
			{
				Brush = &Style.NormalThumbImage;
				StylePropertyName = TEXT("WidgetStyle.NormalThumbImage");
			}
			else if (StyleTarget == TEXT("hovered_thumb"))
			{
				Brush = &Style.HoveredThumbImage;
				StylePropertyName = TEXT("WidgetStyle.HoveredThumbImage");
			}
			else if (StyleTarget == TEXT("dragged_thumb"))
			{
				Brush = &Style.DraggedThumbImage;
				StylePropertyName = TEXT("WidgetStyle.DraggedThumbImage");
			}
			if (Brush)
			{
				ApplyBrush(*Brush);
				ScrollBar->WidgetStyle = Style;
				Applied.Add(TEXT("target"));
			}
		}
		else if (Kind == TEXT("spin_box"))
		{
			USpinBox* SpinBox = CastChecked<USpinBox>(Widget);
			FSpinBoxStyle Style = SpinBox->WidgetStyle;
			FSlateBrush* Brush = nullptr;
			if (StyleTarget == TEXT("background"))
			{
				Brush = &Style.BackgroundBrush;
				StylePropertyName = TEXT("WidgetStyle.BackgroundBrush");
			}
			else if (StyleTarget == TEXT("hovered_background"))
			{
				Brush = &Style.HoveredBackgroundBrush;
				StylePropertyName = TEXT("WidgetStyle.HoveredBackgroundBrush");
			}
			else if (StyleTarget == TEXT("active_fill"))
			{
				Brush = &Style.ActiveFillBrush;
				StylePropertyName = TEXT("WidgetStyle.ActiveFillBrush");
			}
			else if (StyleTarget == TEXT("inactive_fill"))
			{
				Brush = &Style.InactiveFillBrush;
				StylePropertyName = TEXT("WidgetStyle.InactiveFillBrush");
			}
			else if (StyleTarget == TEXT("arrows"))
			{
				Brush = &Style.ArrowsImage;
				StylePropertyName = TEXT("WidgetStyle.ArrowsImage");
			}
			if (Brush)
			{
				ApplyBrush(*Brush);
				SpinBox->WidgetStyle = Style;
				Applied.Add(TEXT("target"));
			}
		}
		else if (Kind == TEXT("expandable_area"))
		{
			UExpandableArea* Area = CastChecked<UExpandableArea>(Widget);
			if (bHasStyleTarget)
			{
				if (StyleTarget == TEXT("border"))
				{
					FSlateBrush Brush = Area->BorderBrush;
					ApplyBrush(Brush);
					Area->BorderBrush = Brush;
					StylePropertyName = TEXT("BorderBrush");
				}
				else if (StyleTarget == TEXT("collapsed_image"))
				{
					FExpandableAreaStyle Style = Area->Style;
					ApplyBrush(Style.CollapsedImage);
					Area->Style = Style;
					StylePropertyName = TEXT("Style.CollapsedImage");
				}
				else if (StyleTarget == TEXT("expanded_image"))
				{
					FExpandableAreaStyle Style = Area->Style;
					ApplyBrush(Style.ExpandedImage);
					Area->Style = Style;
					StylePropertyName = TEXT("Style.ExpandedImage");
				}
				Applied.Add(TEXT("target"));
			}
			if (bHasBorderColor)
			{
				Area->BorderColor = FSlateColor(BorderColor);
				Applied.Add(TEXT("border_color"));
			}
			if (bHasRolloutSeconds)
			{
				FExpandableAreaStyle Style = Area->Style;
				Style.RolloutAnimationSeconds = static_cast<float>(RolloutSeconds);
				Area->Style = Style;
				Applied.Add(TEXT("rollout_animation_seconds"));
			}
		}
		else if (Kind == TEXT("editable"))
		{
			UEditableText* Editable = Cast<UEditableText>(Widget);
			UEditableTextBox* EditableBox = Editable ? nullptr : Cast<UEditableTextBox>(Widget);
			UMultiLineEditableTextBox* MultiLine = (Editable || EditableBox)
				? nullptr
				: Cast<UMultiLineEditableTextBox>(Widget);
			UMultiLineEditableText* MultiLineText = (Editable || EditableBox || MultiLine)
				? nullptr
				: Cast<UMultiLineEditableText>(Widget);
			if (MultiLineText && bHasStyleTarget)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("target"));
				Details->SetStringField(
					TEXT("widget_class"),
					Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("font")),
					 MakeShared<FJsonValueString>(TEXT("typeface")),
					 MakeShared<FJsonValueString>(TEXT("font_size")),
					 MakeShared<FJsonValueString>(TEXT("color_and_opacity"))});
				return FUnrealMCPResult::Error(
					TEXT("NotSupportedForWidget"),
					TEXT("target is not supported for MultiLineEditableText"),
					Details);
			}
			if (bHasStyleTarget)
			{
				if (Editable)
				{
					FEditableTextStyle Style = Editable->WidgetStyle;
					if (StyleTarget == TEXT("selected_background"))
					{
						ApplyBrush(Style.BackgroundImageSelected);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageSelected");
					}
					else if (StyleTarget == TEXT("composing_background"))
					{
						ApplyBrush(Style.BackgroundImageComposing);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageComposing");
					}
					else
					{
						ApplyBrush(Style.CaretImage);
						StylePropertyName = TEXT("WidgetStyle.CaretImage");
					}
					Editable->WidgetStyle = Style;
				}
				else
				{
					FEditableTextBoxStyle Style = EditableBox
						? EditableBox->WidgetStyle
						: MultiLine->WidgetStyle;
					if (StyleTarget == TEXT("background_normal"))
					{
						ApplyBrush(Style.BackgroundImageNormal);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageNormal");
					}
					else if (StyleTarget == TEXT("background_hovered"))
					{
						ApplyBrush(Style.BackgroundImageHovered);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageHovered");
					}
					else if (StyleTarget == TEXT("background_focused"))
					{
						ApplyBrush(Style.BackgroundImageFocused);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageFocused");
					}
					else
					{
						ApplyBrush(Style.BackgroundImageReadOnly);
						StylePropertyName = TEXT("WidgetStyle.BackgroundImageReadOnly");
					}
					if (EditableBox)
					{
						EditableBox->WidgetStyle = Style;
					}
					else
					{
						MultiLine->WidgetStyle = Style;
					}
				}
				Applied.Add(TEXT("target"));
			}
			FSlateFontInfo Font = Editable
				? Editable->WidgetStyle.Font
				: (EditableBox
					? EditableBox->WidgetStyle.Font
					: (MultiLine ? MultiLine->WidgetStyle.Font : MultiLineText->WidgetStyle.Font));
			if (FontObject)
			{
				Font.FontObject = FontObject;
				Applied.Add(TEXT("font"));
			}
			if (bHasTypeface)
			{
				Font.TypefaceFontName = FName(*Typeface);
				Applied.Add(TEXT("typeface"));
			}
			if (bHasFontSize)
			{
				Font.Size = static_cast<uint16>(FontSize);
				Applied.Add(TEXT("font_size"));
			}
			if (FontObject || bHasTypeface || bHasFontSize)
			{
				if (Editable)
				{
					FEditableTextStyle Style = Editable->WidgetStyle;
					Style.Font = Font;
					Editable->WidgetStyle = Style;
				}
				else if (EditableBox)
				{
					FEditableTextBoxStyle Style = EditableBox->WidgetStyle;
					Style.Font = Font;
					EditableBox->WidgetStyle = Style;
				}
				else if (MultiLine)
				{
					FEditableTextBoxStyle Style = MultiLine->WidgetStyle;
					Style.Font = Font;
					MultiLine->WidgetStyle = Style;
				}
				else
				{
					FTextBlockStyle Style = MultiLineText->WidgetStyle;
					Style.Font = Font;
					MultiLineText->WidgetStyle = Style;
				}
			}
			if (bHasImageColor)
			{
				if (Editable)
				{
					FEditableTextStyle Style = Editable->WidgetStyle;
					Style.ColorAndOpacity = FSlateColor(ImageColor);
					Editable->WidgetStyle = Style;
				}
				else if (EditableBox)
				{
					FEditableTextBoxStyle Style = EditableBox->WidgetStyle;
					Style.ForegroundColor = FSlateColor(ImageColor);
					EditableBox->WidgetStyle = Style;
				}
				else if (MultiLine)
				{
					FEditableTextBoxStyle Style = MultiLine->WidgetStyle;
					Style.ForegroundColor = FSlateColor(ImageColor);
					MultiLine->WidgetStyle = Style;
				}
				else
				{
					FTextBlockStyle Style = MultiLineText->WidgetStyle;
					Style.ColorAndOpacity = FSlateColor(ImageColor);
					MultiLineText->WidgetStyle = Style;
				}
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasJustification)
			{
				if (Editable)
				{
					Editable->SetJustification(Justification);
				}
				else if (EditableBox)
				{
					EditableBox->SetJustification(Justification);
				}
				else if (MultiLine)
				{
					MultiLine->SetJustification(Justification);
				}
				else
				{
					MultiLineText->SetJustification(Justification);
				}
				Applied.Add(TEXT("justification"));
			}
			if (MultiLine || MultiLineText)
			{
				FTextBlockStyle TextStyle = MultiLineText
					? MultiLineText->WidgetStyle
					: MultiLine->TextStyle;
				if (bHasShadowColor)
				{
					TextStyle.ShadowColorAndOpacity = ShadowColor;
					Applied.Add(TEXT("shadow_color"));
				}
				if (bHasShadowOffset)
				{
					TextStyle.ShadowOffset = ShadowOffset;
					Applied.Add(TEXT("shadow_offset"));
				}
				if (bHasOutlineSize)
				{
					TextStyle.Font.OutlineSettings.OutlineSize = OutlineSize;
					Applied.Add(TEXT("outline_size"));
				}
				if (bHasOutlineColor)
				{
					TextStyle.Font.OutlineSettings.OutlineColor = OutlineColor;
					Applied.Add(TEXT("outline_color"));
				}
				if (StrikeTexture || bHasStrikeColor)
				{
					FSlateBrush StrikeBrush;
					if (StrikeTexture)
					{
						StrikeBrush.SetResourceObject(StrikeTexture);
						Applied.Add(TEXT("strike_texture"));
					}
					if (bHasStrikeColor)
					{
						StrikeBrush.TintColor = FSlateColor(StrikeColor);
						Applied.Add(TEXT("strike_color"));
					}
					TextStyle.StrikeBrush = StrikeBrush;
					Applied.Add(TEXT("strike_brush"));
				}
				if (MultiLineText)
				{
					MultiLineText->SetWidgetStyle(TextStyle);
				}
				else
				{
					MultiLine->SetTextStyle(TextStyle);
				}
			}
			else if (bHasShadowColor || bHasShadowOffset || bHasOutlineSize
				|| bHasOutlineColor || StrikeTexture || bHasStrikeColor)
			{
				return FUnrealMCPResult::Error(
					TEXT("NotSupportedForWidget"),
					TEXT("shadow, outline, and strike styles require MultiLineEditableText or MultiLineEditableTextBox"));
			}
		}
		else if (Kind == TEXT("rich_text"))
		{
			URichTextBlock* RichText = CastChecked<URichTextBlock>(Widget);
			if (bHasTextStyleSet)
			{
				RichText->SetTextStyleSet(TextStyleSetAsset);
				Applied.Add(TEXT("text_style_set"));
			}
			FTextBlockStyle DefaultStyle = RichText->GetCurrentDefaultTextStyle();
			FSlateFontInfo Font = DefaultStyle.Font;
			if (FontObject)
			{
				Font.FontObject = FontObject;
				Applied.Add(TEXT("font"));
			}
			if (bHasTypeface)
			{
				Font.TypefaceFontName = FName(*Typeface);
				Applied.Add(TEXT("typeface"));
			}
			if (bHasFontSize)
			{
				Font.Size = static_cast<uint16>(FontSize);
				Applied.Add(TEXT("font_size"));
			}
			if (bHasOutlineSize)
			{
				Font.OutlineSettings.OutlineSize = OutlineSize;
				Applied.Add(TEXT("outline_size"));
			}
			if (bHasOutlineColor)
			{
				Font.OutlineSettings.OutlineColor = OutlineColor;
				Applied.Add(TEXT("outline_color"));
			}
			if (FontObject || bHasTypeface || bHasFontSize || bHasOutlineSize || bHasOutlineColor)
			{
				DefaultStyle.Font = Font;
				RichText->SetDefaultTextStyle(DefaultStyle);
			}
			if (bHasImageColor)
			{
				RichText->SetDefaultColorAndOpacity(FSlateColor(ImageColor));
				Applied.Add(TEXT("color_and_opacity"));
			}
			if (bHasShadowColor)
			{
				RichText->SetDefaultShadowColorAndOpacity(ShadowColor);
				Applied.Add(TEXT("shadow_color"));
			}
			if (bHasShadowOffset)
			{
				RichText->SetDefaultShadowOffset(ShadowOffset);
				Applied.Add(TEXT("shadow_offset"));
			}
			if (StrikeTexture || bHasStrikeColor)
			{
				FSlateBrush StrikeBrush;
				if (StrikeTexture)
				{
					StrikeBrush.SetResourceObject(StrikeTexture);
					Applied.Add(TEXT("strike_texture"));
				}
				if (bHasStrikeColor)
				{
					StrikeBrush.TintColor = FSlateColor(StrikeColor);
					Applied.Add(TEXT("strike_color"));
				}
				RichText->SetDefaultStrikeBrush(StrikeBrush);
				Applied.Add(TEXT("strike_brush"));
			}
			if (bHasJustification)
			{
				RichText->SetJustification(Justification);
				Applied.Add(TEXT("justification"));
			}
			if (bHasRichDecoratorClasses)
			{
				FArrayProperty* DecoratorProperty = FindFProperty<FArrayProperty>(
					URichTextBlock::StaticClass(), TEXT("DecoratorClasses"));
				FClassProperty* InnerClass = DecoratorProperty
					? CastField<FClassProperty>(DecoratorProperty->Inner)
					: nullptr;
				if (!DecoratorProperty || !InnerClass)
				{
					return FUnrealMCPResult::Error(
						TEXT("UnsupportedApi"),
						TEXT("RichTextBlock DecoratorClasses is unavailable"));
				}
				FScriptArrayHelper Decorators(
					DecoratorProperty, DecoratorProperty->ContainerPtrToValuePtr<void>(RichText));
				Decorators.EmptyValues();
				for (UClass* DecoratorClass : RichDecoratorClasses)
				{
					const int32 Index = Decorators.AddValue();
					InnerClass->SetObjectPropertyValue(
						Decorators.GetRawPtr(Index), DecoratorClass);
				}
				Applied.Add(TEXT("decorator_classes"));
			}
		}

		if (Kind == TEXT("button"))
		{
			// ApplyBrush adds each field once per state; keep the payload key list unique.
			TSet<FString> Unique;
			TArray<FString> Deduped;
			for (const FString& Key : Applied)
			{
				if (!Unique.Contains(Key))
				{
					Unique.Add(Key);
					Deduped.Add(Key);
				}
			}
			Applied = Deduped;
		}

		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("name"), Widget->GetName());
		Payload->SetStringField(TEXT("kind"), Kind);
		Payload->SetStringField(
			TEXT("widget_class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		if (bHasStyleTarget)
		{
			Payload->SetStringField(TEXT("target"), StyleTarget);
			Payload->SetStringField(TEXT("style_property"), StylePropertyName);
		}
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		for (const FString& Key : Applied)
		{
			AppliedValues.Add(MakeShared<FJsonValueString>(Key));
		}
		Payload->SetArrayField(TEXT("applied"), AppliedValues);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}
