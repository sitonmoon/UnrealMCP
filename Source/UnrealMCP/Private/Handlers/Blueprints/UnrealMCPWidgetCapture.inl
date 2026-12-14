// Split from UnrealMCPWidgetHandler.cpp. Method definitions for off-screen widget capture; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCapture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	int32 MaxEdge = 2048;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString CaptureWidgetName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	double CapturePadding = 8.0;
	UWidget* CaptureTarget = nullptr;
	if (!CaptureWidgetName.IsEmpty())
	{
		FUnrealMCPResult PaddingError;
		if (!FUnrealMCPUtils::ReadNumberRange(
				Params, TEXT("padding"), 8.0, 0.0, 1024.0, CapturePadding, PaddingError))
		{
			return PaddingError;
		}
	}

	bool bWidth = false;
	bool bHeight = false;
	int32 Width = 1280;
	int32 Height = 720;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("width"), bWidth, Width, Error)
		|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("height"), bHeight, Height, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bWidth != bHeight)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("width and height must be set together"));
	}
	if (bWidth && (Width < 1 || Height < 1))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("width and height must be at least 1"));
	}
	FMargin SafeAreaMargin;
	bool bHasSafeArea = false;
	if (!_WidgetHandler::ReadSafeAreaOverride(
			Params, Width, Height, SafeAreaMargin, bHasSafeArea, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_WidgetHandler::FUserSafeZoneGuard SafeZoneGuard(
		bHasSafeArea ? &SafeAreaMargin : nullptr);

	FString Code;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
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
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), TEXT("Widget Blueprint did not produce a generated class"));
	}
	if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}

	UWorld* World = FUnrealMCPUtils::GetEditorWorld(Error);
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), Error);
	}

	UPackage* WorldPackage = World->GetOutermost();
	const bool bWorldWasDirty = WorldPackage && WorldPackage->IsDirty();
	UUserWidget* UserWidget = NewObject<UUserWidget>(World, GeneratedClass, NAME_None, RF_Transient);
	struct FReleaseWidget
	{
		UUserWidget* Widget = nullptr;
		UPackage* Package = nullptr;
		bool bWasDirty = false;

		~FReleaseWidget()
		{
			if (Widget)
			{
				Widget->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty | REN_ForceNoResetLoaders);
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
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Failed to create a widget instance"));
	}

	const EWidgetDesignFlags DesignFlags = EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct;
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

	TSharedPtr<FJsonObject> PreviewPayload;
	const FUnrealMCPResult PreviewResult =
		ApplyAnimationPreview(WidgetBlueprint, UserWidget, Params, PreviewPayload);
	if (!PreviewResult.bOk)
	{
		return PreviewResult;
	}

	TSharedRef<SWidget> Content = UserWidget->TakeWidget();
	Content->SlatePrepass(1.f);
	FString CaptureTreePath;
	FString CaptureOwner;
	if (!CaptureWidgetName.IsEmpty())
	{
		_WidgetHandler::FDesignerRow Resolved;
		bool bResolved = false;
		_WidgetHandler::ResolveDesignerTreePath(UserWidget, CaptureWidgetName, Resolved, bResolved);
		if (bResolved)
		{
			CaptureTarget = Resolved.Widget;
			CaptureTreePath = Resolved.TreePath;
			CaptureOwner = Resolved.Owner;
		}
		if (!CaptureTarget)
		{
			TArray<FString> Candidates;
			TArray<_WidgetHandler::FDesignerRow> AllRows;
			bool bTruncated = false;
			FString StoppedReason;
			_WidgetHandler::WalkDesignerWidgets(
				UserWidget, true, _WidgetHandler::MaxNestedDepth, 2000, AllRows, bTruncated, StoppedReason);
			for (const _WidgetHandler::FDesignerRow& Row : AllRows)
			{
				if (Row.Widget)
				{
					Candidates.Add(Row.Widget->GetName());
				}
			}
			return FUnrealMCPResult::Error(
				TEXT("WidgetNotFound"),
				FString::Printf(TEXT("No widget named '%s'"), *CaptureWidgetName),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("widget"),
					CaptureWidgetName,
					FUnrealMCPUtils::SuggestNameMatches(Candidates, CaptureWidgetName, 5)));
		}
		const TSharedPtr<SWidget> TargetSlate = CaptureTarget->GetCachedWidget();
		if (!TargetSlate.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureFailed"), TEXT("The target widget has no Slate widget"));
		}
		FVector2D TargetSize = CaptureTarget->GetDesiredSize();
		if (const UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(CaptureTarget->Slot))
		{
			const FVector2D SlotSize = CanvasSlot->GetSize();
			if (SlotSize.X > 0.0 && SlotSize.Y > 0.0)
			{
				TargetSize = SlotSize;
			}
		}
		if (TargetSize.X < 1.0 || TargetSize.Y < 1.0)
		{
			if (bWidth && bHeight)
			{
				TargetSize = FVector2D(Width, Height);
			}
			else
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("The target widget has no desired size; pass width and height"));
			}
		}
		const int32 TargetWidth = FMath::Max(1, FMath::RoundToInt(TargetSize.X));
		const int32 TargetHeight = FMath::Max(1, FMath::RoundToInt(TargetSize.Y));
		const int32 PaddingPixels = FMath::Max(0, FMath::RoundToInt(CapturePadding));
		const int32 OutputWidth = TargetWidth + PaddingPixels * 2;
		const int32 OutputHeight = TargetHeight + PaddingPixels * 2;
		TargetSlate->SlatePrepass(1.f);
		FWidgetRenderer Renderer(true, true);
		UTextureRenderTarget2D* RenderTarget = FWidgetRenderer::CreateTargetFor(
			FVector2D(TargetWidth, TargetHeight), TF_Bilinear, true);
		if (!RenderTarget)
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureFailed"), TEXT("Failed to create a render target"));
		}
		Renderer.DrawWidget(
			RenderTarget,
			TargetSlate.ToSharedRef(),
			1.f,
			FVector2D(TargetWidth, TargetHeight),
			0.f,
			false);
		FlushRenderingCommands();
		FTextureRenderTargetResource* Resource =
			RenderTarget->GameThread_GetRenderTargetResource();
		TArray<FColor> TargetPixels;
		const bool bTargetRead = Resource && Resource->ReadPixels(TargetPixels);
		const int32 ReadWidth = RenderTarget->SizeX;
		const int32 ReadHeight = RenderTarget->SizeY;
		RenderTarget->MarkPendingKill();
		if (!bTargetRead || ReadWidth < 1 || ReadHeight < 1)
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureFailed"), TEXT("Unable to read pixels from the target widget"));
		}
		TArray<FColor> PaddedPixels;
		PaddedPixels.SetNumZeroed(OutputWidth * OutputHeight);
		const int32 CopyWidth = FMath::Min(TargetWidth, ReadWidth);
		const int32 CopyHeight = FMath::Min(TargetHeight, ReadHeight);
		for (int32 Row = 0; Row < CopyHeight; ++Row)
		{
			FMemory::Memcpy(
				PaddedPixels.GetData() + (Row + PaddingPixels) * OutputWidth + PaddingPixels,
				TargetPixels.GetData() + Row * ReadWidth,
				CopyWidth * sizeof(FColor));
		}
		FUnrealMCPResult TargetResult = FUnrealMCPUtils::PixelsToPngResult(
			PaddedPixels, OutputWidth, OutputHeight, MaxEdge, false);
		if (TargetResult.bOk && TargetResult.Payload.IsValid())
		{
			TargetResult.Payload->SetStringField(TEXT("asset"), WidgetBlueprint->GetPathName());
			TargetResult.Payload->SetStringField(TEXT("widget"), CaptureTarget->GetName());
			TargetResult.Payload->SetStringField(
				TEXT("widget_class"),
				CaptureTarget->GetClass() ? CaptureTarget->GetClass()->GetName() : FString());
			TargetResult.Payload->SetStringField(
				TEXT("widget_path"), CaptureTarget->GetPathName());
			TargetResult.Payload->SetStringField(TEXT("tree_path"), CaptureTreePath);
			TargetResult.Payload->SetStringField(TEXT("owner"), CaptureOwner);
			TargetResult.Payload->SetNumberField(TEXT("padding"), CapturePadding);
			TargetResult.Payload->SetNumberField(TEXT("source_width"), TargetWidth);
			TargetResult.Payload->SetNumberField(TEXT("source_height"), TargetHeight);
			if (bHasSafeArea)
			{
				TSharedPtr<FJsonObject> SafeAreaJson = MakeShared<FJsonObject>();
				SafeAreaJson->SetNumberField(TEXT("left"), SafeAreaMargin.Left);
				SafeAreaJson->SetNumberField(TEXT("top"), SafeAreaMargin.Top);
				SafeAreaJson->SetNumberField(TEXT("right"), SafeAreaMargin.Right);
				SafeAreaJson->SetNumberField(TEXT("bottom"), SafeAreaMargin.Bottom);
				TargetResult.Payload->SetObjectField(TEXT("safe_area"), SafeAreaJson);
			}
		}
		return TargetResult;
	}
	const FVector2D Desired = Content->GetDesiredSize();
	UUserWidget* Defaults = _WidgetHandler::DesignerDefaults(WidgetBlueprint);
	EDesignPreviewSizeMode SizeMode = Defaults ? Defaults->DesignSizeMode : EDesignPreviewSizeMode::FillScreen;
	if (Params.IsValid() && Params->HasField(TEXT("size_mode")))
	{
		if (!_WidgetHandler::ParseSizeMode(
				FUnrealMCPUtils::GetStringParam(Params, TEXT("size_mode")), SizeMode))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("size_mode must be fill_screen, custom, custom_on_screen, desired, or desired_on_screen"));
		}
	}
	const FVector2D DesignSize = Defaults ? Defaults->DesignTimeSize : FVector2D::ZeroVector;

	auto Axis = [](double Design, double Fallback) -> double
	{
		return Design >= 1.0 ? Design : Fallback;
	};
	const bool bUsesScreen = SizeMode == EDesignPreviewSizeMode::FillScreen
		|| SizeMode == EDesignPreviewSizeMode::CustomOnScreen
		|| SizeMode == EDesignPreviewSizeMode::DesiredOnScreen;
	FVector2D WidgetLogical = FVector2D::ZeroVector;
	if (SizeMode == EDesignPreviewSizeMode::Desired || SizeMode == EDesignPreviewSizeMode::DesiredOnScreen)
	{
		if (Desired.X < 1.f && Desired.Y < 1.f)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("Widget has no desired size. Set size_mode to fill_screen or custom"));
		}
		WidgetLogical = Desired;
	}
	else if (SizeMode == EDesignPreviewSizeMode::Custom || SizeMode == EDesignPreviewSizeMode::CustomOnScreen)
	{
		WidgetLogical = FVector2D(Axis(DesignSize.X, Desired.X), Axis(DesignSize.Y, Desired.Y));
		if (WidgetLogical.X < 1.0 && WidgetLogical.Y < 1.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("Widget has no custom or desired size. Set size_mode to fill_screen"));
		}
	}

	float Scale = 1.f;
	if (bUsesScreen)
	{
		Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(Width, Height));
		if (Scale < KINDA_SMALL_NUMBER)
		{
			Scale = 1.f;
		}
	}

	FVector2D CanvasPixels(static_cast<double>(Width), static_cast<double>(Height));
	if (!bUsesScreen)
	{
		if (WidgetLogical.X < 1.0)
		{
			WidgetLogical.X = 1.0;
		}
		if (WidgetLogical.Y < 1.0)
		{
			WidgetLogical.Y = 1.0;
		}
		CanvasPixels = WidgetLogical;
	}

	int32 CanvasW = FMath::Max(1, FMath::RoundToInt(CanvasPixels.X));
	int32 CanvasH = FMath::Max(1, FMath::RoundToInt(CanvasPixels.Y));
	const int32 Longest = FMath::Max(CanvasW, CanvasH);
	const double Fit = Longest > MaxEdge ? static_cast<double>(MaxEdge) / static_cast<double>(Longest) : 1.0;
	CanvasW = FMath::Max(1, FMath::RoundToInt(static_cast<double>(CanvasW) * Fit));
	CanvasH = FMath::Max(1, FMath::RoundToInt(static_cast<double>(CanvasH) * Fit));
	WidgetLogical *= Fit;
	const FVector2D CanvasLogical(static_cast<double>(CanvasW) / Scale, static_cast<double>(CanvasH) / Scale);
	if (SizeMode == EDesignPreviewSizeMode::FillScreen
		|| SizeMode == EDesignPreviewSizeMode::Custom
		|| SizeMode == EDesignPreviewSizeMode::Desired)
	{
		WidgetLogical = CanvasLogical;
	}
	WidgetLogical.X = FMath::Max(WidgetLogical.X, 1.f);
	WidgetLogical.Y = FMath::Max(WidgetLogical.Y, 1.f);

	TSharedRef<SWidget> LaidOut = SNew(SBox)
		.WidthOverride(WidgetLogical.X)
		.HeightOverride(WidgetLogical.Y)
		[
			Content
		];
	if (SizeMode == EDesignPreviewSizeMode::CustomOnScreen || SizeMode == EDesignPreviewSizeMode::DesiredOnScreen)
	{
		LaidOut = SNew(SBox)
			.WidthOverride(FMath::Max(CanvasLogical.X, 1.f))
			.HeightOverride(FMath::Max(CanvasLogical.Y, 1.f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				LaidOut
			];
	}

	FSlateBrush BackgroundBrush;
	TSharedRef<SWidget> Root = LaidOut;
	if (Defaults && Defaults->PreviewBackground)
	{
		BackgroundBrush.SetResourceObject(Defaults->PreviewBackground);
		BackgroundBrush.DrawAs = ESlateBrushDrawType::Image;
		BackgroundBrush.ImageSize = FVector2D(FMath::Max(CanvasLogical.X, 1.f), FMath::Max(CanvasLogical.Y, 1.f));
		Root = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage).Image(&BackgroundBrush)
			]
			+ SOverlay::Slot()
			[
				LaidOut
			];
	}

	const FVector2D DrawSize(static_cast<double>(CanvasW), static_cast<double>(CanvasH));
	FWidgetRenderer Renderer(true, true);
	UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, true);
	if (!Target)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Failed to create a render target"));
	}
	Renderer.DrawWidget(Target, Root, Scale, DrawSize, 0.f, false);
	FlushRenderingCommands();

	FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	const bool bRead = Resource && Resource->ReadPixels(Pixels);
	int32 ImageWidth = Target->SizeX;
	int32 ImageHeight = Target->SizeY;
	Target->MarkPendingKill();
	if (!bRead || ImageWidth < 1 || ImageHeight < 1)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to read pixels from the widget"));
	}

	bool bHasCrop = false;
	bool bCropClamped = false;
	FIntRect Crop;
	if (CaptureTarget)
	{
		const TSharedPtr<SWidget> TargetSlate = CaptureTarget->GetCachedWidget();
		const FVector2D RootLocal = Root->GetCachedGeometry().GetLocalSize();
		if (!TargetSlate.IsValid() || RootLocal.X < 1.0 || RootLocal.Y < 1.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureFailed"), TEXT("The target widget has no Slate geometry"));
		}
		const FGeometry RootGeometry = Root->GetCachedGeometry();
		TMap<const SWidget*, FGeometry> GeometryMap;
		_WidgetHandler::CollectArrangedGeometry(Root, RootGeometry, GeometryMap);
		const FGeometry* TargetGeometryPtr = GeometryMap.Find(TargetSlate.Get());
		if (!TargetGeometryPtr)
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureFailed"), TEXT("The target widget has no arranged geometry"));
		}
		const FGeometry& TargetGeometry = *TargetGeometryPtr;
		const FVector2D LocalMin = RootGeometry.AbsoluteToLocal(
			TargetGeometry.GetAbsolutePositionAtCoordinates(FVector2D(0.0f, 0.0f)));
		const FVector2D LocalMax = RootGeometry.AbsoluteToLocal(
			TargetGeometry.GetAbsolutePositionAtCoordinates(FVector2D(1.0f, 1.0f)));
		const double ScaleX = static_cast<double>(ImageWidth) / RootLocal.X;
		const double ScaleY = static_cast<double>(ImageHeight) / RootLocal.Y;
		Crop.Min.X = FMath::RoundToInt(
			FMath::Min(LocalMin.X, LocalMax.X) * ScaleX - CapturePadding);
		Crop.Min.Y = FMath::RoundToInt(
			FMath::Min(LocalMin.Y, LocalMax.Y) * ScaleY - CapturePadding);
		Crop.Max.X = FMath::RoundToInt(
			FMath::Max(LocalMin.X, LocalMax.X) * ScaleX + CapturePadding);
		Crop.Max.Y = FMath::RoundToInt(
			FMath::Max(LocalMin.Y, LocalMax.Y) * ScaleY + CapturePadding);
		const FIntRect Requested = Crop;
		Crop.Min.X = FMath::Clamp(Crop.Min.X, 0, ImageWidth);
		Crop.Min.Y = FMath::Clamp(Crop.Min.Y, 0, ImageHeight);
		Crop.Max.X = FMath::Clamp(Crop.Max.X, 0, ImageWidth);
		Crop.Max.Y = FMath::Clamp(Crop.Max.Y, 0, ImageHeight);
		bCropClamped =
			Crop.Min.X != Requested.Min.X || Crop.Min.Y != Requested.Min.Y
			|| Crop.Max.X != Requested.Max.X || Crop.Max.Y != Requested.Max.Y;
		if (Crop.Width() < 1 || Crop.Height() < 1)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("widget"), CaptureTarget->GetName());
			return FUnrealMCPResult::Error(
				TEXT("WidgetOffscreen"), TEXT("The widget crop is outside the rendered image"), Details);
		}
		TArray<FColor> Cropped;
		Cropped.SetNumUninitialized(Crop.Width() * Crop.Height());
		for (int32 Row = 0; Row < Crop.Height(); ++Row)
		{
			const FColor* Source =
				Pixels.GetData() + (Crop.Min.Y + Row) * ImageWidth + Crop.Min.X;
			FMemory::Memcpy(
				Cropped.GetData() + Row * Crop.Width(),
				Source,
				Crop.Width() * sizeof(FColor));
		}
		Pixels = MoveTemp(Cropped);
		ImageWidth = Crop.Width();
		ImageHeight = Crop.Height();
		bHasCrop = true;
	}

	FUnrealMCPResult Result = FUnrealMCPUtils::PixelsToPngResult(Pixels, ImageWidth, ImageHeight, MaxEdge, false);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("asset"), WidgetBlueprint->GetPathName());
		Result.Payload->SetStringField(TEXT("size_mode"), _WidgetHandler::SizeModeName(SizeMode));
		if (bHasSafeArea)
		{
			TSharedPtr<FJsonObject> SafeAreaJson = MakeShared<FJsonObject>();
			SafeAreaJson->SetNumberField(TEXT("left"), SafeAreaMargin.Left);
			SafeAreaJson->SetNumberField(TEXT("top"), SafeAreaMargin.Top);
			SafeAreaJson->SetNumberField(TEXT("right"), SafeAreaMargin.Right);
			SafeAreaJson->SetNumberField(TEXT("bottom"), SafeAreaMargin.Bottom);
			Result.Payload->SetObjectField(TEXT("safe_area"), SafeAreaJson);
		}
		if (bHasCrop)
		{
			Result.Payload->SetStringField(TEXT("widget"), CaptureTarget->GetName());
			Result.Payload->SetStringField(
				TEXT("widget_class"),
				CaptureTarget->GetClass() ? CaptureTarget->GetClass()->GetName() : FString());
			Result.Payload->SetStringField(TEXT("widget_path"), CaptureTarget->GetPathName());
			Result.Payload->SetStringField(TEXT("tree_path"), CaptureTreePath);
			Result.Payload->SetStringField(TEXT("owner"), CaptureOwner);
			Result.Payload->SetNumberField(TEXT("padding"), CapturePadding);
			TSharedPtr<FJsonObject> CropJson = MakeShared<FJsonObject>();
			CropJson->SetNumberField(TEXT("left"), Crop.Min.X);
			CropJson->SetNumberField(TEXT("top"), Crop.Min.Y);
			CropJson->SetNumberField(TEXT("right"), Crop.Max.X);
			CropJson->SetNumberField(TEXT("bottom"), Crop.Max.Y);
			CropJson->SetNumberField(TEXT("width"), Crop.Width());
			CropJson->SetNumberField(TEXT("height"), Crop.Height());
			CropJson->SetBoolField(TEXT("clamped"), bCropClamped);
			Result.Payload->SetObjectField(TEXT("crop"), CropJson);
		}
		if (PreviewPayload.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : PreviewPayload->Values)
			{
				Result.Payload->SetField(Pair.Key, Pair.Value);
			}
		}
	}
	return Result;
}

