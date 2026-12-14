// Split from UnrealMCPWidgetHandler.cpp. Method definitions for designer layout reports; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetLayoutReport(
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const double StartedAt = FPlatformTime::Seconds();
	int32 Width = 1280;
	int32 Height = 720;
	int32 MaxWidgets = 500;
	int32 MaxNesting = 1;
	int32 EntryPreviewCount = 3;
	int32 Offset = 0;
	int32 Limit = 0;
	double MaxSeconds = 5.0;
	FUnrealMCPResult RangeError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("width"), 1280, 1, 8192, Width, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("height"), 720, 1, 8192, Height, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_widgets"), 500, 1, 2000, MaxWidgets, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nesting"), 1, 1, 8, MaxNesting, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("entry_preview_count"), 3, 1, 20, EntryPreviewCount, RangeError)
		|| !FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.0, 120.0, MaxSeconds, RangeError)
		|| !FUnrealMCPUtils::ReadPage(Params, 0, 2000, Offset, Limit, RangeError))
	{
		return RangeError;
	}
	const double DeadlineSeconds = StartedAt + MaxSeconds;
	const bool bExpandNested =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("expand_nested"), false);
	const bool bIncludeListEntries =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_list_entries"), false);
	const bool bIncludeEntryPreview =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_entry_preview"), false);
	const bool bIncludeClassHistogram =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_class_histogram"), false);
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("fields"), _WidgetHandler::LayoutReportFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const FString RequestedWidget =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	FMargin SafeAreaMargin;
	bool bHasSafeArea = false;
	if (!_WidgetHandler::ReadSafeAreaOverride(
			Params, Width, Height, SafeAreaMargin, bHasSafeArea, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_WidgetHandler::FUserSafeZoneGuard SafeZoneGuard(
		bHasSafeArea ? &SafeAreaMargin : nullptr);
	if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized())
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}
	UWorld* World = FUnrealMCPUtils::GetEditorWorld(Error);
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), Error);
	}
	UClass* GeneratedClass = WidgetBlueprint->GeneratedClass;
	if (!GeneratedClass || !GeneratedClass->IsChildOf(UUserWidget::StaticClass()))
	{
		const FUnrealMCPResult Compiled = _WidgetHandler::CompileForDesigner(WidgetBlueprint);
		if (!Compiled.bOk)
		{
			return Compiled;
		}
		GeneratedClass = WidgetBlueprint->GeneratedClass;
	}
	if (!GeneratedClass || !GeneratedClass->IsChildOf(UUserWidget::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("CompileFailed"), TEXT("Widget Blueprint did not produce a generated class"));
	}
	UPackage* WorldPackage = World->GetOutermost();
	const bool bWorldWasDirty = WorldPackage && WorldPackage->IsDirty();
	UUserWidget* UserWidget =
		NewObject<UUserWidget>(World, GeneratedClass, NAME_None, RF_Transient);
	struct FReleaseWidget
	{
		UUserWidget* Widget = nullptr;
		UPackage* Package = nullptr;
		bool bWasDirty = false;

		~FReleaseWidget()
		{
			if (Widget)
			{
				Widget->Rename(
					nullptr,
					GetTransientPackage(),
					REN_DontCreateRedirectors | REN_DoNotDirty | REN_ForceNoResetLoaders);
				Widget->MarkPendingKill();
			}
			if (Package && !bWasDirty)
			{
				Package->ClearDirtyFlag();
			}
		}
	} Release;
	Release.Widget = UserWidget;
	Release.Package = WorldPackage;
	Release.bWasDirty = bWorldWasDirty;
	if (!UserWidget)
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureFailed"), TEXT("Failed to create a widget instance"));
	}
	const EWidgetDesignFlags DesignFlags =
		EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct;
	UserWidget->SetDesignerFlags(DesignFlags);
	UserWidget->Initialize();
	if (UserWidget->WidgetTree)
	{
		UserWidget->WidgetTree->ForEachWidgetAndDescendants([DesignFlags](UWidget* Child)
		{
			if (Child)
			{
				Child->SetDesignerFlags(DesignFlags);
			}
		});
	}
	UserWidget->SetDesignerFlags(DesignFlags);
	TSharedRef<SWidget> Content = UserWidget->TakeWidget();
	TSharedRef<SWidget> Root = SNew(SBox)
		.WidthOverride(static_cast<float>(Width))
		.HeightOverride(static_cast<float>(Height))
		[
			Content
		];
	Root->SlatePrepass(1.f);

	TArray<_WidgetHandler::FDesignerRow> AllRows;
	bool bScanTruncated = false;
	FString StoppedReason;
	{
		int32 Walked = 0;
		_WidgetHandler::WalkDesignerWidgetsFrom(
			UserWidget->WidgetTree ? UserWidget->WidgetTree->RootWidget : nullptr,
			nullptr,
			FString(),
			0,
			bExpandNested,
			MaxNesting,
			MaxWidgets,
			WidgetBlueprint->GetPathName(),
			AllRows,
			Walked,
			bScanTruncated,
			StoppedReason,
			DeadlineSeconds);
	}
	if (!UserWidget->WidgetTree || !UserWidget->WidgetTree->RootWidget)
	{
		return FUnrealMCPResult::Error(
			TEXT("EmptyTree"),
			FString::Printf(TEXT("'%s' has no widgets"), *WidgetBlueprint->GetName()));
	}

	UWidget* StartWidget = nullptr;
	FString StartTreePath;
	if (!RequestedWidget.IsEmpty())
	{
		bool bFound = false;
		_WidgetHandler::FDesignerRow Resolved;
		for (const _WidgetHandler::FDesignerRow& Row : AllRows)
		{
			if (!Row.Widget)
			{
				continue;
			}
			if (Row.TreePath.Equals(RequestedWidget, ESearchCase::IgnoreCase)
				|| Row.Widget->GetPathName().Equals(RequestedWidget, ESearchCase::IgnoreCase))
			{
				Resolved = Row;
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			for (const _WidgetHandler::FDesignerRow& Row : AllRows)
			{
				if (Row.Widget && Row.Widget->GetName().Equals(RequestedWidget, ESearchCase::IgnoreCase))
				{
					Resolved = Row;
					bFound = true;
					break;
				}
			}
		}
		if (!bFound)
		{
			TArray<FString> Candidates;
			for (const _WidgetHandler::FDesignerRow& Row : AllRows)
			{
				if (Row.Widget && Candidates.Num() < 8)
				{
					Candidates.Add(Row.Widget->GetName());
				}
			}
			return FUnrealMCPResult::Error(
				TEXT("WidgetNotFound"),
				FString::Printf(TEXT("No widget named '%s'"), *RequestedWidget),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("widget"),
					RequestedWidget,
					FUnrealMCPUtils::SuggestNameMatches(Candidates, RequestedWidget, 5)));
		}
		StartWidget = Resolved.Widget;
		StartTreePath = Resolved.TreePath;
		const FString SubtreePrefix = StartTreePath + TEXT("/");
		TArray<_WidgetHandler::FDesignerRow> FilteredRows;
		FilteredRows.Reserve(AllRows.Num());
		for (const _WidgetHandler::FDesignerRow& Row : AllRows)
		{
			if (Row.Widget == StartWidget || Row.TreePath.StartsWith(SubtreePrefix))
			{
				FilteredRows.Add(Row);
			}
		}
		AllRows = MoveTemp(FilteredRows);
	}

	if (bIncludeListEntries)
	{
		bool bRegenerated = false;
		for (const _WidgetHandler::FDesignerRow& Row : AllRows)
		{
			if (UListView* List = Cast<UListView>(Row.Widget))
			{
				List->RegenerateAllEntries();
				bRegenerated = true;
			}
		}
		if (bRegenerated)
		{
			Root->SlatePrepass(1.f);
		}
	}

	TMap<const SWidget*, FGeometry> GeometryMap;
	_WidgetHandler::CollectArrangedGeometry(
		Root,
		FGeometry(FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D(Width, Height), 1.f),
		GeometryMap);

	auto WidgetText = [](UWidget* Widget, FString& OutText, FString& OutHint)
	{
		OutText.Reset();
		OutHint.Reset();
		if (const UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
		{
			OutText = TextBlock->GetText().ToString();
		}
		else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
		{
			OutText = RichText->GetText().ToString();
		}
		else if (const UEditableText* EditableText = Cast<UEditableText>(Widget))
		{
			OutText = EditableText->GetText().ToString();
			OutHint = EditableText->HintText.ToString();
		}
		else if (const UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Widget))
		{
			OutText = EditableBox->GetText().ToString();
			OutHint = EditableBox->HintText.ToString();
		}
		else if (const UMultiLineEditableTextBox* MultiLineBox = Cast<UMultiLineEditableTextBox>(Widget))
		{
			OutText = MultiLineBox->GetText().ToString();
			OutHint = MultiLineBox->GetHintText().ToString();
		}
		else if (const UMultiLineEditableText* MultiLineText = Cast<UMultiLineEditableText>(Widget))
		{
			OutText = MultiLineText->GetText().ToString();
			OutHint = MultiLineText->GetHintText().ToString();
		}
	};

	int32 NestedCount = 0;
	int32 HiddenCount = 0;
	int32 CollapsedCount = 0;
	int32 OverflowCount = 0;
	int32 TextOverflowCount = 0;
	int32 ListCount = 0;
	int32 ListEntryCount = 0;
	TMap<FString, int32> ClassCounts;

	auto AppendRowJson = [&](const _WidgetHandler::FDesignerRow& Row,
		TArray<TSharedPtr<FJsonObject>>& OutRows)
	{
		UWidget* Widget = Row.Widget;
		if (!Widget)
		{
			return;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Widget->GetName());
		Json->SetStringField(
			TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		Json->SetStringField(TEXT("path"), Widget->GetPathName());
		Json->SetStringField(TEXT("tree_path"), Row.TreePath);
		Json->SetStringField(TEXT("parent"), Row.Parent ? Row.Parent->GetName() : FString());
		Json->SetStringField(TEXT("owner"), Row.Owner);
		Json->SetBoolField(TEXT("nested"), Row.bNested);
		Json->SetNumberField(TEXT("depth"), Row.Depth);
		Json->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
		const FString Visibility = _WidgetHandler::VisibilityName(Widget->GetVisibility());
		Json->SetStringField(TEXT("visibility"), Visibility);
		if (Row.bNested)
		{
			++NestedCount;
		}
		if (Visibility == TEXT("hidden"))
		{
			++HiddenCount;
		}
		else if (Visibility == TEXT("collapsed"))
		{
			++CollapsedCount;
		}

		FVector2D DesiredSize = FVector2D::ZeroVector;
		FVector2D ActualSize = FVector2D::ZeroVector;
		FVector2D Position = FVector2D::ZeroVector;
		FString GeometrySource = TEXT("none");
		if (const TSharedPtr<SWidget> Cached = Widget->GetCachedWidget())
		{
			DesiredSize = Cached->GetDesiredSize();
			if (const FGeometry* Geometry = GeometryMap.Find(Cached.Get()))
			{
				ActualSize = Geometry->GetLocalSize();
				Position = Geometry->GetAbsolutePosition();
				GeometrySource = TEXT("cached");
			}
			else if (DesiredSize.X > 0.0 || DesiredSize.Y > 0.0)
			{
				GeometrySource = TEXT("desired");
			}
		}
		TSharedPtr<FJsonObject> DesiredJson = MakeShared<FJsonObject>();
		DesiredJson->SetNumberField(TEXT("x"), DesiredSize.X);
		DesiredJson->SetNumberField(TEXT("y"), DesiredSize.Y);
		Json->SetObjectField(TEXT("desired_size"), DesiredJson);
		TSharedPtr<FJsonObject> ActualJson = MakeShared<FJsonObject>();
		ActualJson->SetNumberField(TEXT("x"), ActualSize.X);
		ActualJson->SetNumberField(TEXT("y"), ActualSize.Y);
		Json->SetObjectField(TEXT("actual_size"), ActualJson);
		TSharedPtr<FJsonObject> PositionJson = MakeShared<FJsonObject>();
		PositionJson->SetNumberField(TEXT("x"), Position.X);
		PositionJson->SetNumberField(TEXT("y"), Position.Y);
		Json->SetObjectField(TEXT("position"), PositionJson);
		Json->SetStringField(TEXT("geometry_source"), GeometrySource);
		const bool bOverflow =
			DesiredSize.X > ActualSize.X + 0.5 || DesiredSize.Y > ActualSize.Y + 0.5;
		Json->SetBoolField(TEXT("overflow"), bOverflow);
		if (bOverflow)
		{
			++OverflowCount;
		}

		FString Text;
		FString Hint;
		WidgetText(Widget, Text, Hint);
		const FString PrimaryText = !Text.IsEmpty() ? Text : Hint;
		if (!Text.IsEmpty())
		{
			Json->SetStringField(TEXT("text"), Text);
		}
		if (!Hint.IsEmpty())
		{
			Json->SetStringField(TEXT("hint"), Hint);
		}
		if (!PrimaryText.IsEmpty())
		{
			Json->SetStringField(
				TEXT("text_kind"), Text.IsEmpty() ? TEXT("hint") : TEXT("text"));
		}
		const bool bTextOverflow = bOverflow && !PrimaryText.IsEmpty();
		Json->SetBoolField(TEXT("text_overflow"), bTextOverflow);
		if (bTextOverflow)
		{
			++TextOverflowCount;
		}

		if (Widget->Slot)
		{
			Json->SetStringField(
				TEXT("slot_class"),
				Widget->Slot->GetClass() ? Widget->Slot->GetClass()->GetName() : FString());
			const TSharedPtr<FJsonObject> SlotLayout =
				_WidgetLayoutHandler::BuildSlotLayoutJson(Widget->Slot);
			if (SlotLayout.IsValid())
			{
				Json->SetObjectField(TEXT("slot_layout"), SlotLayout);
			}
		}

		const TSharedPtr<FJsonObject> ListJson = _WidgetHandler::ListViewInfoToJson(Widget);
		if (ListJson.IsValid())
		{
			Json->SetObjectField(TEXT("list"), ListJson);
			++ListCount;
		}
		const TSharedPtr<FJsonObject> EntryBoxJson = _WidgetHandler::DynamicEntryBoxInfoToJson(Widget);
		if (EntryBoxJson.IsValid())
		{
			Json->SetObjectField(TEXT("dynamic_entry_box"), EntryBoxJson);
		}
		if (!Row.ListEntryOf.IsEmpty())
		{
			Json->SetStringField(TEXT("list_entry_of"), Row.ListEntryOf);
			Json->SetNumberField(TEXT("list_entry_index"), Row.ListEntryIndex);
			if (Row.ListItemIndex != INDEX_NONE)
			{
				Json->SetNumberField(TEXT("list_item_index"), Row.ListItemIndex);
			}
		}

		if (bIncludeClassHistogram && Widget->GetClass())
		{
			++ClassCounts.FindOrAdd(Widget->GetClass()->GetName());
		}
		OutRows.Add(Json);
	};

	TArray<TSharedPtr<FJsonObject>> RowJson;
	RowJson.Reserve(AllRows.Num());
	for (const _WidgetHandler::FDesignerRow& Row : AllRows)
	{
		AppendRowJson(Row, RowJson);
	}

	if (bIncludeListEntries && !bScanTruncated)
	{
		TArray<_WidgetHandler::FDesignerRow> EntryRows;
		int32 Remaining = MaxWidgets - AllRows.Num();
		for (const _WidgetHandler::FDesignerRow& Row : AllRows)
		{
			UListView* List = Cast<UListView>(Row.Widget);
			if (!List || Remaining <= 0)
			{
				continue;
			}
			const TArray<UUserWidget*>& Displayed = List->GetDisplayedEntryWidgets();
			for (int32 EntryIndex = 0; EntryIndex < Displayed.Num(); ++EntryIndex)
			{
				UUserWidget* Entry = Displayed[EntryIndex];
				if (!Entry || Remaining <= 0)
				{
					continue;
				}
				int32 ItemIndex = INDEX_NONE;
				if (IUserObjectListEntry* EntryInterface = Cast<IUserObjectListEntry>(Entry))
				{
					if (UObject* Item = EntryInterface->GetListItem<UObject>())
					{
						ItemIndex = List->GetListItems().IndexOfByKey(Item);
					}
				}
				UWidgetBlueprint* EntryBlueprint = FUnrealMCPUtils::GetUserWidgetBlueprint(Entry);
				const FString EntryOwner = EntryBlueprint
					? EntryBlueprint->GetPathName()
					: (Entry->GetClass() ? Entry->GetClass()->GetPathName() : Row.Owner);
				const FString EntryPrefix = Row.TreePath
					+ TEXT("[")
					+ FString::FromInt(EntryIndex)
					+ TEXT("]");
				TArray<_WidgetHandler::FDesignerRow> SubRows;
				bool bSubTruncated = false;
				FString SubStopped;
				int32 SubCount = 0;
				_WidgetHandler::WalkDesignerWidgetsFrom(
					Entry,
					Row.Widget,
					Row.TreePath,
					Row.Depth + 1,
					true,
					1,
					Remaining,
					EntryOwner,
					SubRows,
					SubCount,
					bSubTruncated,
					SubStopped,
					DeadlineSeconds);
				if (bSubTruncated)
				{
					bScanTruncated = true;
					StoppedReason = SubStopped;
				}
				const FString EntryBase = Row.TreePath + TEXT("/") + Entry->GetName();
				for (_WidgetHandler::FDesignerRow& SubRow : SubRows)
				{
					if (SubRow.TreePath.Equals(EntryBase))
					{
						SubRow.TreePath = EntryPrefix;
					}
					else if (SubRow.TreePath.StartsWith(EntryBase + TEXT("/")))
					{
						SubRow.TreePath = EntryPrefix + SubRow.TreePath.RightChop(EntryBase.Len());
					}
					SubRow.ListEntryOf = Row.TreePath;
					SubRow.ListEntryIndex = EntryIndex;
					SubRow.ListItemIndex = ItemIndex;
					EntryRows.Add(SubRow);
				}
				++ListEntryCount;
				Remaining -= SubRows.Num();
			}
		}
		for (const _WidgetHandler::FDesignerRow& Row : EntryRows)
		{
			AppendRowJson(Row, RowJson);
		}
	}

	TArray<TSharedPtr<FJsonValue>> EntryPreviews;
	if (bIncludeEntryPreview && !bScanTruncated)
	{
		TFunction<TSharedPtr<FJsonObject>(UWidget*, int32)> BuildTemplateNode;
		BuildTemplateNode = [&BuildTemplateNode](UWidget* Widget, int32 Depth)
			-> TSharedPtr<FJsonObject>
		{
			if (!Widget)
			{
				return nullptr;
			}
			TSharedPtr<FJsonObject> Node = MakeShared<FJsonObject>();
			Node->SetStringField(TEXT("name"), Widget->GetName());
			Node->SetStringField(
				TEXT("class"),
				Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
			Node->SetStringField(
				TEXT("visibility"), _WidgetHandler::VisibilityName(Widget->GetVisibility()));
			Node->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
			Node->SetNumberField(TEXT("depth"), Depth);
			TArray<TSharedPtr<FJsonValue>> Children;
			if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
			{
				TArray<FName> SlotNames;
				NamedSlotHost->GetSlotNames(SlotNames);
				for (const FName& SlotName : SlotNames)
				{
					if (UWidget* SlotContent = NamedSlotHost->GetContentForSlot(SlotName))
					{
						Children.Add(MakeShared<FJsonValueObject>(
							BuildTemplateNode(SlotContent, Depth + 1)));
					}
				}
			}
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 ChildIndex = 0; ChildIndex < Panel->GetChildrenCount(); ++ChildIndex)
				{
					if (UWidget* Child = Panel->GetChildAt(ChildIndex))
					{
						Children.Add(MakeShared<FJsonValueObject>(
							BuildTemplateNode(Child, Depth + 1)));
					}
				}
			}
			Node->SetArrayField(TEXT("children"), Children);
			return Node;
		};

		for (const _WidgetHandler::FDesignerRow& Row : AllRows)
		{
			UClass* EntryClass = nullptr;
			if (const UListViewBase* ListBase = Cast<UListViewBase>(Row.Widget))
			{
				EntryClass = ListBase->GetEntryWidgetClass();
			}
			else if (const UDynamicEntryBox* EntryBox = Cast<UDynamicEntryBox>(Row.Widget))
			{
				EntryClass = EntryBox->GetEntryWidgetClass();
			}
			if (!EntryClass)
			{
				continue;
			}
			UWidgetBlueprint* EntryBlueprint = EntryClass
				? Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(EntryClass))
				: nullptr;
			UWidget* TemplateRoot =
				EntryBlueprint && EntryBlueprint->WidgetTree
					? EntryBlueprint->WidgetTree->RootWidget
					: nullptr;
			TSharedPtr<FJsonObject> Preview = MakeShared<FJsonObject>();
			Preview->SetStringField(TEXT("list"), Row.TreePath);
			Preview->SetStringField(
				TEXT("list_class"),
				Row.Widget->GetClass() ? Row.Widget->GetClass()->GetName() : FString());
			Preview->SetStringField(
				TEXT("entry_widget_class"),
				EntryClass ? EntryClass->GetPathName() : FString());
			Preview->SetBoolField(TEXT("template_found"), TemplateRoot != nullptr);
			Preview->SetBoolField(TEXT("entries_generated"), false);
			Preview->SetStringField(TEXT("position_source"), TEXT("template_only"));
			Preview->SetNumberField(TEXT("preview_count"), EntryPreviewCount);
			TArray<TSharedPtr<FJsonValue>> Templates;
			for (int32 PreviewIndex = 0; PreviewIndex < EntryPreviewCount && TemplateRoot;
				++PreviewIndex)
			{
				TSharedPtr<FJsonObject> Template = BuildTemplateNode(TemplateRoot, 0);
				Template->SetNumberField(TEXT("preview_index"), PreviewIndex);
				Template->SetStringField(TEXT("list"), Row.TreePath);
				Templates.Add(MakeShared<FJsonValueObject>(Template));
			}
			Preview->SetArrayField(TEXT("templates"), Templates);
			EntryPreviews.Add(MakeShared<FJsonValueObject>(Preview));
		}
	}

	const int32 TotalRows = RowJson.Num();
	TArray<TSharedPtr<FJsonValue>> Page;
	const int32 Start = FMath::Clamp(Offset, 0, TotalRows);
	const int32 End = Limit > 0 ? FMath::Min(TotalRows, Start + Limit) : TotalRows;
	for (int32 RowIndex = Start; RowIndex < End; ++RowIndex)
	{
		TSharedPtr<FJsonObject> Row = RowJson[RowIndex];
		if (Fields.Fields.Num() > 0 && !Fields.bAll)
		{
			Row = FUnrealMCPUtils::ProjectObject(Row, Fields);
		}
		Page.Add(MakeShared<FJsonValueObject>(Row));
	}
	const bool bPageTruncated = End < TotalRows;

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetNumberField(TEXT("width"), Width);
	Payload->SetNumberField(TEXT("height"), Height);
	Payload->SetNumberField(TEXT("max_seconds"), MaxSeconds);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetNumberField(TEXT("total"), TotalRows);
	Payload->SetNumberField(TEXT("widgets_count"), Page.Num());
	Payload->SetNumberField(TEXT("widgets_total"), TotalRows);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetBoolField(TEXT("truncated"), bPageTruncated || bScanTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(
		TEXT("stopped_reason"), bScanTruncated ? StoppedReason : FString());
	Payload->SetNumberField(
		TEXT("elapsed_ms"),
		FMath::RoundToInt((FPlatformTime::Seconds() - StartedAt) * 1000.0));

	TSharedPtr<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetNumberField(TEXT("widgets"), TotalRows);
	Summary->SetNumberField(TEXT("own"), TotalRows - NestedCount);
	Summary->SetNumberField(TEXT("nested"), NestedCount);
	Summary->SetNumberField(TEXT("hidden"), HiddenCount);
	Summary->SetNumberField(TEXT("collapsed"), CollapsedCount);
	Summary->SetNumberField(TEXT("overflow"), OverflowCount);
	Summary->SetNumberField(TEXT("text_overflow"), TextOverflowCount);
	Summary->SetNumberField(TEXT("lists"), ListCount);
	Summary->SetNumberField(TEXT("list_entries"), ListEntryCount);
	if (bIncludeClassHistogram)
	{
		TSharedPtr<FJsonObject> Classes = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& Pair : ClassCounts)
		{
			Classes->SetNumberField(Pair.Key, Pair.Value);
		}
		Summary->SetObjectField(TEXT("classes"), Classes);
	}
	if (bIncludeEntryPreview)
	{
		Summary->SetNumberField(TEXT("entry_previews"), EntryPreviews.Num());
	}
	Payload->SetObjectField(TEXT("summary"), Summary);
	if (bIncludeEntryPreview)
	{
		Payload->SetArrayField(TEXT("entry_preview"), EntryPreviews);
		Payload->SetBoolField(TEXT("entry_preview_truncated"), bScanTruncated);
	}
	if (bHasSafeArea)
	{
		TSharedPtr<FJsonObject> SafeAreaJson = MakeShared<FJsonObject>();
		SafeAreaJson->SetNumberField(TEXT("left"), SafeAreaMargin.Left);
		SafeAreaJson->SetNumberField(TEXT("top"), SafeAreaMargin.Top);
		SafeAreaJson->SetNumberField(TEXT("right"), SafeAreaMargin.Right);
		SafeAreaJson->SetNumberField(TEXT("bottom"), SafeAreaMargin.Bottom);
		Payload->SetObjectField(TEXT("safe_area"), SafeAreaJson);
	}
	Payload->SetArrayField(TEXT("widgets"), Page);
	return FUnrealMCPResult::Ok(Payload);
}
