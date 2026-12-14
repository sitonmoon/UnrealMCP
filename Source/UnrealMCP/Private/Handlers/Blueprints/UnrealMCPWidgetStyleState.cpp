// Style writes split from UnrealMCPWidgetLayoutContent.inl to keep translation units small.
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Components/BackgroundBlur.h"
#include "Components/DynamicEntryBox.h"
#include "Components/Throbber.h"
#include "Layout/Margin.h"
#include "ScopedTransaction.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"

namespace _WidgetStyleState
{
	bool ReadStyleMargin(
		const TSharedPtr<FJsonObject>& Object,
		const FMargin& Current,
		bool bRequireAll,
		FMargin& OutMargin,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = TEXT("must be an object with left, top, right, and bottom");
			return false;
		}
		double Left = Current.Left;
		double Top = Current.Top;
		double Right = Current.Right;
		double Bottom = Current.Bottom;
		const TCHAR* Names[4] = {TEXT("left"), TEXT("top"), TEXT("right"), TEXT("bottom")};
		double* Values[4] = {&Left, &Top, &Right, &Bottom};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (Object->HasField(Names[Index]))
			{
				if (!Object->TryGetNumberField(Names[Index], *Values[Index]))
				{
					OutError = FString::Printf(TEXT("%s must be a number"), Names[Index]);
					return false;
				}
			}
			else if (bRequireAll)
			{
				OutError = TEXT("must be an object with left, top, right, and bottom");
				return false;
			}
		}
		OutMargin = FMargin(Left, Top, Right, Bottom);
		return true;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleBackgroundBlurStyle(
	UWidgetBlueprint* WidgetBlueprint,
	UWidget* Widget,
	const FString& Kind,
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBackgroundBlur* Blur = Cast<UBackgroundBlur>(Widget);
	auto HasParam = [&Params](const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	};
	const bool bHasStrength = HasParam(TEXT("blur_strength"));
	const bool bHasPadding = HasParam(TEXT("padding"));
	const bool bHasHAlign = HasParam(TEXT("horizontal_alignment"));
	const bool bHasVAlign = HasParam(TEXT("vertical_alignment"));
	const bool bHasApplyAlpha = HasParam(TEXT("apply_alpha_to_blur"));
	if (!(bHasStrength || bHasPadding || bHasHAlign || bHasVAlign || bHasApplyAlpha))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("at least one background_blur style field is required"));
	}
	FUnrealMCPResult FieldError;
	double Strength = 0.0;
	if (bHasStrength
		&& !FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("blur_strength"), 0.0, 0.0, 100.0, Strength, FieldError))
	{
		return FieldError;
	}
	FMargin BlurPadding;
	if (bHasPadding
		&& !_WidgetStyleState::ReadStyleMargin(
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("padding")),
			FMargin(),
			true,
			BlurPadding,
			Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	auto ParseHAlign = [](const FString& Value, EHorizontalAlignment& Out)
	{
		if (Value == TEXT("left")) { Out = HAlign_Left; return true; }
		if (Value == TEXT("center")) { Out = HAlign_Center; return true; }
		if (Value == TEXT("right")) { Out = HAlign_Right; return true; }
		if (Value == TEXT("fill")) { Out = HAlign_Fill; return true; }
		return false;
	};
	auto ParseVAlign = [](const FString& Value, EVerticalAlignment& Out)
	{
		if (Value == TEXT("top")) { Out = VAlign_Top; return true; }
		if (Value == TEXT("center")) { Out = VAlign_Center; return true; }
		if (Value == TEXT("bottom")) { Out = VAlign_Bottom; return true; }
		if (Value == TEXT("fill")) { Out = VAlign_Fill; return true; }
		return false;
	};
	EHorizontalAlignment HAlign = HAlign_Fill;
	EVerticalAlignment VAlign = VAlign_Fill;
	if (bHasHAlign
		&& !ParseHAlign(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("horizontal_alignment")).ToLower(),
			HAlign))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("horizontal_alignment must be left, center, right, or fill"));
	}
	if (bHasVAlign
		&& !ParseVAlign(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("vertical_alignment")).ToLower(),
			VAlign))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("vertical_alignment must be top, center, bottom, or fill"));
	}
	bool bApplyAlpha = false;
	if (bHasApplyAlpha && !Params->TryGetBoolField(TEXT("apply_alpha_to_blur"), bApplyAlpha))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("apply_alpha_to_blur must be a bool"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Background Blur Style")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		if (bHasStrength)
		{
			Blur->SetBlurStrength(static_cast<float>(Strength));
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("blur_strength")));
		}
		if (bHasPadding)
		{
			Blur->SetPadding(BlurPadding);
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("padding")));
		}
		if (bHasHAlign)
		{
			Blur->SetHorizontalAlignment(HAlign);
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("horizontal_alignment")));
		}
		if (bHasVAlign)
		{
			Blur->SetVerticalAlignment(VAlign);
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("vertical_alignment")));
		}
		if (bHasApplyAlpha)
		{
			Blur->bApplyAlphaToBlur = bApplyAlpha;
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("apply_alpha_to_blur")));
		}
		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("name"), Widget->GetName());
		Payload->SetStringField(TEXT("kind"), Kind);
		Payload->SetStringField(
			TEXT("widget_class"),
			Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		Payload->SetArrayField(TEXT("applied"), AppliedValues);
		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
		Readback->SetNumberField(TEXT("blur_strength"), Blur->BlurStrength);
		Readback->SetBoolField(TEXT("apply_alpha_to_blur"), Blur->bApplyAlphaToBlur);
		Payload->SetObjectField(TEXT("readback"), Readback);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleThrobberStyle(
	UWidgetBlueprint* WidgetBlueprint,
	UWidget* Widget,
	const FString& Kind,
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UThrobber* Throbber = Cast<UThrobber>(Widget);
	auto HasParam = [&Params](const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	};
	const bool bHasPieces = HasParam(TEXT("number_of_pieces"));
	const bool bHasHorizontal = HasParam(TEXT("animate_horizontally"));
	const bool bHasVertical = HasParam(TEXT("animate_vertically"));
	const bool bHasOpacity = HasParam(TEXT("animate_opacity"));
	if (!(bHasPieces || bHasHorizontal || bHasVertical || bHasOpacity))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("at least one throbber style field is required"));
	}
	FUnrealMCPResult FieldError;
	int32 Pieces = Throbber->NumberOfPieces;
	if (bHasPieces
		&& !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("number_of_pieces"), 3, 1, 64, Pieces, FieldError))
	{
		return FieldError;
	}
	bool bHorizontal = false;
	bool bVertical = false;
	bool bOpacity = false;
	if ((bHasHorizontal && !Params->TryGetBoolField(TEXT("animate_horizontally"), bHorizontal))
		|| (bHasVertical && !Params->TryGetBoolField(TEXT("animate_vertically"), bVertical))
		|| (bHasOpacity && !Params->TryGetBoolField(TEXT("animate_opacity"), bOpacity)))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("animate_horizontally, animate_vertically, and animate_opacity must be bools"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Throbber Style")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		if (bHasPieces)
		{
			Throbber->NumberOfPieces = Pieces;
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("number_of_pieces")));
		}
		if (bHasHorizontal)
		{
			Throbber->bAnimateHorizontally = bHorizontal;
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("animate_horizontally")));
		}
		if (bHasVertical)
		{
			Throbber->bAnimateVertically = bVertical;
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("animate_vertically")));
		}
		if (bHasOpacity)
		{
			Throbber->bAnimateOpacity = bOpacity;
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("animate_opacity")));
		}
		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("name"), Widget->GetName());
		Payload->SetStringField(TEXT("kind"), Kind);
		Payload->SetStringField(
			TEXT("widget_class"),
			Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		Payload->SetArrayField(TEXT("applied"), AppliedValues);
		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
		Readback->SetNumberField(TEXT("number_of_pieces"), Throbber->NumberOfPieces);
		Readback->SetBoolField(TEXT("animate_horizontally"), Throbber->bAnimateHorizontally);
		Readback->SetBoolField(TEXT("animate_vertically"), Throbber->bAnimateVertically);
		Readback->SetBoolField(TEXT("animate_opacity"), Throbber->bAnimateOpacity);
		Payload->SetObjectField(TEXT("readback"), Readback);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleDynamicEntryBoxStyle(
	UWidgetBlueprint* WidgetBlueprint,
	UWidget* Widget,
	const FString& Kind,
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDynamicEntryBox* EntryBox = Cast<UDynamicEntryBox>(Widget);
	auto HasParam = [&Params](const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	};
	const bool bHasEntryClass = HasParam(TEXT("entry_widget_class"));
	const bool bHasPreview = HasParam(TEXT("num_designer_preview_entries"));
	if (!(bHasEntryClass || bHasPreview))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("entry_widget_class or num_designer_preview_entries is required"));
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
	}
	FUnrealMCPResult FieldError;
	int32 PreviewEntries = 3;
	if (bHasPreview
		&& !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("num_designer_preview_entries"), 3, 0, 20, PreviewEntries, FieldError))
	{
		return FieldError;
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Dynamic Entry Box Style")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		if (bHasEntryClass)
		{
			if (FClassProperty* Property = FindFProperty<FClassProperty>(
					UDynamicEntryBox::StaticClass(), TEXT("EntryWidgetClass")))
			{
				Property->SetPropertyValue_InContainer(Widget, EntryClass);
				AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("entry_widget_class")));
			}
		}
		if (bHasPreview)
		{
			if (FIntProperty* Property = FindFProperty<FIntProperty>(
					UDynamicEntryBox::StaticClass(), TEXT("NumDesignerPreviewEntries")))
			{
				Property->SetPropertyValue_InContainer(Widget, PreviewEntries);
				AppliedValues.Add(
					MakeShared<FJsonValueString>(TEXT("num_designer_preview_entries")));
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
		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
		Readback->SetStringField(
			TEXT("entry_widget_class"),
			EntryBox->GetEntryWidgetClass() ? EntryBox->GetEntryWidgetClass()->GetPathName() : FString());
		Payload->SetObjectField(TEXT("readback"), Readback);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}
