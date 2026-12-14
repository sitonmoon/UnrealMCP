// Split from UnrealMCPPieHandlerRuntime.cpp. HandleSetWidget definition; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPPieHandler::HandleSetWidget(const TSharedPtr<FJsonObject>& Params) const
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
	UUserWidget* Root = nullptr;
	FUnrealMCPResult FindError;
	if (!_PieHandler::FindPlayWidget(World, Name, Root, FindError))
	{
		return FindError;
	}

	const FString Requested = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	UWidget* Target = _PieHandler::FindDescendantWidget(Root, Requested, FindError);
	if (!Target)
	{
		return FindError;
	}

	const bool bHasText = Params.IsValid() && Params->HasField(TEXT("text"));
	const bool bHasChecked = Params.IsValid() && Params->HasField(TEXT("checked"));
	const bool bHasValue = Params.IsValid() && Params->HasField(TEXT("value"));
	const bool bHasPercent = Params.IsValid() && Params->HasField(TEXT("percent"));
	const bool bHasSelected = Params.IsValid() && Params->HasField(TEXT("selected_index"));
	const bool bHasActiveIndex = Params.IsValid() && Params->HasField(TEXT("active_index"));
	const bool bHasVisibility = Params.IsValid() && Params->HasField(TEXT("visibility"));
	const bool bHasEnabled = Params.IsValid() && Params->HasField(TEXT("is_enabled"));
	const bool bHasFocus = Params.IsValid() && Params->HasField(TEXT("focus"));
	const bool bHasSelectedOption = Params.IsValid() && Params->HasField(TEXT("selected_option"));
	const bool bHasScrollOffset = Params.IsValid() && Params->HasField(TEXT("scroll_offset"));
	const bool bHasScrollIntoView = Params.IsValid() && Params->HasField(TEXT("scroll_into_view"));
	const bool bHasScrollIndex = Params.IsValid() && Params->HasField(TEXT("scroll_index"));
	const bool bHasRenderOpacity = Params.IsValid() && Params->HasField(TEXT("render_opacity"));
	const bool bHasRenderScale = Params.IsValid() && Params->HasField(TEXT("render_scale"));
	const bool bHasRenderAngle = Params.IsValid() && Params->HasField(TEXT("render_angle"));
	const bool bHasRenderPivot = Params.IsValid() && Params->HasField(TEXT("render_pivot"));
	const bool bHasColorAndOpacity = Params.IsValid() && Params->HasField(TEXT("color_and_opacity"));
	const bool bHasImageTexture = Params.IsValid() && Params->HasField(TEXT("image_texture"));
	const bool bHasImageMaterial = Params.IsValid() && Params->HasField(TEXT("image_material"));
	const bool bHasTextCommit = Params.IsValid() && Params->HasField(TEXT("text_commit"));
	const bool bHasValueCommit = Params.IsValid() && Params->HasField(TEXT("value_commit"));
	const bool bHasDelta = Params.IsValid() && Params->HasField(TEXT("delta"));
	const bool bHasIsExpanded = Params.IsValid() && Params->HasField(TEXT("is_expanded"));
	const bool bHasBlurStrength = Params.IsValid() && Params->HasField(TEXT("blur_strength"));
	const bool bHasIsOpen = Params.IsValid() && Params->HasField(TEXT("is_open"));
	const bool bHasTextStyleSet = Params.IsValid() && Params->HasField(TEXT("text_style_set"));
	const bool bHasTreeExpand = Params.IsValid() && Params->HasField(TEXT("tree_expand"));
	const bool bHasExpandAll = Params.IsValid() && Params->HasField(TEXT("expand_all"));
	const bool bHasCollapseAll = Params.IsValid() && Params->HasField(TEXT("collapse_all"));
	const bool bHasCreateEntries = Params.IsValid() && Params->HasField(TEXT("create_entries"));
	const bool bHasResetEntries = Params.IsValid() && Params->HasField(TEXT("reset_entries"));
	const bool bHasSlot = Params.IsValid() && Params->HasField(TEXT("slot"));
	const bool bHasCommonUi = Params.IsValid() && Params->HasField(TEXT("common_ui"));
	const bool bHasLayout = Params.IsValid() && Params->HasField(TEXT("layout"));
	const bool bHasSpinMin = Params.IsValid() && Params->HasField(TEXT("spin_min"));
	const bool bHasSpinMax = Params.IsValid() && Params->HasField(TEXT("spin_max"));
	const bool bHasScrollTo = Params.IsValid() && Params->HasField(TEXT("scroll_to"));
	const bool bHasActiveWidget = Params.IsValid() && Params->HasField(TEXT("active_widget"));
	const bool bHasBorder = Params.IsValid() && Params->HasField(TEXT("border"));
	const bool bHasInputKey = Params.IsValid() && Params->HasField(TEXT("input_key"));
	const bool bHasOptionsAdd = Params.IsValid() && Params->HasField(TEXT("options_add"));
	const bool bHasOptionsRemove = Params.IsValid() && Params->HasField(TEXT("options_remove"));
	const bool bHasOptionsClear = Params.IsValid() && Params->HasField(TEXT("options_clear"));
	const bool bHasStyle = Params.IsValid() && Params->HasField(TEXT("style"));
	const bool bHasMaterialParameters = Params.IsValid() && Params->HasField(TEXT("material_parameters"));
	const bool bHasMaterialTarget = Params.IsValid() && Params->HasField(TEXT("material_target"));
	const TSharedPtr<FJsonObject> Properties = FUnrealMCPUtils::GetObjectParam(Params, TEXT("properties"));
	if (!bHasText && !bHasChecked && !bHasValue && !bHasPercent && !bHasSelected
		&& !bHasActiveIndex && !bHasVisibility && !bHasEnabled && !bHasFocus
		&& !bHasSelectedOption && !bHasScrollOffset && !bHasScrollIntoView
		&& !bHasScrollIndex && !bHasRenderOpacity && !bHasRenderScale
		&& !bHasRenderAngle && !bHasRenderPivot && !bHasColorAndOpacity && !bHasImageTexture
		&& !bHasImageMaterial && !bHasTextCommit && !bHasValueCommit && !bHasDelta
		&& !bHasIsExpanded && !bHasBlurStrength && !bHasIsOpen && !bHasTextStyleSet
		&& !bHasTreeExpand && !bHasExpandAll && !bHasCollapseAll && !bHasCreateEntries
		&& !bHasResetEntries && !bHasSlot && !bHasCommonUi && !bHasLayout && !bHasSpinMin
		&& !bHasSpinMax && !bHasScrollTo && !bHasActiveWidget && !bHasBorder && !bHasInputKey
		&& !bHasOptionsAdd && !bHasOptionsRemove && !bHasOptionsClear && !bHasStyle
		&& !bHasMaterialParameters && !bHasMaterialTarget && !Properties.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Provide text, checked, value, percent, selected_index, active_index, visibility, is_enabled, focus, selected_option, scroll_offset, scroll_into_view, scroll_index, render_opacity, render_scale, render_angle, render_pivot, color_and_opacity, image_texture, image_material, text_commit, value_commit, delta, is_expanded, blur_strength, is_open, text_style_set, tree_expand, expand_all, collapse_all, create_entries, reset_entries, slot, common_ui, layout, spin_min, spin_max, scroll_to, active_widget, border, input_key, options_add, options_remove, options_clear, style, material_parameters, material_target, or properties"));
	}
	if (bHasMaterialTarget && !bHasMaterialParameters)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("material_target requires material_parameters"));
	}
	if (bHasScrollIntoView && bHasScrollIndex)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("scroll_into_view and scroll_index are mutually exclusive"));
	}

	const TArray<const TCHAR*> CommonFields = {
		TEXT("visibility"),
		TEXT("is_enabled"),
		TEXT("render_opacity"),
		TEXT("render_scale"),
		TEXT("render_angle"),
		TEXT("render_pivot"),
		TEXT("properties")};

	auto NotSupported = [Target](const TCHAR* Field, const TArray<const TCHAR*>& Allowed)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Field);
		Details->SetStringField(
			TEXT("widget_class"), Target->GetClass() ? Target->GetClass()->GetName() : FString());
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const TCHAR* Entry : Allowed)
		{
			Values.Add(MakeShared<FJsonValueString>(Entry));
		}
		Details->SetArrayField(TEXT("allowed"), Values);
		return FUnrealMCPResult::Error(
			TEXT("NotSupportedForWidget"),
			FString::Printf(TEXT("'%s' is not supported by %s"), Field, *Details->GetStringField(TEXT("widget_class"))),
			Details);
	};

	const bool bBroadcast = FUnrealMCPUtils::GetBoolParam(Params, TEXT("broadcast"), true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetObjectField(TEXT("widget"), [&]()
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Target->GetName());
		Json->SetStringField(
			TEXT("class"), Target->GetClass() ? Target->GetClass()->GetName() : FString());
		Json->SetStringField(TEXT("path"), _PieHandler::WidgetPath(Target));
		return Json;
	}());
	TArray<TSharedPtr<FJsonValue>> Applied;
	TArray<TSharedPtr<FJsonValue>> Broadcasted;
	TArray<TSharedPtr<FJsonValue>> Clamped;

	if (bHasText)
	{
		FString Text;
		if (!Params->TryGetStringField(TEXT("text"), Text))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text must be a string"));
		}
		if (UTextBlock* TextBlock = Cast<UTextBlock>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), TextBlock->GetText().ToString());
			TextBlock->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), TextBlock->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else if (URichTextBlock* RichText = Cast<URichTextBlock>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), RichText->GetText().ToString());
			RichText->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), RichText->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else if (UEditableText* EditableText = Cast<UEditableText>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), EditableText->GetText().ToString());
			EditableText->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), EditableText->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else if (UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), EditableBox->GetText().ToString());
			EditableBox->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), EditableBox->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else if (UMultiLineEditableTextBox* MultiLine = Cast<UMultiLineEditableTextBox>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), MultiLine->GetText().ToString());
			MultiLine->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), MultiLine->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else if (UMultiLineEditableText* MultiLineText = Cast<UMultiLineEditableText>(Target))
		{
			Payload->SetStringField(TEXT("text_before"), MultiLineText->GetText().ToString());
			MultiLineText->SetText(FText::FromString(Text));
			Payload->SetStringField(TEXT("text_after"), MultiLineText->GetText().ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text")));
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("NotTextWidget"),
				FString::Printf(TEXT("'%s' is not a TextBlock, RichTextBlock, EditableText, EditableTextBox, MultiLineEditableTextBox, or MultiLineEditableText"), *Target->GetName()),
				[&]()
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(
						TEXT("widget_class"), Target->GetClass() ? Target->GetClass()->GetName() : FString());
					Details->SetArrayField(
						TEXT("allowed"),
						{MakeShared<FJsonValueString>(TEXT("TextBlock")),
						 MakeShared<FJsonValueString>(TEXT("RichTextBlock")),
						 MakeShared<FJsonValueString>(TEXT("EditableText")),
						 MakeShared<FJsonValueString>(TEXT("EditableTextBox")),
						 MakeShared<FJsonValueString>(TEXT("MultiLineEditableTextBox")),
						 MakeShared<FJsonValueString>(TEXT("MultiLineEditableText"))});
					return Details;
				}());
		}
	}

	if (bHasChecked)
	{
		UCheckBox* CheckBox = Cast<UCheckBox>(Target);
		if (!CheckBox)
		{
			return NotSupported(TEXT("checked"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		bool bChecked = false;
		if (!Params->TryGetBoolField(TEXT("checked"), bChecked))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("checked must be a bool"));
		}
		Payload->SetBoolField(TEXT("checked_before"), CheckBox->IsChecked());
		CheckBox->SetIsChecked(bChecked);
		Payload->SetBoolField(TEXT("checked_after"), CheckBox->IsChecked());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("checked")));
		if (bBroadcast)
		{
			CheckBox->OnCheckStateChanged.Broadcast(bChecked);
			Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("checked")));
		}
	}

	if (bHasValue)
	{
		const float RequestedValue =
			static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("value"), 0.0));
		if (USlider* Slider = Cast<USlider>(Target))
		{
			const float ClampedValue = FMath::Clamp(RequestedValue, Slider->MinValue, Slider->MaxValue);
			Payload->SetNumberField(TEXT("value_before"), Slider->GetValue());
			Slider->SetValue(ClampedValue);
			Payload->SetNumberField(TEXT("value_after"), Slider->GetValue());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("value")));
			if (!FMath::IsNearlyEqual(RequestedValue, ClampedValue))
			{
				Clamped.Add(MakeShared<FJsonValueString>(TEXT("value")));
			}
			if (bBroadcast)
			{
				Slider->OnValueChanged.Broadcast(ClampedValue);
				Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("value")));
			}
		}
		else if (USpinBox* SpinBox = Cast<USpinBox>(Target))
		{
			const float ClampedValue = FMath::Clamp(
				RequestedValue, SpinBox->GetMinValue(), SpinBox->GetMaxValue());
			Payload->SetNumberField(TEXT("value_before"), SpinBox->GetValue());
			SpinBox->SetValue(ClampedValue);
			Payload->SetNumberField(TEXT("value_after"), SpinBox->GetValue());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("value")));
			if (!FMath::IsNearlyEqual(RequestedValue, ClampedValue))
			{
				Clamped.Add(MakeShared<FJsonValueString>(TEXT("value")));
			}
			if (bBroadcast)
			{
				SpinBox->OnValueChanged.Broadcast(ClampedValue);
				Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("value")));
			}
		}
		else
		{
			return NotSupported(TEXT("value"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
	}

	if (bHasPercent)
	{
		UProgressBar* Progress = Cast<UProgressBar>(Target);
		if (!Progress)
		{
			return NotSupported(TEXT("percent"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		const float RequestedPercent = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("percent"), 0.0));
		const float ClampedPercent = FMath::Clamp(RequestedPercent, 0.0f, 1.0f);
		Payload->SetNumberField(TEXT("percent_before"), Progress->Percent);
		Progress->SetPercent(ClampedPercent);
		Payload->SetNumberField(TEXT("percent_after"), Progress->Percent);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("percent")));
		if (!FMath::IsNearlyEqual(RequestedPercent, ClampedPercent))
		{
			Clamped.Add(MakeShared<FJsonValueString>(TEXT("percent")));
		}
	}

	if (bHasSelected)
	{
		UListView* List = Cast<UListView>(Target);
		if (!List)
		{
			UComboBoxString* Combo = Cast<UComboBoxString>(Target);
			if (!Combo)
			{
				return NotSupported(TEXT("selected_index"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
			}
			const int32 Index = FUnrealMCPUtils::GetIntParam(Params, TEXT("selected_index"), 0);
			Payload->SetStringField(TEXT("selected_option_before"), Combo->GetSelectedOption());
			Payload->SetNumberField(TEXT("option_count"), Combo->GetOptionCount());
			if (Index < 0)
			{
				Combo->ClearSelection();
				Payload->SetStringField(TEXT("selected_option_after"), Combo->GetSelectedOption());
			}
			else
			{
				if (Index >= Combo->GetOptionCount())
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("selected_index"));
					Details->SetNumberField(TEXT("got"), Index);
					Details->SetNumberField(TEXT("option_count"), Combo->GetOptionCount());
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(
							TEXT("selected_index must be from 0 to %d or negative to clear"),
							Combo->GetOptionCount() - 1),
						Details);
				}
				Combo->SetSelectedIndex(Index);
				Payload->SetStringField(TEXT("selected_option_after"), Combo->GetSelectedOption());
				if (bBroadcast)
				{
					Combo->OnSelectionChanged.Broadcast(
						Combo->GetSelectedOption(), ESelectInfo::Direct);
					Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("selected_index")));
				}
			}
			Applied.Add(MakeShared<FJsonValueString>(TEXT("selected_index")));
		}
		else
		{
			const int32 Index = FUnrealMCPUtils::GetIntParam(Params, TEXT("selected_index"), 0);
			if (Index >= List->GetNumItems())
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("selected_index must be less than %d"), List->GetNumItems()));
			}
			const UObject* SelectedBefore = List->GetSelectedItem();
			Payload->SetNumberField(
				TEXT("selected_index_before"),
				SelectedBefore ? List->GetListItems().IndexOfByKey(SelectedBefore) : -1);
			List->SetSelectedIndex(Index);
			Payload->SetNumberField(TEXT("selected_index_after"), Index);
			Payload->SetStringField(
				TEXT("selected_item"),
				List->GetSelectedItem() ? List->GetSelectedItem()->GetName() : FString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("selected_index")));
		}
	}

	if (bHasActiveIndex)
	{
		UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Target);
		if (!Switcher)
		{
			return NotSupported(TEXT("active_index"), CommonFields);
		}
		double RawIndex = 0.0;
		if (!Params->TryGetNumberField(TEXT("active_index"), RawIndex)
			|| !FMath::IsFinite(RawIndex)
			|| RawIndex != FMath::TruncToDouble(RawIndex))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("active_index"));
			Details->SetStringField(
				TEXT("widget_class"), Target->GetClass() ? Target->GetClass()->GetName() : FString());
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("active_index must be an integer"), Details);
		}
		const int32 NumWidgets = Switcher->GetNumWidgets();
		const int32 Index = static_cast<int32>(RawIndex);
		if (Index < 0 || Index >= NumWidgets)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("active_index"));
			Details->SetNumberField(TEXT("got"), Index);
			Details->SetNumberField(TEXT("widget_count"), NumWidgets);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(
					TEXT("active_index must be from 0 to %d"), NumWidgets - 1),
				Details);
		}
		Payload->SetNumberField(TEXT("active_index_before"), Switcher->GetActiveWidgetIndex());
		Switcher->SetActiveWidgetIndex(Index);
		Payload->SetNumberField(TEXT("active_index_after"), Switcher->GetActiveWidgetIndex());
		const UWidget* ActiveWidget = Switcher->GetActiveWidget();
		Payload->SetStringField(
			TEXT("active_widget"), ActiveWidget ? ActiveWidget->GetName() : FString());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("active_index")));
	}

	if (bHasVisibility)
	{
		const FString Visibility = FUnrealMCPUtils::GetStringParam(Params, TEXT("visibility"));
		const TArray<FString> Allowed = {
			TEXT("visible"),
			TEXT("collapsed"),
			TEXT("hidden"),
			TEXT("hit_test_invisible"),
			TEXT("self_hit_test_invisible")};
		bool bKnown = false;
		for (const FString& Candidate : Allowed)
		{
			if (Visibility.Equals(Candidate, ESearchCase::IgnoreCase))
			{
				bKnown = true;
				break;
			}
		}
		if (!bKnown)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("visibility must be visible, collapsed, hidden, hit_test_invisible, or self_hit_test_invisible"));
		}
		Payload->SetStringField(TEXT("visibility_before"), _PieHandler::WidgetVisibilityName(Target->GetVisibility()));
		Target->SetVisibility(_PieHandler::VisibilityFromName(Visibility));
		Payload->SetStringField(TEXT("visibility_after"), _PieHandler::WidgetVisibilityName(Target->GetVisibility()));
		Applied.Add(MakeShared<FJsonValueString>(TEXT("visibility")));
	}

	if (bHasEnabled)
	{
		bool bEnabled = true;
		if (!Params->TryGetBoolField(TEXT("is_enabled"), bEnabled))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("is_enabled must be a bool"));
		}
		Payload->SetBoolField(TEXT("is_enabled_before"), Target->GetIsEnabled());
		Target->SetIsEnabled(bEnabled);
		Payload->SetBoolField(TEXT("is_enabled_after"), Target->GetIsEnabled());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("is_enabled")));
	}

	if (bHasFocus)
	{
		bool bFocus = false;
		if (!Params->TryGetBoolField(TEXT("focus"), bFocus))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("focus must be a bool"));
		}
		if (bFocus)
		{
			Target->SetKeyboardFocus();
		}
		Payload->SetBoolField(TEXT("focus"), bFocus);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("focus")));
	}

	if (bHasSelectedOption)
	{
		UComboBoxString* Combo = Cast<UComboBoxString>(Target);
		if (!Combo)
		{
			return NotSupported(TEXT("selected_option"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		FString Option;
		if (!Params->TryGetStringField(TEXT("selected_option"), Option))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("selected_option must be a string"));
		}
		Payload->SetStringField(TEXT("selected_option_before"), Combo->GetSelectedOption());
		Combo->SetSelectedOption(Option);
		Payload->SetStringField(TEXT("selected_option_after"), Combo->GetSelectedOption());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("selected_option")));
		if (bBroadcast)
		{
			Combo->OnSelectionChanged.Broadcast(Option, ESelectInfo::Direct);
			Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("selected_option")));
		}
	}

	if (bHasScrollOffset)
	{
		UScrollBox* Scroll = Cast<UScrollBox>(Target);
		if (!Scroll)
		{
			return NotSupported(TEXT("scroll_offset"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		const double Offset = FUnrealMCPUtils::GetNumberParam(Params, TEXT("scroll_offset"), 0.0);
		if (!FMath::IsFinite(Offset))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("scroll_offset must be finite"));
		}
		Payload->SetNumberField(TEXT("scroll_offset_before"), Scroll->GetScrollOffset());
		Scroll->SetScrollOffset(static_cast<float>(Offset));
		Payload->SetNumberField(TEXT("scroll_offset_after"), Scroll->GetScrollOffset());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("scroll_offset")));
	}

	if (bHasScrollIntoView)
	{
		bool bIntoView = false;
		if (!Params->TryGetBoolField(TEXT("scroll_into_view"), bIntoView))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("scroll_into_view must be a bool"));
		}
		if (bIntoView)
		{
			UScrollBox* Scroll = nullptr;
			for (UWidget* Walk = Target->GetParent(); Walk; Walk = Walk->GetParent())
			{
				if (UScrollBox* Candidate = Cast<UScrollBox>(Walk))
				{
					Scroll = Candidate;
					break;
				}
			}
			if (!Scroll)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("scroll_into_view"));
				Details->SetStringField(TEXT("name"), Target->GetName());
				return FUnrealMCPResult::Error(
					TEXT("ScrollBoxNotFound"),
					FString::Printf(TEXT("'%s' has no ScrollBox ancestor"), *Target->GetName()),
					Details);
			}
			Scroll->ScrollWidgetIntoView(Target);
			Payload->SetStringField(TEXT("scrollbox"), Scroll->GetName());
			Payload->SetNumberField(TEXT("scroll_offset_after"), Scroll->GetScrollOffset());
		}
		Applied.Add(MakeShared<FJsonValueString>(TEXT("scroll_into_view")));
	}

	if (bHasScrollIndex)
	{
		UListView* List = Cast<UListView>(Target);
		if (!List)
		{
			return NotSupported(TEXT("scroll_index"), CommonFields);
		}
		double RawIndex = 0.0;
		if (!Params->TryGetNumberField(TEXT("scroll_index"), RawIndex)
			|| !FMath::IsFinite(RawIndex)
			|| RawIndex != FMath::TruncToDouble(RawIndex))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("scroll_index"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("scroll_index must be an integer"), Details);
		}
		const int32 ItemCount = List->GetNumItems();
		const int32 Index = static_cast<int32>(RawIndex);
		if (Index < 0 || Index >= ItemCount)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("scroll_index"));
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetNumberField(TEXT("item_count"), ItemCount);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("scroll_index must be from 0 to %d"), ItemCount - 1),
				Details);
		}
		List->ScrollIndexIntoView(Index);
		Payload->SetNumberField(TEXT("scrolled_index"), Index);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("scroll_index")));
	}

	if (bHasValueCommit)
	{
		USpinBox* SpinBox = Cast<USpinBox>(Target);
		if (!SpinBox)
		{
			return NotSupported(
				TEXT("value_commit"),
				{TEXT("value"), TEXT("delta"), TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		bool bCommit = false;
		if (!Params->TryGetBoolField(TEXT("value_commit"), bCommit))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("value_commit must be a bool"));
		}
		if (bCommit)
		{
			SpinBox->OnValueCommitted.Broadcast(SpinBox->GetValue(), ETextCommit::Default);
			Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("value_commit")));
		}
		Applied.Add(MakeShared<FJsonValueString>(TEXT("value_commit")));
	}

	if (bHasDelta)
	{
		USpinBox* SpinBox = Cast<USpinBox>(Target);
		if (!SpinBox)
		{
			return NotSupported(
				TEXT("delta"),
				{TEXT("value"), TEXT("value_commit"), TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		double Delta = 0.0;
		if (!Params->TryGetNumberField(TEXT("delta"), Delta)
			|| !FMath::IsFinite(Delta) || Delta < 0.0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("delta"));
			Details->SetNumberField(TEXT("min"), 0.0);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("delta must be a finite number >= 0"), Details);
		}
		Payload->SetNumberField(TEXT("delta_before"), SpinBox->GetDelta());
		SpinBox->SetDelta(static_cast<float>(Delta));
		Payload->SetNumberField(TEXT("delta_after"), SpinBox->GetDelta());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("delta")));
	}

	if (bHasIsExpanded)
	{
		UExpandableArea* Area = Cast<UExpandableArea>(Target);
		if (!Area)
		{
			return NotSupported(TEXT("is_expanded"), CommonFields);
		}
		bool bExpanded = false;
		if (!Params->TryGetBoolField(TEXT("is_expanded"), bExpanded))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("is_expanded must be a bool"));
		}
		Payload->SetBoolField(TEXT("is_expanded_before"), Area->GetIsExpanded());
		Area->SetIsExpanded(bExpanded);
		Payload->SetBoolField(TEXT("is_expanded_after"), Area->GetIsExpanded());
		Area->OnExpansionChanged.Broadcast(Area, bExpanded);
		Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("is_expanded")));
		Applied.Add(MakeShared<FJsonValueString>(TEXT("is_expanded")));
	}

	if (bHasBlurStrength)
	{
		UBackgroundBlur* Blur = Cast<UBackgroundBlur>(Target);
		if (!Blur)
		{
			return NotSupported(TEXT("blur_strength"), CommonFields);
		}
		double Strength = 0.0;
		if (!Params->TryGetNumberField(TEXT("blur_strength"), Strength)
			|| !FMath::IsFinite(Strength) || Strength < 0.0 || Strength > 100.0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("blur_strength"));
			Details->SetNumberField(TEXT("min"), 0.0);
			Details->SetNumberField(TEXT("max"), 100.0);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("blur_strength must be a number from 0 to 100"),
				Details);
		}
		Payload->SetNumberField(TEXT("blur_strength_before"), Blur->BlurStrength);
		Blur->SetBlurStrength(static_cast<float>(Strength));
		Payload->SetNumberField(TEXT("blur_strength_after"), Blur->BlurStrength);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("blur_strength")));
	}

	if (bHasIsOpen)
	{
		UMenuAnchor* Anchor = Cast<UMenuAnchor>(Target);
		if (!Anchor)
		{
			return NotSupported(TEXT("is_open"), CommonFields);
		}
		bool bOpen = false;
		if (!Params->TryGetBoolField(TEXT("is_open"), bOpen))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("is_open must be a bool"));
		}
		Payload->SetBoolField(TEXT("is_open_before"), Anchor->IsOpen());
		if (bOpen)
		{
			Anchor->Open(false);
		}
		else
		{
			Anchor->Close();
		}
		const bool bIsOpenNow = Anchor->IsOpen();
		Payload->SetBoolField(TEXT("is_open_after"), bIsOpenNow);
		if (bOpen && !bIsOpenNow)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("is_open"));
			return FUnrealMCPResult::Error(
				TEXT("MenuOpenFailed"),
				TEXT("MenuAnchor did not open; check that the widget has a live Slate parent"),
				Details);
		}
		Applied.Add(MakeShared<FJsonValueString>(TEXT("is_open")));
	}

	if (bHasTextStyleSet)
	{
		URichTextBlock* RichText = Cast<URichTextBlock>(Target);
		if (!RichText)
		{
			return NotSupported(
				TEXT("text_style_set"),
				{TEXT("text"), TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		FString StyleSetPath;
		if (!Params->TryGetStringField(TEXT("text_style_set"), StyleSetPath))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("text_style_set must be a string"));
		}
		UDataTable* StyleSet = nullptr;
		if (!StyleSetPath.IsEmpty())
		{
			FString LoadError;
			UObject* Loaded = FUnrealMCPUtils::LoadAsset(StyleSetPath, LoadError);
			StyleSet = Cast<UDataTable>(Loaded);
			if (!StyleSet)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("text_style_set"));
				Details->SetStringField(TEXT("asset"), StyleSetPath);
				Details->SetStringField(TEXT("expected"), TEXT("DataTable"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("text_style_set must be a DataTable asset path"),
					Details);
			}
		}
		RichText->SetTextStyleSet(StyleSet);
		UDataTable* AppliedStyleSet = nullptr;
		if (FObjectProperty* Property = FindFProperty<FObjectProperty>(
				URichTextBlock::StaticClass(), TEXT("TextStyleSet")))
		{
			AppliedStyleSet = Cast<UDataTable>(Property->GetPropertyValue_InContainer(RichText));
		}
		Payload->SetStringField(
			TEXT("text_style_set_after"),
			AppliedStyleSet ? AppliedStyleSet->GetPathName() : FString());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("text_style_set")));
	}

	if (bHasTreeExpand || bHasExpandAll || bHasCollapseAll)
	{
		UTreeView* Tree = Cast<UTreeView>(Target);
		if (!Tree)
		{
			return NotSupported(TEXT("tree_expand"), CommonFields);
		}
		int32 ExpandedCount = 0;
		if (bHasExpandAll || bHasCollapseAll)
		{
			bool bExpand = false;
			const TCHAR* Field = bHasExpandAll ? TEXT("expand_all") : TEXT("collapse_all");
			if (!Params->TryGetBoolField(Field, bExpand))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("expand_all and collapse_all must be bools"));
			}
			if (bExpand)
			{
				Tree->ExpandAll();
			}
			else
			{
				Tree->CollapseAll();
			}
			ExpandedCount = Tree->GetNumItems();
		}
		else
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Params->TryGetArrayField(TEXT("tree_expand"), Values)
				|| !Values || Values->Num() == 0 || Values->Num() > 64)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("tree_expand"));
				Details->SetNumberField(TEXT("min"), 1);
				Details->SetNumberField(TEXT("max"), 64);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("tree_expand must have from 1 to 64 entries"),
					Details);
			}
			for (int32 Index = 0; Index < Values->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> Entry = (*Values)[Index].IsValid()
					? (*Values)[Index]->AsObject()
					: nullptr;
				if (!Entry.IsValid())
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("tree_expand"));
					Details->SetNumberField(TEXT("index"), Index);
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("tree_expand entries must be objects"), Details);
				}
				FUnrealMCPResult TreeKeyError;
				if (!FUnrealMCPUtils::ValidateObjectKeys(
						Entry,
						{TEXT("item_index"), TEXT("expanded")},
						TEXT("tree_expand"),
						Index,
						TreeKeyError))
				{
					return TreeKeyError;
				}
				double RawIndex = 0.0;
				bool bExpanded = false;
				if (!Entry->TryGetNumberField(TEXT("item_index"), RawIndex)
					|| RawIndex != FMath::TruncToDouble(RawIndex)
					|| !Entry->TryGetBoolField(TEXT("expanded"), bExpanded))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("tree_expand"));
					Details->SetNumberField(TEXT("index"), Index);
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("tree_expand entries need an integer item_index and a bool expanded"),
						Details);
				}
				const int32 ItemIndex = static_cast<int32>(RawIndex);
				if (ItemIndex < 0 || ItemIndex >= Tree->GetNumItems())
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("tree_expand"));
					Details->SetNumberField(TEXT("index"), Index);
					Details->SetNumberField(TEXT("item_index"), ItemIndex);
					Details->SetNumberField(TEXT("item_count"), Tree->GetNumItems());
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("tree_expand item_index is out of range"), Details);
				}
				Tree->SetItemExpansion(Tree->GetItemAt(ItemIndex), bExpanded);
				++ExpandedCount;
			}
		}
		Payload->SetNumberField(TEXT("tree_expanded"), ExpandedCount);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("tree_expand")));
	}

	if (bHasCreateEntries || bHasResetEntries)
	{
		UDynamicEntryBox* EntryBox = Cast<UDynamicEntryBox>(Target);
		if (!EntryBox)
		{
			return NotSupported(TEXT("create_entries"), CommonFields);
		}
		int32 Created = 0;
		if (bHasResetEntries)
		{
			bool bReset = false;
			if (!Params->TryGetBoolField(TEXT("reset_entries"), bReset))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("reset_entries must be a bool"));
			}
			if (bReset)
			{
				EntryBox->Reset(false);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("reset_entries")));
			}
		}
		if (bHasCreateEntries)
		{
			double RawCount = 0.0;
			if (!Params->TryGetNumberField(TEXT("create_entries"), RawCount)
				|| RawCount != FMath::TruncToDouble(RawCount)
				|| RawCount < 0.0 || RawCount > 100.0)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("create_entries"));
				Details->SetNumberField(TEXT("min"), 0);
				Details->SetNumberField(TEXT("max"), 100);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("create_entries must be an integer from 0 to 100"),
					Details);
			}
			const int32 Count = static_cast<int32>(RawCount);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (EntryBox->CreateEntry<UUserWidget>())
				{
					++Created;
				}
			}
			Applied.Add(MakeShared<FJsonValueString>(TEXT("create_entries")));
		}
		Payload->SetNumberField(TEXT("entries_created"), Created);
		Payload->SetNumberField(TEXT("num_entries_after"), EntryBox->GetNumEntries());
	}

	if (bHasSlot)
	{
		const TSharedPtr<FJsonObject> SlotObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("slot"));
		TArray<FString> SlotApplied;
		FUnrealMCPResult SlotError;
		if (!_PieHandler::ApplySlotWrite(Target, SlotObject, Payload, SlotApplied, SlotError))
		{
			return SlotError;
		}
		for (const FString& Key : SlotApplied)
		{
			Applied.Add(MakeShared<FJsonValueString>(Key));
		}
	}

	if (bHasCommonUi)
	{
		const TSharedPtr<FJsonObject> CommonUiObject =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("common_ui"));
		TArray<FString> CommonApplied;
		TArray<FString> CommonBroadcasted;
		FUnrealMCPResult CommonError;
		if (!_PieHandler::ApplyCommonUIWrite(
				Target, CommonUiObject, Payload, CommonApplied, CommonBroadcasted, CommonError))
		{
			return CommonError;
		}
		for (const FString& Key : CommonApplied)
		{
			Applied.Add(MakeShared<FJsonValueString>(Key));
		}
		for (const FString& Key : CommonBroadcasted)
		{
			Broadcasted.Add(MakeShared<FJsonValueString>(Key));
		}
	}

	if (bHasLayout)
	{
		const TSharedPtr<FJsonObject> Layout =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("layout"));
		if (!Layout.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layout must be an object"));
		}
		auto AllowedLayoutKeys = [](UWidget* Widget) -> TArray<FString>
		{
			if (Cast<USizeBox>(Widget))
			{
				return {TEXT("width_override"), TEXT("height_override")};
			}
			if (Cast<UScaleBox>(Widget))
			{
				return {TEXT("stretch"), TEXT("user_specified_scale"), TEXT("ignore_inherited_scale")};
			}
			if (Cast<USafeZone>(Widget))
			{
				return {TEXT("pad_left"), TEXT("pad_right"), TEXT("pad_top"), TEXT("pad_bottom")};
			}
			if (Cast<UBackgroundBlur>(Widget))
			{
				return {
					TEXT("blur_strength"),
					TEXT("apply_alpha_to_blur"),
					TEXT("padding"),
					TEXT("horizontal_alignment"),
					TEXT("vertical_alignment")};
			}
			if (Cast<UWindowTitleBarArea>(Widget))
			{
				return {TEXT("padding"), TEXT("horizontal_alignment"), TEXT("vertical_alignment")};
			}
			if (Cast<URetainerBox>(Widget))
			{
				return {
					TEXT("phase"),
					TEXT("phase_count"),
					TEXT("render_on_invalidation"),
					TEXT("render_on_phase"),
					TEXT("retain_rendering"),
					TEXT("effect_material"),
					TEXT("texture_parameter")};
			}
			if (Cast<UInvalidationBox>(Widget))
			{
				return {TEXT("can_cache"), TEXT("invalidate_cache")};
			}
			if (Cast<UScrollBox>(Widget))
			{
				return {
					TEXT("scroll_bar_visibility"),
					TEXT("always_show_scrollbar"),
					TEXT("scrollbar_thickness")};
			}
			return {};
		};
		const TArray<FString> AllowedLayout = AllowedLayoutKeys(Target);
		if (AllowedLayout.Num() > 0)
		{
			FUnrealMCPResult LayoutKeyError;
			if (!FUnrealMCPUtils::ValidateObjectKeys(
					Layout, AllowedLayout, TEXT("layout"), -1, LayoutKeyError))
			{
				return LayoutKeyError;
			}
		}
		auto ReadNumber = [&Layout](const TCHAR* Key, double& OutValue, bool& bOutPresent, FString& OutError)
		{
			bOutPresent = false;
			if (!Layout->HasField(Key))
			{
				return true;
			}
			if (!Layout->TryGetNumberField(Key, OutValue) || !FMath::IsFinite(OutValue))
			{
				OutError = FString::Printf(TEXT("%s must be a finite number"), Key);
				return false;
			}
			bOutPresent = true;
			return true;
		};
		auto ReadBool = [&Layout](const TCHAR* Key, bool& bOutValue, bool& bOutPresent, FString& OutError)
		{
			bOutPresent = false;
			if (!Layout->HasField(Key))
			{
				return true;
			}
			if (!Layout->TryGetBoolField(Key, bOutValue))
			{
				OutError = FString::Printf(TEXT("%s must be a bool"), Key);
				return false;
			}
			bOutPresent = true;
			return true;
		};
		auto ReadMargin = [&Layout](const TCHAR* Key, FMargin& OutValue, bool& bOutPresent, FString& OutError)
		{
			bOutPresent = false;
			if (!Layout->HasField(Key))
			{
				return true;
			}
			const TSharedPtr<FJsonObject> Object = FUnrealMCPUtils::GetObjectParam(Layout, Key);
			if (!Object.IsValid())
			{
				OutError = FString::Printf(TEXT("%s must be an object"), Key);
				return false;
			}
			double Values[4] = {0.0, 0.0, 0.0, 0.0};
			const TCHAR* Names[4] = {TEXT("left"), TEXT("top"), TEXT("right"), TEXT("bottom")};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				if (Object->HasField(Names[Index])
					&& (!Object->TryGetNumberField(Names[Index], Values[Index])
						|| !FMath::IsFinite(Values[Index])))
				{
					OutError = FString::Printf(TEXT("%s.%s must be a finite number"), Key, Names[Index]);
					return false;
				}
			}
			OutValue = FMargin(Values[0], Values[1], Values[2], Values[3]);
			bOutPresent = true;
			return true;
		};
		auto ReadHAlign = [&Layout](const TCHAR* Key, EHorizontalAlignment& OutValue, bool& bOutPresent, FString& OutError)
		{
			bOutPresent = false;
			if (!Layout->HasField(Key))
			{
				return true;
			}
			FString Value;
			if (!Layout->TryGetStringField(Key, Value))
			{
				OutError = FString::Printf(TEXT("%s must be a string"), Key);
				return false;
			}
			Value = Value.ToLower();
			if (Value == TEXT("left")) OutValue = HAlign_Left;
			else if (Value == TEXT("center")) OutValue = HAlign_Center;
			else if (Value == TEXT("right")) OutValue = HAlign_Right;
			else if (Value == TEXT("fill")) OutValue = HAlign_Fill;
			else
			{
				OutError = TEXT("horizontal_alignment must be left, center, right, or fill");
				return false;
			}
			bOutPresent = true;
			return true;
		};
		auto ReadVAlign = [&Layout](const TCHAR* Key, EVerticalAlignment& OutValue, bool& bOutPresent, FString& OutError)
		{
			bOutPresent = false;
			if (!Layout->HasField(Key))
			{
				return true;
			}
			FString Value;
			if (!Layout->TryGetStringField(Key, Value))
			{
				OutError = FString::Printf(TEXT("%s must be a string"), Key);
				return false;
			}
			Value = Value.ToLower();
			if (Value == TEXT("top")) OutValue = VAlign_Top;
			else if (Value == TEXT("center")) OutValue = VAlign_Center;
			else if (Value == TEXT("bottom")) OutValue = VAlign_Bottom;
			else if (Value == TEXT("fill")) OutValue = VAlign_Fill;
			else
			{
				OutError = TEXT("vertical_alignment must be top, center, bottom, or fill");
				return false;
			}
			bOutPresent = true;
			return true;
		};
		FString LayoutError;
		if (USizeBox* Size = Cast<USizeBox>(Target))
		{
			double Width = 0.0;
			double Height = 0.0;
			bool bWidth = false;
			bool bHeight = false;
			if (!ReadNumber(TEXT("width_override"), Width, bWidth, LayoutError)
				|| !ReadNumber(TEXT("height_override"), Height, bHeight, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			Payload->SetNumberField(TEXT("width_override_before"), Size->WidthOverride);
			Payload->SetNumberField(TEXT("height_override_before"), Size->HeightOverride);
			if (bWidth)
			{
				if (Width <= 0.0)
				{
					Size->ClearWidthOverride();
				}
				else
				{
					Size->SetWidthOverride(static_cast<float>(Width));
				}
				Applied.Add(MakeShared<FJsonValueString>(TEXT("width_override")));
			}
			if (bHeight)
			{
				if (Height <= 0.0)
				{
					Size->ClearHeightOverride();
				}
				else
				{
					Size->SetHeightOverride(static_cast<float>(Height));
				}
				Applied.Add(MakeShared<FJsonValueString>(TEXT("height_override")));
			}
			Payload->SetNumberField(TEXT("width_override_after"), Size->WidthOverride);
			Payload->SetNumberField(TEXT("height_override_after"), Size->HeightOverride);
		}
		else if (UScaleBox* Scale = Cast<UScaleBox>(Target))
		{
			FString Stretch;
			bool bHasStretch = false;
			double ScaleValue = 0.0;
			bool bHasScale = false;
			bool bIgnoreInherited = false;
			bool bHasIgnore = false;
			if (Layout->HasField(TEXT("stretch")))
			{
				if (!Layout->TryGetStringField(TEXT("stretch"), Stretch))
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("stretch must be a string"));
				}
				Stretch = Stretch.ToLower();
				Stretch.ReplaceInline(TEXT("_"), TEXT(""));
				bHasStretch = !Stretch.IsEmpty();
			}
			if (!ReadNumber(TEXT("user_specified_scale"), ScaleValue, bHasScale, LayoutError)
				|| !ReadBool(TEXT("ignore_inherited_scale"), bIgnoreInherited, bHasIgnore, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			Payload->SetNumberField(TEXT("user_specified_scale_before"), Scale->UserSpecifiedScale);
			if (bHasStretch)
			{
				EStretch::Type Mode = EStretch::Fill;
				if (Stretch == TEXT("none")) Mode = EStretch::None;
				else if (Stretch == TEXT("fill")) Mode = EStretch::Fill;
				else if (Stretch == TEXT("scaletofit")) Mode = EStretch::ScaleToFit;
				else if (Stretch == TEXT("scaletofitx")) Mode = EStretch::ScaleToFitX;
				else if (Stretch == TEXT("scaletofity")) Mode = EStretch::ScaleToFitY;
				else if (Stretch == TEXT("scaletofill")) Mode = EStretch::ScaleToFill;
				else if (Stretch == TEXT("scalebysafezone")) Mode = EStretch::ScaleBySafeZone;
				else if (Stretch == TEXT("userspecified")) Mode = EStretch::UserSpecified;
				else
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("stretch must be none, fill, scale_to_fit, scale_to_fit_x, scale_to_fit_y, scale_to_fill, scale_by_safe_zone, or user_specified"));
				}
				Scale->SetStretch(Mode);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("stretch")));
			}
			if (bHasScale)
			{
				Scale->SetUserSpecifiedScale(static_cast<float>(ScaleValue));
				Applied.Add(MakeShared<FJsonValueString>(TEXT("user_specified_scale")));
			}
			if (bHasIgnore)
			{
				Scale->SetIgnoreInheritedScale(bIgnoreInherited);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("ignore_inherited_scale")));
			}
			Payload->SetNumberField(TEXT("user_specified_scale_after"), Scale->UserSpecifiedScale);
		}
		else if (USafeZone* Safe = Cast<USafeZone>(Target))
		{
			bool PadLeft = Safe->PadLeft;
			bool PadRight = Safe->PadRight;
			bool PadTop = Safe->PadTop;
			bool PadBottom = Safe->PadBottom;
			bool bPadLeft = false;
			bool bPadRight = false;
			bool bPadTop = false;
			bool bPadBottom = false;
			if (!ReadBool(TEXT("pad_left"), PadLeft, bPadLeft, LayoutError)
				|| !ReadBool(TEXT("pad_right"), PadRight, bPadRight, LayoutError)
				|| !ReadBool(TEXT("pad_top"), PadTop, bPadTop, LayoutError)
				|| !ReadBool(TEXT("pad_bottom"), PadBottom, bPadBottom, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			Safe->SetSidesToPad(PadLeft, PadRight, PadTop, PadBottom);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("safe_zone_sides")));
			Payload->SetBoolField(TEXT("pad_left"), Safe->PadLeft);
			Payload->SetBoolField(TEXT("pad_right"), Safe->PadRight);
			Payload->SetBoolField(TEXT("pad_top"), Safe->PadTop);
			Payload->SetBoolField(TEXT("pad_bottom"), Safe->PadBottom);
		}
		else if (UBackgroundBlur* Blur = Cast<UBackgroundBlur>(Target))
		{
			double Strength = 0.0;
			bool bHasStrength = false;
			bool bApplyAlpha = false;
			bool bHasApplyAlpha = false;
			if (!ReadNumber(TEXT("blur_strength"), Strength, bHasStrength, LayoutError)
				|| !ReadBool(TEXT("apply_alpha_to_blur"), bApplyAlpha, bHasApplyAlpha, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			Payload->SetNumberField(TEXT("blur_strength_before"), Blur->BlurStrength);
			if (bHasStrength)
			{
				Blur->SetBlurStrength(static_cast<float>(Strength));
				Applied.Add(MakeShared<FJsonValueString>(TEXT("blur_strength")));
			}
			if (bHasApplyAlpha)
			{
				Blur->SetApplyAlphaToBlur(bApplyAlpha);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("apply_alpha_to_blur")));
			}
			Payload->SetNumberField(TEXT("blur_strength_after"), Blur->BlurStrength);
			FMargin BlurPadding;
			bool bHasBlurPadding = false;
			if (!ReadMargin(TEXT("padding"), BlurPadding, bHasBlurPadding, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasBlurPadding)
			{
				Blur->SetPadding(BlurPadding);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("padding")));
			}
			EHorizontalAlignment BlurHAlign = HAlign_Fill;
			EVerticalAlignment BlurVAlign = VAlign_Fill;
			bool bHasBlurHAlign = false;
			bool bHasBlurVAlign = false;
			if (!ReadHAlign(TEXT("horizontal_alignment"), BlurHAlign, bHasBlurHAlign, LayoutError)
				|| !ReadVAlign(TEXT("vertical_alignment"), BlurVAlign, bHasBlurVAlign, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasBlurHAlign)
			{
				Blur->SetHorizontalAlignment(BlurHAlign);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("horizontal_alignment")));
			}
			if (bHasBlurVAlign)
			{
				Blur->SetVerticalAlignment(BlurVAlign);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("vertical_alignment")));
			}
		}
		else if (UWindowTitleBarArea* TitleBar = Cast<UWindowTitleBarArea>(Target))
		{
			FMargin TitlePadding;
			bool bHasTitlePadding = false;
			if (!ReadMargin(TEXT("padding"), TitlePadding, bHasTitlePadding, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasTitlePadding)
			{
				TitleBar->SetPadding(TitlePadding);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("padding")));
			}
			EHorizontalAlignment TitleHAlign = HAlign_Fill;
			EVerticalAlignment TitleVAlign = VAlign_Fill;
			bool bHasTitleHAlign = false;
			bool bHasTitleVAlign = false;
			if (!ReadHAlign(TEXT("horizontal_alignment"), TitleHAlign, bHasTitleHAlign, LayoutError)
				|| !ReadVAlign(TEXT("vertical_alignment"), TitleVAlign, bHasTitleVAlign, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasTitleHAlign)
			{
				TitleBar->SetHorizontalAlignment(TitleHAlign);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("horizontal_alignment")));
			}
			if (bHasTitleVAlign)
			{
				TitleBar->SetVerticalAlignment(TitleVAlign);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("vertical_alignment")));
			}
		}
		else if (URetainerBox* Retainer = Cast<URetainerBox>(Target))
		{
			double Phase = 0.0;
			double PhaseCount = 0.0;
			bool bHasPhase = false;
			bool bHasPhaseCount = false;
			bool bRenderOnInvalidation = false;
			bool bHasRenderOnInvalidation = false;
			bool bRenderOnPhase = false;
			bool bHasRenderOnPhase = false;
			bool bRetainRendering = false;
			bool bHasRetainRendering = false;
			if (!ReadNumber(TEXT("phase"), Phase, bHasPhase, LayoutError)
				|| !ReadNumber(TEXT("phase_count"), PhaseCount, bHasPhaseCount, LayoutError)
				|| !ReadBool(
					TEXT("render_on_invalidation"),
					bRenderOnInvalidation,
					bHasRenderOnInvalidation,
					LayoutError)
				|| !ReadBool(TEXT("render_on_phase"), bRenderOnPhase, bHasRenderOnPhase, LayoutError)
				|| !ReadBool(
					TEXT("retain_rendering"),
					bRetainRendering,
					bHasRetainRendering,
					LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasPhase || bHasPhaseCount)
			{
				double CurrentPhase = 0.0;
				double CurrentPhaseCount = 1.0;
				TSharedPtr<FJsonValue> PhaseValue;
				TSharedPtr<FJsonValue> PhaseCountValue;
				FString PhaseError;
				if (FUnrealMCPUtils::EditablePropertyToJson(Target, TEXT("Phase"), PhaseValue, PhaseError))
				{
					CurrentPhase = PhaseValue->AsNumber();
				}
				if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("PhaseCount"), PhaseCountValue, PhaseError))
				{
					CurrentPhaseCount = PhaseCountValue->AsNumber();
				}
				Retainer->SetRenderingPhase(
					bHasPhase ? static_cast<int32>(Phase) : static_cast<int32>(CurrentPhase),
					bHasPhaseCount
						? static_cast<int32>(PhaseCount)
						: static_cast<int32>(CurrentPhaseCount));
				Applied.Add(MakeShared<FJsonValueString>(TEXT("phase")));
			}
			if (bHasRenderOnInvalidation || bHasRenderOnPhase)
			{
				TSharedPtr<FJsonObject> Patch = MakeShared<FJsonObject>();
				if (bHasRenderOnInvalidation)
				{
					Patch->SetBoolField(TEXT("RenderOnInvalidation"), bRenderOnInvalidation);
				}
				if (bHasRenderOnPhase)
				{
					Patch->SetBoolField(TEXT("RenderOnPhase"), bRenderOnPhase);
				}
				FString PatchError;
				if (!FUnrealMCPUtils::PatchEditableObjectProperties(
						Target, Patch, PatchError, nullptr, false))
				{
					return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PatchError);
				}
				if (bHasRenderOnInvalidation)
				{
					Applied.Add(MakeShared<FJsonValueString>(TEXT("render_on_invalidation")));
				}
				if (bHasRenderOnPhase)
				{
					Applied.Add(MakeShared<FJsonValueString>(TEXT("render_on_phase")));
				}
			}
			if (bHasRetainRendering)
			{
				Retainer->SetRetainRendering(bRetainRendering);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("retain_rendering")));
			}
			if (Layout->HasField(TEXT("effect_material")))
			{
				const FString MaterialPath =
					FUnrealMCPUtils::GetStringParam(Layout, TEXT("effect_material"));
				if (!MaterialPath.IsEmpty())
				{
					FString LoadError;
					UMaterialInterface* Material = Cast<UMaterialInterface>(
						FUnrealMCPUtils::LoadAsset(MaterialPath, LoadError));
					if (!Material)
					{
						return FUnrealMCPResult::Error(
							TEXT("AssetNotFound"),
							LoadError.IsEmpty()
								? TEXT("effect_material was not found")
								: LoadError);
					}
					Retainer->SetEffectMaterial(Material);
					Applied.Add(MakeShared<FJsonValueString>(TEXT("effect_material")));
				}
			}
			if (Layout->HasField(TEXT("texture_parameter")))
			{
				Retainer->SetTextureParameter(
					FName(*FUnrealMCPUtils::GetStringParam(Layout, TEXT("texture_parameter"))));
				Applied.Add(MakeShared<FJsonValueString>(TEXT("texture_parameter")));
			}
			Retainer->RequestRender();
			double PhaseAfter = 0.0;
			double PhaseCountAfter = 1.0;
			TSharedPtr<FJsonValue> PhaseAfterValue;
			TSharedPtr<FJsonValue> PhaseCountAfterValue;
			FString PhaseAfterError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("Phase"), PhaseAfterValue, PhaseAfterError))
			{
				PhaseAfter = PhaseAfterValue->AsNumber();
			}
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("PhaseCount"), PhaseCountAfterValue, PhaseAfterError))
			{
				PhaseCountAfter = PhaseCountAfterValue->AsNumber();
			}
			Payload->SetNumberField(TEXT("phase_after"), PhaseAfter);
			Payload->SetNumberField(TEXT("phase_count_after"), PhaseCountAfter);
			TSharedPtr<FJsonValue> RetainAfterValue;
			TSharedPtr<FJsonValue> InvalidationAfterValue;
			TSharedPtr<FJsonValue> PhaseRenderAfterValue;
			FString RetainerAfterError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("bRetainRender"), RetainAfterValue, RetainerAfterError)
				&& RetainAfterValue.IsValid())
			{
				Payload->SetField(TEXT("retain_render_after"), RetainAfterValue);
			}
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("RenderOnInvalidation"), InvalidationAfterValue, RetainerAfterError)
				&& InvalidationAfterValue.IsValid())
			{
				Payload->SetField(TEXT("render_on_invalidation_after"), InvalidationAfterValue);
			}
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Target, TEXT("RenderOnPhase"), PhaseRenderAfterValue, RetainerAfterError)
				&& PhaseRenderAfterValue.IsValid())
			{
				Payload->SetField(TEXT("render_on_phase_after"), PhaseRenderAfterValue);
			}
			Payload->SetBoolField(TEXT("render_requested"), true);
			Payload->SetStringField(TEXT("render_refreshed"), TEXT("not_observable"));
		}
		else if (UInvalidationBox* Invalidation = Cast<UInvalidationBox>(Target))
		{
			bool bCanCache = false;
			bool bHasCanCache = false;
			bool bInvalidateCache = false;
			bool bHasInvalidateCache = false;
			if (!ReadBool(TEXT("can_cache"), bCanCache, bHasCanCache, LayoutError)
				|| !ReadBool(
					TEXT("invalidate_cache"),
					bInvalidateCache,
					bHasInvalidateCache,
					LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			Payload->SetBoolField(TEXT("can_cache_before"), Invalidation->GetCanCache());
			if (bHasCanCache)
			{
				Invalidation->SetCanCache(bCanCache);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("can_cache")));
			}
			if (bHasInvalidateCache && bInvalidateCache)
			{
				Invalidation->InvalidateCache();
				Applied.Add(MakeShared<FJsonValueString>(TEXT("invalidate_cache")));
				Payload->SetBoolField(TEXT("cache_invalidated"), true);
			}
			Payload->SetBoolField(TEXT("can_cache_after"), Invalidation->GetCanCache());
		}
		else if (UScrollBox* Scroll = Cast<UScrollBox>(Target))
		{
			FString BarVisibility;
			bool bHasBarVisibility = false;
			bool bAlwaysShow = false;
			bool bHasAlwaysShow = false;
			double Thickness = 0.0;
			bool bHasThickness = false;
			if (Layout->HasField(TEXT("scroll_bar_visibility")))
			{
				if (!Layout->TryGetStringField(TEXT("scroll_bar_visibility"), BarVisibility))
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("scroll_bar_visibility must be a string"));
				}
				bHasBarVisibility = true;
			}
			if (!ReadBool(TEXT("always_show_scrollbar"), bAlwaysShow, bHasAlwaysShow, LayoutError)
				|| !ReadNumber(TEXT("scrollbar_thickness"), Thickness, bHasThickness, LayoutError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LayoutError);
			}
			if (bHasBarVisibility)
			{
				const FString Lower = BarVisibility.ToLower();
				ESlateVisibility Visibility = ESlateVisibility::Visible;
				if (Lower == TEXT("visible")) Visibility = ESlateVisibility::Visible;
				else if (Lower == TEXT("collapsed")) Visibility = ESlateVisibility::Collapsed;
				else if (Lower == TEXT("hidden")) Visibility = ESlateVisibility::Hidden;
				else if (Lower == TEXT("hit_test_invisible")) Visibility = ESlateVisibility::HitTestInvisible;
				else if (Lower == TEXT("self_hit_test_invisible")) Visibility = ESlateVisibility::SelfHitTestInvisible;
				else
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("scroll_bar_visibility must be visible, collapsed, hidden, hit_test_invisible, or self_hit_test_invisible"));
				}
				Scroll->SetScrollBarVisibility(Visibility);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("scroll_bar_visibility")));
			}
			if (bHasAlwaysShow)
			{
				Scroll->SetAlwaysShowScrollbar(bAlwaysShow);
				Applied.Add(MakeShared<FJsonValueString>(TEXT("always_show_scrollbar")));
			}
			if (bHasThickness)
			{
				Scroll->SetScrollbarThickness(
					FVector2D(static_cast<float>(Thickness), Scroll->ScrollbarThickness.Y));
				Applied.Add(MakeShared<FJsonValueString>(TEXT("scrollbar_thickness")));
			}
		}
		else
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(
				TEXT("widget_class"),
				Target->GetClass() ? Target->GetClass()->GetName() : FString());
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("SizeBox")),
				 MakeShared<FJsonValueString>(TEXT("ScaleBox")),
				 MakeShared<FJsonValueString>(TEXT("SafeZone")),
				 MakeShared<FJsonValueString>(TEXT("BackgroundBlur")),
				 MakeShared<FJsonValueString>(TEXT("WindowTitleBarArea")),
				 MakeShared<FJsonValueString>(TEXT("RetainerBox")),
				 MakeShared<FJsonValueString>(TEXT("InvalidationBox")),
				 MakeShared<FJsonValueString>(TEXT("ScrollBox"))});
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("'%s' has no layout writer"), *Target->GetName()),
				Details);
		}
	}

	if (bHasSpinMin || bHasSpinMax)
	{
		USpinBox* Spin = Cast<USpinBox>(Target);
		if (!Spin)
		{
			return NotSupported(TEXT("spin_min"), CommonFields);
		}
		double MinValue = 0.0;
		double MaxValue = 0.0;
		if ((bHasSpinMin
				&& (!Params->TryGetNumberField(TEXT("spin_min"), MinValue)
					|| !FMath::IsFinite(MinValue)))
			|| (bHasSpinMax
				&& (!Params->TryGetNumberField(TEXT("spin_max"), MaxValue)
					|| !FMath::IsFinite(MaxValue))))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("spin_min and spin_max must be finite numbers"));
		}
		Payload->SetNumberField(TEXT("min_value_before"), Spin->GetMinValue());
		Payload->SetNumberField(TEXT("max_value_before"), Spin->GetMaxValue());
		if (bHasSpinMin)
		{
			Spin->SetMinValue(static_cast<float>(MinValue));
			Applied.Add(MakeShared<FJsonValueString>(TEXT("spin_min")));
		}
		if (bHasSpinMax)
		{
			Spin->SetMaxValue(static_cast<float>(MaxValue));
			Applied.Add(MakeShared<FJsonValueString>(TEXT("spin_max")));
		}
		Payload->SetNumberField(TEXT("min_value_after"), Spin->GetMinValue());
		Payload->SetNumberField(TEXT("max_value_after"), Spin->GetMaxValue());
	}

	if (bHasScrollTo)
	{
		UScrollBox* Scroll = Cast<UScrollBox>(Target);
		if (!Scroll)
		{
			return NotSupported(TEXT("scroll_to"), CommonFields);
		}
		const FString Where =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("scroll_to")).ToLower();
		Payload->SetNumberField(TEXT("scroll_offset_before"), Scroll->GetScrollOffset());
		if (Where == TEXT("start"))
		{
			Scroll->ScrollToStart();
		}
		else if (Where == TEXT("end"))
		{
			Scroll->ScrollToEnd();
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("scroll_to must be start or end"));
		}
		Payload->SetNumberField(TEXT("scroll_offset_after"), Scroll->GetScrollOffset());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("scroll_to")));
	}

	if (bHasActiveWidget)
	{
		UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Target);
		if (!Switcher)
		{
			return NotSupported(TEXT("active_widget"), CommonFields);
		}
		const FString WidgetName =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("active_widget"));
		UWidget* Found = nullptr;
		int32 FoundIndex = INDEX_NONE;
		TArray<FString> Candidates;
		for (int32 Index = 0; Index < Switcher->GetNumWidgets(); ++Index)
		{
			UWidget* Child = Switcher->GetWidgetAtIndex(Index);
			if (!Child)
			{
				continue;
			}
			Candidates.Add(Child->GetName());
			if (Child->GetName().Equals(WidgetName, ESearchCase::IgnoreCase))
			{
				Found = Child;
				FoundIndex = Index;
				break;
			}
		}
		if (!Found)
		{
			return FUnrealMCPResult::Error(
				TEXT("WidgetNotFound"),
				FString::Printf(TEXT("WidgetSwitcher has no child named '%s'"), *WidgetName),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("widget"),
					WidgetName,
					FUnrealMCPUtils::SuggestNameMatches(Candidates, WidgetName, 5)));
		}
		Payload->SetNumberField(TEXT("active_index_before"), Switcher->GetActiveWidgetIndex());
		Switcher->SetActiveWidget(Found);
		Payload->SetNumberField(TEXT("active_index_after"), Switcher->GetActiveWidgetIndex());
		Payload->SetStringField(TEXT("active_widget"), Found->GetName());
		Payload->SetNumberField(TEXT("active_widget_index"), FoundIndex);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("active_widget")));
	}

	if (bHasBorder)
	{
		UBorder* BorderWidget = Cast<UBorder>(Target);
		if (!BorderWidget)
		{
			return NotSupported(TEXT("border"), CommonFields);
		}
		const TSharedPtr<FJsonObject> BorderJson =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("border"));
		if (!BorderJson.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("border must be an object"));
		}
		const TArray<FString> Allowed = {
			TEXT("texture"),
			TEXT("material"),
			TEXT("tint"),
			TEXT("padding"),
			TEXT("horizontal_alignment"),
			TEXT("vertical_alignment")};
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : BorderJson->Values)
		{
			if (!Allowed.Contains(Pair.Key))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("border"));
				Details->SetStringField(TEXT("unknown"), Pair.Key);
				TArray<TSharedPtr<FJsonValue>> Values;
				for (const FString& Key : Allowed)
				{
					Values.Add(MakeShared<FJsonValueString>(Key));
				}
				Details->SetArrayField(TEXT("allowed"), Values);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("'%s' is not supported by border"), *Pair.Key),
					Details);
			}
		}
		UTexture2D* Texture = nullptr;
		if (BorderJson->HasField(TEXT("texture")))
		{
			FString LoadError;
			Texture = Cast<UTexture2D>(FUnrealMCPUtils::LoadAsset(
				FUnrealMCPUtils::GetStringParam(BorderJson, TEXT("texture")), LoadError));
			if (!Texture)
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"), LoadError.IsEmpty() ? TEXT("border texture was not found") : LoadError);
			}
		}
		UMaterialInterface* Material = nullptr;
		if (BorderJson->HasField(TEXT("material")))
		{
			FString LoadError;
			Material = Cast<UMaterialInterface>(FUnrealMCPUtils::LoadAsset(
				FUnrealMCPUtils::GetStringParam(BorderJson, TEXT("material")), LoadError));
			if (!Material)
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"), LoadError.IsEmpty() ? TEXT("border material was not found") : LoadError);
			}
		}
		const TSharedPtr<FJsonObject> TintJson =
			FUnrealMCPUtils::GetObjectParam(BorderJson, TEXT("tint"));
		FLinearColor Tint = FLinearColor::White;
		bool bHasTint = TintJson.IsValid();
		if (bHasTint)
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
			if (!TintJson->TryGetNumberField(TEXT("r"), R)
				|| !TintJson->TryGetNumberField(TEXT("g"), G)
				|| !TintJson->TryGetNumberField(TEXT("b"), B))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("border tint needs numeric r, g, and b"));
			}
			TintJson->TryGetNumberField(TEXT("a"), A);
			Tint = FLinearColor(R, G, B, A);
		}
		const TSharedPtr<FJsonObject> PaddingJson =
			FUnrealMCPUtils::GetObjectParam(BorderJson, TEXT("padding"));
		FMargin Padding;
		const bool bHasPadding = PaddingJson.IsValid();
		if (bHasPadding)
		{
			double Values[4] = {0.0, 0.0, 0.0, 0.0};
			const TCHAR* Names[4] = {TEXT("left"), TEXT("top"), TEXT("right"), TEXT("bottom")};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				if (PaddingJson->HasField(Names[Index])
					&& !PaddingJson->TryGetNumberField(Names[Index], Values[Index]))
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("border padding fields must be numbers"));
				}
			}
			Padding = FMargin(Values[0], Values[1], Values[2], Values[3]);
		}
		EHorizontalAlignment HAlign = HAlign_Fill;
		const bool bHasHAlign = BorderJson->HasField(TEXT("horizontal_alignment"));
		if (bHasHAlign)
		{
			const FString Value =
				FUnrealMCPUtils::GetStringParam(BorderJson, TEXT("horizontal_alignment")).ToLower();
			if (Value == TEXT("left")) HAlign = HAlign_Left;
			else if (Value == TEXT("center")) HAlign = HAlign_Center;
			else if (Value == TEXT("right")) HAlign = HAlign_Right;
			else if (Value == TEXT("fill")) HAlign = HAlign_Fill;
			else
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("horizontal_alignment must be left, center, right, or fill"));
			}
		}
		EVerticalAlignment VAlign = VAlign_Fill;
		const bool bHasVAlign = BorderJson->HasField(TEXT("vertical_alignment"));
		if (bHasVAlign)
		{
			const FString Value =
				FUnrealMCPUtils::GetStringParam(BorderJson, TEXT("vertical_alignment")).ToLower();
			if (Value == TEXT("top")) VAlign = VAlign_Top;
			else if (Value == TEXT("center")) VAlign = VAlign_Center;
			else if (Value == TEXT("bottom")) VAlign = VAlign_Bottom;
			else if (Value == TEXT("fill")) VAlign = VAlign_Fill;
			else
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("vertical_alignment must be top, center, bottom, or fill"));
			}
		}
		if (Texture)
		{
			BorderWidget->SetBrushFromTexture(Texture);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.texture")));
		}
		if (Material)
		{
			BorderWidget->SetBrushFromMaterial(Material);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.material")));
		}
		if (bHasTint)
		{
			BorderWidget->SetBrushColor(Tint);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.tint")));
		}
		if (bHasPadding)
		{
			BorderWidget->SetPadding(Padding);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.padding")));
		}
		if (bHasHAlign)
		{
			BorderWidget->SetHorizontalAlignment(HAlign);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.horizontal_alignment")));
		}
		if (bHasVAlign)
		{
			BorderWidget->SetVerticalAlignment(VAlign);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("border.vertical_alignment")));
		}
	}

	if (bHasInputKey)
	{
		UInputKeySelector* Selector = Cast<UInputKeySelector>(Target);
		if (!Selector)
		{
			return NotSupported(TEXT("input_key"), {TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		const TSharedPtr<FJsonObject> KeyJson =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("input_key"));
		if (!KeyJson.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("input_key must be an object"));
		}
		FUnrealMCPResult InputKeyError;
		if (!FUnrealMCPUtils::ValidateObjectKeys(
				KeyJson,
				{TEXT("key"), TEXT("ctrl"), TEXT("shift"), TEXT("alt"), TEXT("cmd")},
				TEXT("input_key"),
				-1,
				InputKeyError))
		{
			return InputKeyError;
		}
		FString KeyName;
		if (!KeyJson->TryGetStringField(TEXT("key"), KeyName) || KeyName.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("input_key needs a non-empty key name"));
		}
		FInputChord Chord;
		Chord.Key = FKey(FName(*KeyName));
		if (!Chord.Key.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is not a valid key"), *KeyName));
		}
		bool bCtrl = false;
		bool bShift = false;
		bool bAlt = false;
		bool bCmd = false;
		KeyJson->TryGetBoolField(TEXT("ctrl"), bCtrl);
		KeyJson->TryGetBoolField(TEXT("shift"), bShift);
		KeyJson->TryGetBoolField(TEXT("alt"), bAlt);
		KeyJson->TryGetBoolField(TEXT("cmd"), bCmd);
		Chord.bCtrl = bCtrl;
		Chord.bShift = bShift;
		Chord.bAlt = bAlt;
		Chord.bCmd = bCmd;
		TSharedPtr<FJsonObject> Before = MakeShared<FJsonObject>();
		Before->SetStringField(TEXT("key"), Selector->SelectedKey.Key.GetFName().ToString());
		Before->SetBoolField(TEXT("ctrl"), Selector->SelectedKey.bCtrl);
		Before->SetBoolField(TEXT("shift"), Selector->SelectedKey.bShift);
		Before->SetBoolField(TEXT("alt"), Selector->SelectedKey.bAlt);
		Before->SetBoolField(TEXT("cmd"), Selector->SelectedKey.bCmd);
		Payload->SetObjectField(TEXT("selected_key_before"), Before);
		Selector->SetSelectedKey(Chord);
		TSharedPtr<FJsonObject> After = MakeShared<FJsonObject>();
		After->SetStringField(TEXT("key"), Selector->SelectedKey.Key.GetFName().ToString());
		After->SetBoolField(TEXT("ctrl"), Selector->SelectedKey.bCtrl);
		After->SetBoolField(TEXT("shift"), Selector->SelectedKey.bShift);
		After->SetBoolField(TEXT("alt"), Selector->SelectedKey.bAlt);
		After->SetBoolField(TEXT("cmd"), Selector->SelectedKey.bCmd);
		Payload->SetObjectField(TEXT("selected_key_after"), After);
		Applied.Add(MakeShared<FJsonValueString>(TEXT("input_key")));
	}

	if (bHasOptionsAdd || bHasOptionsRemove || bHasOptionsClear)
	{
		UComboBoxString* Combo = Cast<UComboBoxString>(Target);
		if (!Combo)
		{
			return NotSupported(TEXT("options_add"), {TEXT("selected_option"), TEXT("selected_index"), TEXT("visibility"), TEXT("is_enabled"), TEXT("properties")});
		}
		auto ReadOptions = [&Params](const TCHAR* Key, TArray<FString>& OutOptions) -> FUnrealMCPResult
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Params.IsValid() || !Params->TryGetArrayField(Key, Values) || !Values || Values->Num() == 0)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), FString::Printf(TEXT("%s must be a non-empty array"), Key));
			}
			if (Values->Num() > 64)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), FString::Printf(TEXT("%s has more than 64 entries"), Key));
			}
			for (int32 Index = 0; Index < Values->Num(); ++Index)
			{
				FString Option;
				if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetString(Option) || Option.IsEmpty())
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("%s[%d] must be a non-empty string"), Key, Index));
				}
				OutOptions.Add(Option);
			}
			return FUnrealMCPResult::Ok();
		};
		TArray<FString> AddOptions;
		TArray<FString> RemoveOptions;
		if (bHasOptionsAdd)
		{
			const FUnrealMCPResult AddResult = ReadOptions(TEXT("options_add"), AddOptions);
			if (!AddResult.bOk)
			{
				return AddResult;
			}
		}
		if (bHasOptionsRemove)
		{
			const FUnrealMCPResult RemoveResult = ReadOptions(TEXT("options_remove"), RemoveOptions);
			if (!RemoveResult.bOk)
			{
				return RemoveResult;
			}
		}
		bool bClearOptions = false;
		if (bHasOptionsClear && !Params->TryGetBoolField(TEXT("options_clear"), bClearOptions))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("options_clear must be a bool"));
		}
		Payload->SetNumberField(TEXT("option_count_before"), Combo->GetOptionCount());
		Payload->SetStringField(TEXT("selected_option_before"), Combo->GetSelectedOption());
		if (bHasOptionsClear && bClearOptions)
		{
			Combo->ClearOptions();
			Applied.Add(MakeShared<FJsonValueString>(TEXT("options_clear")));
		}
		for (const FString& Option : RemoveOptions)
		{
			Combo->RemoveOption(Option);
		}
		if (RemoveOptions.Num() > 0)
		{
			Applied.Add(MakeShared<FJsonValueString>(TEXT("options_remove")));
		}
		for (const FString& Option : AddOptions)
		{
			Combo->AddOption(Option);
		}
		if (AddOptions.Num() > 0)
		{
			Applied.Add(MakeShared<FJsonValueString>(TEXT("options_add")));
		}
		Combo->RefreshOptions();
		Payload->SetNumberField(TEXT("option_count_after"), Combo->GetOptionCount());
		Payload->SetStringField(TEXT("selected_option_after"), Combo->GetSelectedOption());
	}

	if (bHasRenderOpacity)
	{
		double Opacity = 0.0;
		if (!Params->TryGetNumberField(TEXT("render_opacity"), Opacity)
			|| !FMath::IsFinite(Opacity) || Opacity < 0.0 || Opacity > 1.0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("render_opacity"));
			Details->SetNumberField(TEXT("min"), 0.0);
			Details->SetNumberField(TEXT("max"), 1.0);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("render_opacity must be a number from 0 to 1"),
				Details);
		}
		Payload->SetNumberField(TEXT("render_opacity_before"), Target->GetRenderOpacity());
		Target->SetRenderOpacity(static_cast<float>(Opacity));
		Payload->SetNumberField(TEXT("render_opacity_after"), Target->GetRenderOpacity());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("render_opacity")));
	}

	auto ReadVector2 = [&Params](const TCHAR* Field, FVector2D& OutValue, FUnrealMCPResult& OutError)
	{
		const TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::GetObjectParam(Params, Field);
		double X = 0.0;
		double Y = 0.0;
		if (!Json.IsValid()
			|| !Json->TryGetNumberField(TEXT("x"), X)
			|| !Json->TryGetNumberField(TEXT("y"), Y)
			|| !FMath::IsFinite(X)
			|| !FMath::IsFinite(Y))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Field);
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("x")), MakeShared<FJsonValueString>(TEXT("y"))});
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be an object with numeric x and y"), Field),
				Details);
			return false;
		}
		OutValue = FVector2D(X, Y);
		return true;
	};

	if (bHasRenderScale)
	{
		FVector2D Scale = FVector2D::UnitVector;
		FUnrealMCPResult ReadError;
		if (!ReadVector2(TEXT("render_scale"), Scale, ReadError))
		{
			return ReadError;
		}
		Payload->SetObjectField(TEXT("render_scale_before"), FUnrealMCPUtils::Vector2ToJson(Target->RenderTransform.Scale));
		Target->SetRenderScale(Scale);
		Payload->SetObjectField(TEXT("render_scale_after"), FUnrealMCPUtils::Vector2ToJson(Target->RenderTransform.Scale));
		Applied.Add(MakeShared<FJsonValueString>(TEXT("render_scale")));
	}

	if (bHasRenderAngle)
	{
		double Angle = 0.0;
		if (!Params->TryGetNumberField(TEXT("render_angle"), Angle) || !FMath::IsFinite(Angle))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("render_angle"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("render_angle must be a finite number of degrees"),
				Details);
		}
		Payload->SetNumberField(TEXT("render_angle_before"), Target->GetRenderTransformAngle());
		Target->SetRenderTransformAngle(static_cast<float>(Angle));
		Payload->SetNumberField(TEXT("render_angle_after"), Target->GetRenderTransformAngle());
		Applied.Add(MakeShared<FJsonValueString>(TEXT("render_angle")));
	}

	if (bHasRenderPivot)
	{
		FVector2D Pivot = FVector2D(0.5f, 0.5f);
		FUnrealMCPResult ReadError;
		if (!ReadVector2(TEXT("render_pivot"), Pivot, ReadError))
		{
			return ReadError;
		}
		Payload->SetObjectField(TEXT("render_pivot_before"), FUnrealMCPUtils::Vector2ToJson(Target->RenderTransformPivot));
		Target->SetRenderTransformPivot(Pivot);
		Payload->SetObjectField(TEXT("render_pivot_after"), FUnrealMCPUtils::Vector2ToJson(Target->RenderTransformPivot));
		Applied.Add(MakeShared<FJsonValueString>(TEXT("render_pivot")));
	}

	if (bHasColorAndOpacity)
	{
		const TSharedPtr<FJsonObject> ColorJson = FUnrealMCPUtils::GetObjectParam(Params, TEXT("color_and_opacity"));
		double R = 0.0;
		double G = 0.0;
		double B = 0.0;
		double A = 1.0;
		bool bColorValid = ColorJson.IsValid()
			&& ColorJson->TryGetNumberField(TEXT("r"), R)
			&& ColorJson->TryGetNumberField(TEXT("g"), G)
			&& ColorJson->TryGetNumberField(TEXT("b"), B);
		if (bColorValid && !ColorJson->TryGetNumberField(TEXT("a"), A))
		{
			A = 1.0;
		}
		const double Components[] = {R, G, B, A};
		for (const double Component : Components)
		{
			bColorValid = bColorValid
				&& FMath::IsFinite(Component)
				&& Component >= 0.0
				&& Component <= 1.0;
		}
		if (!bColorValid)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("color_and_opacity"));
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("r")),
				 MakeShared<FJsonValueString>(TEXT("g")),
				 MakeShared<FJsonValueString>(TEXT("b")),
				 MakeShared<FJsonValueString>(TEXT("a"))});
			Details->SetNumberField(TEXT("min"), 0.0);
			Details->SetNumberField(TEXT("max"), 1.0);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("color_and_opacity must have numeric r, g, and b and an optional a from 0 to 1"),
				Details);
		}
		const FLinearColor Color(
			static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		if (UImage* Image = Cast<UImage>(Target))
		{
			Payload->SetObjectField(
				TEXT("color_and_opacity_before"), FUnrealMCPUtils::ColorToJson(Image->ColorAndOpacity));
			Image->SetColorAndOpacity(Color);
			Payload->SetObjectField(
				TEXT("color_and_opacity_after"), FUnrealMCPUtils::ColorToJson(Image->ColorAndOpacity));
		}
		else if (UTextBlock* TextBlock = Cast<UTextBlock>(Target))
		{
			Payload->SetObjectField(
				TEXT("color_and_opacity_before"),
				FUnrealMCPUtils::ColorToJson(TextBlock->ColorAndOpacity.GetSpecifiedColor()));
			TextBlock->SetColorAndOpacity(FSlateColor(Color));
			Payload->SetObjectField(
				TEXT("color_and_opacity_after"),
				FUnrealMCPUtils::ColorToJson(TextBlock->ColorAndOpacity.GetSpecifiedColor()));
		}
		else if (UButton* ButtonWidget = Cast<UButton>(Target))
		{
			Payload->SetObjectField(
				TEXT("color_and_opacity_before"), FUnrealMCPUtils::ColorToJson(ButtonWidget->ColorAndOpacity));
			ButtonWidget->SetColorAndOpacity(Color);
			Payload->SetObjectField(
				TEXT("color_and_opacity_after"), FUnrealMCPUtils::ColorToJson(ButtonWidget->ColorAndOpacity));
		}
		else if (URichTextBlock* RichText = Cast<URichTextBlock>(Target))
		{
			Payload->SetObjectField(
				TEXT("color_and_opacity_before"),
				FUnrealMCPUtils::ColorToJson(
					RichText->GetDefaultTextStyle().ColorAndOpacity.GetSpecifiedColor()));
			RichText->SetDefaultColorAndOpacity(FSlateColor(Color));
			Payload->SetObjectField(
				TEXT("color_and_opacity_after"),
				FUnrealMCPUtils::ColorToJson(
					RichText->GetDefaultTextStyle().ColorAndOpacity.GetSpecifiedColor()));
		}
		else
		{
			return NotSupported(TEXT("color_and_opacity"), CommonFields);
		}
		Applied.Add(MakeShared<FJsonValueString>(TEXT("color_and_opacity")));
	}

	if (bHasImageTexture || bHasImageMaterial)
	{
		if (bHasImageTexture && bHasImageMaterial)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("image_material"));
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("image_texture")),
				 MakeShared<FJsonValueString>(TEXT("image_material"))});
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("image_texture and image_material cannot be combined"),
				Details);
		}
		const TCHAR* Field = bHasImageTexture ? TEXT("image_texture") : TEXT("image_material");
		UImage* Image = Cast<UImage>(Target);
		if (!Image)
		{
			return NotSupported(Field, CommonFields);
		}
		FString AssetPath;
		if (!Params->TryGetStringField(Field, AssetPath) || AssetPath.IsEmpty())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Field);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be an asset path"), Field),
				Details);
		}
		UObject* Resource = nullptr;
		if (bHasImageTexture)
		{
			UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *AssetPath);
			if (Texture)
			{
				Image->SetBrushFromTexture(Texture, false);
				Resource = Texture;
			}
		}
		else
		{
			UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *AssetPath);
			if (Material)
			{
				Image->SetBrushFromMaterial(Material);
				Resource = Material;
			}
		}
		if (!Resource)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Field);
			Details->SetStringField(TEXT("asset"), AssetPath);
			return FUnrealMCPResult::Error(
				TEXT("AssetNotFound"),
				FString::Printf(TEXT("No asset at '%s'"), *AssetPath),
				Details);
		}
		const UObject* BrushResource = Image->Brush.GetResourceObject();
		Payload->SetStringField(
			TEXT("brush_resource"), BrushResource ? BrushResource->GetPathName() : FString());
		Payload->SetBoolField(TEXT("brush_from_texture"), BrushResource && BrushResource->IsA<UTexture2D>());
		Applied.Add(MakeShared<FJsonValueString>(Field));
	}

	if (bHasTextCommit)
	{
		bool bCommit = false;
		if (!Params->TryGetBoolField(TEXT("text_commit"), bCommit))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("text_commit"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("text_commit must be a bool"), Details);
		}
		if (bCommit)
		{
			FText CurrentText;
			if (UEditableText* EditableText = Cast<UEditableText>(Target))
			{
				CurrentText = EditableText->GetText();
				EditableText->OnTextCommitted.Broadcast(CurrentText, ETextCommit::OnEnter);
			}
			else if (UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Target))
			{
				CurrentText = EditableBox->GetText();
				EditableBox->OnTextCommitted.Broadcast(CurrentText, ETextCommit::OnEnter);
			}
			else if (UMultiLineEditableTextBox* MultiLine = Cast<UMultiLineEditableTextBox>(Target))
			{
				CurrentText = MultiLine->GetText();
				MultiLine->OnTextCommitted.Broadcast(CurrentText, ETextCommit::OnEnter);
			}
			else
			{
				return NotSupported(TEXT("text_commit"), CommonFields);
			}
			Payload->SetStringField(TEXT("text_committed_value"), CurrentText.ToString());
			Applied.Add(MakeShared<FJsonValueString>(TEXT("text_commit")));
			Broadcasted.Add(MakeShared<FJsonValueString>(TEXT("text_commit")));
		}
		Payload->SetBoolField(TEXT("text_committed"), bCommit);
	}

	if (Properties.IsValid())
	{
		FString Error;
		TArray<FString> PropertyApplied;
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Target, Properties, Error, &PropertyApplied))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
		for (const FString& AppliedName : PropertyApplied)
		{
			Applied.Add(MakeShared<FJsonValueString>(AppliedName));
		}
	}

	if (bHasMaterialParameters)
	{
		TSharedPtr<FJsonObject> MaterialReadback;
		TArray<TSharedPtr<FJsonValue>> MaterialApplied;
		FString MaterialCode;
		FString MaterialMessage;
		TSharedPtr<FJsonObject> MaterialDetails;
		if (!_PieHandler::ApplyRuntimeMaterialParameters(
				Target,
				Params,
				MaterialReadback,
				MaterialApplied,
				MaterialCode,
				MaterialMessage,
				MaterialDetails))
		{
			return FUnrealMCPResult::Error(MaterialCode, MaterialMessage, MaterialDetails);
		}
		Payload->SetObjectField(TEXT("material_parameters_readback"), MaterialReadback);
		for (const TSharedPtr<FJsonValue>& Value : MaterialApplied)
		{
			Applied.Add(Value);
		}
	}

	if (bHasStyle)
	{
		TSharedPtr<FJsonObject> StyleReadback;
		TArray<TSharedPtr<FJsonValue>> StyleApplied;
		FString StyleCode;
		FString StyleMessage;
		TSharedPtr<FJsonObject> StyleDetails;
		const TSharedPtr<FJsonObject> Style =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("style"));
		if (!_PieHandler::ApplyRuntimeStyle(
				Target,
				Style,
				StyleReadback,
				StyleApplied,
				StyleCode,
				StyleMessage,
				StyleDetails))
		{
			return FUnrealMCPResult::Error(StyleCode, StyleMessage, StyleDetails);
		}
		Payload->SetObjectField(TEXT("style_readback"), StyleReadback);
		for (const TSharedPtr<FJsonValue>& Value : StyleApplied)
		{
			Applied.Add(Value);
		}
	}

	Payload->SetArrayField(TEXT("applied"), Applied);
	Payload->SetArrayField(TEXT("broadcasted"), Broadcasted);
	Payload->SetArrayField(TEXT("clamped"), Clamped);
	if (bHasText || bHasChecked || bHasValue || bHasPercent || bHasEnabled)
	{
		Payload->SetStringField(
			TEXT("binding_overwritten_hint"),
			TEXT("Bound widget values may be refreshed by the game on the next tick; read back in the same frame window."));
	}
	return FUnrealMCPResult::Ok(Payload);
}
