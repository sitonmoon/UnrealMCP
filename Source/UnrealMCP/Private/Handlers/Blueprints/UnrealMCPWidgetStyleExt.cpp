#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "CommonButtonBase.h"
#include "CommonBorder.h"
#include "CommonRotator.h"
#include "CommonTextBlock.h"
#include "CommonActivatableWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CircularThrobber.h"
#include "Components/InvalidationBox.h"
#include "Components/MenuAnchor.h"
#include "Components/RetainerBox.h"
#include "Components/SafeZone.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/WindowTitleBarArea.h"
#include "Materials/MaterialInterface.h"
#include "Utils/UnrealMCPUtils.h"
#include "Utils/UnrealMCPWidgetCaps.h"
#include "WidgetBlueprint.h"

namespace _WidgetStyleExt
{
	bool ReadNumber(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		double& OutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		if (!Params->TryGetNumberField(Key, OutValue) || !FMath::IsFinite(OutValue))
		{
			OutError = FString::Printf(TEXT("%s must be a finite number"), Key);
			return false;
		}
		bOutPresent = true;
		return true;
	}

	bool ReadBool(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		bool& bOutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		if (!Params->TryGetBoolField(Key, bOutValue))
		{
			OutError = FString::Printf(TEXT("%s must be a bool"), Key);
			return false;
		}
		bOutPresent = true;
		return true;
	}

	bool ReadString(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		FString& OutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		if (!Params->TryGetStringField(Key, OutValue))
		{
			OutError = FString::Printf(TEXT("%s must be a string"), Key);
			return false;
		}
		bOutPresent = true;
		return true;
	}

	bool ReadMargin(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		FMargin& OutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> Sub = FUnrealMCPUtils::GetObjectParam(Params, Key);
		if (!Sub.IsValid())
		{
			OutError = FString::Printf(TEXT("%s must be an object"), Key);
			return false;
		}
		double Values[4] = {0.0, 0.0, 0.0, 0.0};
		const TCHAR* Names[4] = {TEXT("left"), TEXT("top"), TEXT("right"), TEXT("bottom")};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (Sub->HasField(Names[Index])
				&& (!Sub->TryGetNumberField(Names[Index], Values[Index])
					|| !FMath::IsFinite(Values[Index])))
			{
				OutError = FString::Printf(TEXT("%s.%s must be a finite number"), Key, Names[Index]);
				return false;
			}
		}
		OutValue = FMargin(Values[0], Values[1], Values[2], Values[3]);
		bOutPresent = true;
		return true;
	}

	bool ReadHAlign(
		const TSharedPtr<FJsonObject>& Params,
		EHorizontalAlignment& OutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		FString Value;
		if (!ReadString(Params, TEXT("horizontal_alignment"), Value, bOutPresent, OutError))
		{
			return false;
		}
		if (!bOutPresent)
		{
			return true;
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
		return true;
	}

	bool ReadVAlign(
		const TSharedPtr<FJsonObject>& Params,
		EVerticalAlignment& OutValue,
		bool& bOutPresent,
		FString& OutError)
	{
		bOutPresent = false;
		FString Value;
		if (!ReadString(Params, TEXT("vertical_alignment"), Value, bOutPresent, OutError))
		{
			return false;
		}
		if (!bOutPresent)
		{
			return true;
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
		return true;
	}

	bool ValidateKeys(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<FString>& Allowed,
		FUnrealMCPResult& OutError)
	{
		if (!Params.IsValid())
		{
			return true;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Params->Values)
		{
			if (Allowed.Contains(Pair.Key))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Pair.Key);
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const FString& Key : Allowed)
			{
				Values.Add(MakeShared<FJsonValueString>(Key));
			}
			Details->SetArrayField(TEXT("allowed"), Values);
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("'%s' is not supported by this style kind"), *Pair.Key),
				Details);
			return false;
		}
		return true;
	}

	bool ParseVisibility(const FString& Value, ESlateVisibility& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("visible")) Out = ESlateVisibility::Visible;
		else if (Lower == TEXT("collapsed")) Out = ESlateVisibility::Collapsed;
		else if (Lower == TEXT("hidden")) Out = ESlateVisibility::Hidden;
		else if (Lower == TEXT("hit_test_invisible")) Out = ESlateVisibility::HitTestInvisible;
		else if (Lower == TEXT("self_hit_test_invisible")) Out = ESlateVisibility::SelfHitTestInvisible;
		else return false;
		return true;
	}

	bool ParseStretch(const FString& Input, EStretch::Type& Out)
	{
		FString Value = Input.ToLower();
		Value.ReplaceInline(TEXT("_"), TEXT(""));
		if (Value == TEXT("none")) Out = EStretch::None;
		else if (Value == TEXT("fill")) Out = EStretch::Fill;
		else if (Value == TEXT("scaletofit")) Out = EStretch::ScaleToFit;
		else if (Value == TEXT("scaletofitx")) Out = EStretch::ScaleToFitX;
		else if (Value == TEXT("scaletofity")) Out = EStretch::ScaleToFitY;
		else if (Value == TEXT("scaletofill")) Out = EStretch::ScaleToFill;
		else if (Value == TEXT("scalebysafezone")) Out = EStretch::ScaleBySafeZone;
		else if (Value == TEXT("userspecified")) Out = EStretch::UserSpecified;
		else return false;
		return true;
	}

	bool ParseStretchDirection(const FString& Value, EStretchDirection::Type& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("both")) Out = EStretchDirection::Both;
		else if (Lower == TEXT("down_only") || Lower == TEXT("downonly")) Out = EStretchDirection::DownOnly;
		else if (Lower == TEXT("up_only") || Lower == TEXT("uponly")) Out = EStretchDirection::UpOnly;
		else return false;
		return true;
	}

	UClass* ExpectedStyleClass(const UWidget* Widget)
	{
		if (Cast<UCommonRotator>(Widget))
		{
			return UCommonTextStyle::StaticClass();
		}
		if (Cast<UCommonButtonBase>(Widget))
		{
			return UCommonButtonStyle::StaticClass();
		}
		if (Cast<UCommonTextBlock>(Widget))
		{
			return UCommonTextStyle::StaticClass();
		}
		if (Cast<UCommonBorder>(Widget))
		{
			return UCommonBorderStyle::StaticClass();
		}
		return nullptr;
	}

	UCommonTextBlock* FindRotatorText(UCommonRotator* Rotator, UWidgetBlueprint* WidgetBlueprint)
	{
		if (!Rotator)
		{
			return nullptr;
		}
		if (const FObjectProperty* TextProperty =
				FindFProperty<FObjectProperty>(UCommonRotator::StaticClass(), TEXT("MyText")))
		{
			if (UCommonTextBlock* Text =
					Cast<UCommonTextBlock>(TextProperty->GetObjectPropertyValue_InContainer(Rotator)))
			{
				return Text;
			}
		}
		if (WidgetBlueprint && WidgetBlueprint->WidgetTree)
		{
			UCommonTextBlock* Found = nullptr;
			WidgetBlueprint->WidgetTree->ForEachWidget([&Found](UWidget* Candidate)
			{
				if (!Found && Candidate && Candidate->GetFName() == TEXT("MyText"))
				{
					Found = Cast<UCommonTextBlock>(Candidate);
				}
			});
			return Found;
		}
		return nullptr;
	}
	TSharedPtr<FJsonValue> ReadProperty(const UObject* Object, const TCHAR* Name)
	{
		TSharedPtr<FJsonValue> Value;
		FString Error;
		FUnrealMCPUtils::EditablePropertyToJson(Object, Name, Value, Error);
		return Value;
	}

	const TCHAR* VisibilityName(ESlateVisibility Value)
	{
		switch (Value)
		{
		case ESlateVisibility::Collapsed: return TEXT("Collapsed");
		case ESlateVisibility::Hidden: return TEXT("Hidden");
		case ESlateVisibility::HitTestInvisible: return TEXT("HitTestInvisible");
		case ESlateVisibility::SelfHitTestInvisible: return TEXT("SelfHitTestInvisible");
		default: return TEXT("Visible");
		}
	}
}

namespace Ext = _WidgetStyleExt;

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleExtendedStyle(
	UWidgetBlueprint* WidgetBlueprint,
	UWidget* Widget,
	const FString& Kind,
	const TSharedPtr<FJsonObject>& Params) const
{

	TArray<FString> Allowed = {
		TEXT("path"), TEXT("name"), TEXT("kind"), TEXT("compile"), TEXT("save")};
	auto Has = [&Params](const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	};
	const bool bHasStyleAsset = Has(TEXT("style_asset"));
	if (!bHasStyleAsset)
	{
		if (Kind == TEXT("common_button"))
		{
			Allowed.Append({
				TEXT("is_selectable"), TEXT("is_toggleable"), TEXT("is_interaction_enabled"),
				TEXT("min_width"), TEXT("min_height"), TEXT("selected")});
		}
		else if (Kind == TEXT("common_activatable"))
		{
			Allowed.Append({
				TEXT("activated_visibility"), TEXT("deactivated_visibility"),
				TEXT("auto_activate"), TEXT("is_modal")});
		}
		else if (Kind == TEXT("common_rotator"))
		{
			Allowed.Append({TEXT("style_asset")});
		}
		else if (Kind == TEXT("size_box"))
		{
			Allowed.Append({
				TEXT("width_override"), TEXT("height_override"), TEXT("min_desired_width"),
				TEXT("min_desired_height"), TEXT("max_desired_width"), TEXT("max_desired_height"),
				TEXT("min_aspect_ratio"), TEXT("max_aspect_ratio")});
		}
		else if (Kind == TEXT("scale_box"))
		{
			Allowed.Append({
				TEXT("stretch"), TEXT("stretch_direction"), TEXT("user_specified_scale"),
				TEXT("ignore_inherited_scale")});
		}
		else if (Kind == TEXT("safe_zone"))
		{
			Allowed.Append({TEXT("pad_left"), TEXT("pad_right"), TEXT("pad_top"), TEXT("pad_bottom")});
		}
		else if (Kind == TEXT("window_title_bar_area"))
		{
			Allowed.Append({
				TEXT("padding"), TEXT("horizontal_alignment"), TEXT("vertical_alignment"),
				TEXT("window_buttons_enabled"), TEXT("double_click_toggles_fullscreen")});
		}
		else if (Kind == TEXT("retainer_box"))
		{
			Allowed.Append({
				TEXT("phase"), TEXT("phase_count"), TEXT("render_on_invalidation"),
				TEXT("render_on_phase"), TEXT("retain_rendering"), TEXT("effect_material"),
				TEXT("texture_parameter")});
		}
		else if (Kind == TEXT("invalidation_box"))
		{
			Allowed.Append({TEXT("can_cache"), TEXT("invalidate_cache")});
		}
		else if (Kind == TEXT("circular_throbber"))
		{
			Allowed.Append({TEXT("number_of_pieces"), TEXT("period"), TEXT("radius")});
		}
		else if (Kind == TEXT("menu_anchor"))
		{
			Allowed.Append({TEXT("placement"), TEXT("fit_in_window"), TEXT("menu_class")});
		}
	}
	else
	{
		Allowed.Append({TEXT("style_asset")});
	}
	FUnrealMCPResult KeyError;
	if (!Ext::ValidateKeys(Params, Allowed, KeyError))
	{
		return KeyError;
	}

	if (Kind == TEXT("common_rotator") && !bHasStyleAsset)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("style_asset"));
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Add(MakeShared<FJsonValueString>(TEXT("style_asset")));
		Details->SetArrayField(TEXT("allowed"), Values);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("common_rotator requires style_asset (a UCommonTextStyle subclass)"),
			Details);
	}

	UClass* StyleClass = nullptr;
	if (bHasStyleAsset)
	{
		const FString StylePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("style_asset"));
		UClass* Expected = Ext::ExpectedStyleClass(Widget);
		if (!Expected)
		{
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(
					TEXT("'%s' does not accept a CommonUI style asset"),
					Widget->GetClass() ? *Widget->GetClass()->GetName() : *Widget->GetName()));
		}
		FString LoadError;
		StyleClass = FUnrealMCPUtils::ResolveClass(StylePath, LoadError);
		if (!StyleClass || !StyleClass->IsChildOf(Expected))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("style_asset"));
			Details->SetStringField(TEXT("class"), StylePath);
			Details->SetStringField(TEXT("expected"), Expected->GetName());
			return FUnrealMCPResult::Error(
				TEXT("StyleAssetMismatch"),
				LoadError.IsEmpty()
					? FString::Printf(TEXT("style_asset must be a %s subclass"), *Expected->GetName())
					: LoadError,
				Details);
		}
		if (StyleClass->HasAnyClassFlags(CLASS_Abstract))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("style_asset"));
			Details->SetStringField(TEXT("class"), StyleClass->GetPathName());
			return FUnrealMCPResult::Error(
				TEXT("StyleAssetAbstract"),
				TEXT("style_asset must be a concrete subclass"),
				Details);
		}
	}

	FString Error;
	double NumberA = 0.0;
	double NumberB = 0.0;
	double NumberC = 0.0;
	double NumberD = 0.0;
	bool bA = false;
	bool bB = false;
	bool bC = false;
	bool bD = false;
	bool FlagA = false;
	bool FlagB = false;
	bool FlagC = false;
	bool FlagD = false;
	bool bFlagA = false;
	bool bFlagB = false;
	bool bFlagC = false;
	bool bFlagD = false;
	FString StringA;
	FString StringB;
	bool bStringA = false;
	bool bStringB = false;
	FMargin Margin;
	bool bMargin = false;
	EHorizontalAlignment HAlign = HAlign_Fill;
	bool bHAlign = false;
	EVerticalAlignment VAlign = VAlign_Fill;
	bool bVAlign = false;
	ESlateVisibility VisibilityA = ESlateVisibility::Visible;
	ESlateVisibility VisibilityB = ESlateVisibility::Visible;
	bool bVisibilityA = false;
	bool bVisibilityB = false;
	EStretch::Type StretchMode = EStretch::Fill;
	EStretchDirection::Type StretchDirection = EStretchDirection::Both;
	bool bStretch = false;
	bool bStretchDirection = false;

	if (Kind == TEXT("size_box"))
	{
		if (!Ext::ReadNumber(Params, TEXT("width_override"), NumberA, bA, Error)
			|| !Ext::ReadNumber(Params, TEXT("height_override"), NumberB, bB, Error)
			|| !Ext::ReadNumber(Params, TEXT("min_desired_width"), NumberC, bC, Error)
			|| !Ext::ReadNumber(Params, TEXT("min_desired_height"), NumberD, bD, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("scale_box"))
	{
		if (!Ext::ReadString(Params, TEXT("stretch"), StringA, bStringA, Error)
			|| !Ext::ReadString(Params, TEXT("stretch_direction"), StringB, bStringB, Error)
			|| !Ext::ReadNumber(Params, TEXT("user_specified_scale"), NumberA, bA, Error)
			|| !Ext::ReadBool(Params, TEXT("ignore_inherited_scale"), FlagA, bFlagA, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (bStringA && !Ext::ParseStretch(StringA, StretchMode))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("stretch must be none, fill, scale_to_fit, scale_to_fit_x, scale_to_fit_y, scale_to_fill, scale_by_safe_zone, or user_specified"));
		}
		if (bStringB && !Ext::ParseStretchDirection(StringB, StretchDirection))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("stretch_direction must be both, down_only, or up_only"));
		}
	}
	else if (Kind == TEXT("safe_zone"))
	{
		if (!Ext::ReadBool(Params, TEXT("pad_left"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("pad_right"), FlagB, bFlagB, Error)
			|| !Ext::ReadBool(Params, TEXT("pad_top"), FlagC, bFlagC, Error)
			|| !Ext::ReadBool(Params, TEXT("pad_bottom"), FlagD, bFlagD, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("window_title_bar_area"))
	{
		if (!Ext::ReadMargin(Params, TEXT("padding"), Margin, bMargin, Error)
			|| !Ext::ReadHAlign(Params, HAlign, bHAlign, Error)
			|| !Ext::ReadVAlign(Params, VAlign, bVAlign, Error)
			|| !Ext::ReadBool(Params, TEXT("window_buttons_enabled"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("double_click_toggles_fullscreen"), FlagB, bFlagB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("retainer_box"))
	{
		if (!Ext::ReadNumber(Params, TEXT("phase"), NumberA, bA, Error)
			|| !Ext::ReadNumber(Params, TEXT("phase_count"), NumberB, bB, Error)
			|| !Ext::ReadBool(Params, TEXT("render_on_invalidation"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("render_on_phase"), FlagB, bFlagB, Error)
			|| !Ext::ReadBool(Params, TEXT("retain_rendering"), FlagC, bFlagC, Error)
			|| !Ext::ReadString(Params, TEXT("effect_material"), StringA, bStringA, Error)
			|| !Ext::ReadString(Params, TEXT("texture_parameter"), StringB, bStringB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("invalidation_box"))
	{
		if (!Ext::ReadBool(Params, TEXT("can_cache"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("invalidate_cache"), FlagB, bFlagB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("circular_throbber"))
	{
		if (!Ext::ReadNumber(Params, TEXT("number_of_pieces"), NumberA, bA, Error)
			|| !Ext::ReadNumber(Params, TEXT("period"), NumberB, bB, Error)
			|| !Ext::ReadNumber(Params, TEXT("radius"), NumberC, bC, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("menu_anchor"))
	{
		if (!Ext::ReadString(Params, TEXT("placement"), StringA, bStringA, Error)
			|| !Ext::ReadBool(Params, TEXT("fit_in_window"), FlagA, bFlagA, Error)
			|| !Ext::ReadString(Params, TEXT("menu_class"), StringB, bStringB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("common_button"))
	{
		if (!Ext::ReadBool(Params, TEXT("is_selectable"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("is_toggleable"), FlagB, bFlagB, Error)
			|| !Ext::ReadBool(Params, TEXT("is_interaction_enabled"), FlagC, bFlagC, Error)
			|| !Ext::ReadBool(Params, TEXT("selected"), FlagD, bFlagD, Error)
			|| !Ext::ReadNumber(Params, TEXT("min_width"), NumberA, bA, Error)
			|| !Ext::ReadNumber(Params, TEXT("min_height"), NumberB, bB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	else if (Kind == TEXT("common_activatable"))
	{
		if (!Ext::ReadString(Params, TEXT("activated_visibility"), StringA, bStringA, Error)
			|| !Ext::ReadString(Params, TEXT("deactivated_visibility"), StringB, bStringB, Error)
			|| !Ext::ReadBool(Params, TEXT("auto_activate"), FlagA, bFlagA, Error)
			|| !Ext::ReadBool(Params, TEXT("is_modal"), FlagB, bFlagB, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (bStringA && !Ext::ParseVisibility(StringA, VisibilityA))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("activated_visibility is not a Slate visibility name"));
		}
		if (bStringB && !Ext::ParseVisibility(StringB, VisibilityB))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("deactivated_visibility is not a Slate visibility name"));
		}
	}

	UMaterialInterface* EffectMaterial = nullptr;
	UClass* MenuClass = nullptr;
	if (bStringA && Kind == TEXT("retainer_box"))
	{
		FString LoadError;
		EffectMaterial = Cast<UMaterialInterface>(FUnrealMCPUtils::LoadAsset(StringA, LoadError));
		if (!EffectMaterial)
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotFound"),
				LoadError.IsEmpty() ? TEXT("effect_material was not found") : LoadError);
		}
	}
	if (bStringB && Kind == TEXT("menu_anchor"))
	{
		FString LoadError;
		MenuClass = FUnrealMCPUtils::ResolveClass(StringB, LoadError);
		if (!MenuClass || !MenuClass->IsChildOf(UUserWidget::StaticClass()))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("menu_class must be a UUserWidget subclass"));
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Extended Widget Style")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		auto NotSupportedWidget = [Widget](const TCHAR* Expected)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(
				TEXT("widget_class"),
				Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
			Details->SetStringField(TEXT("expected"), Expected);
			TArray<TSharedPtr<FJsonValue>> AllowedValues;
			for (const FString& AllowedKind : _WidgetCaps::AllStyleKinds())
			{
				AllowedValues.Add(MakeShared<FJsonValueString>(AllowedKind));
			}
			Details->SetArrayField(TEXT("allowed_kinds"), AllowedValues);
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("'%s' is not a %s"), *Widget->GetName(), Expected),
				Details);
		};
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();

		if (bHasStyleAsset)
		{
			if (UCommonRotator* Rotator = Cast<UCommonRotator>(Widget))
			{
				UCommonTextBlock* Text = Ext::FindRotatorText(Rotator, WidgetBlueprint);
				if (!Text)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("widget"), Rotator->GetName());
					Details->SetStringField(TEXT("bind_widget"), TEXT("MyText"));
					Details->SetStringField(TEXT("expected"), TEXT("CommonTextBlock"));
					Details->SetStringField(
						TEXT("hint"),
						TEXT("Style the MyText widget inside the rotator's source Widget Blueprint; placed rotator instances cannot write nested widget assets."));
					return FUnrealMCPResult::Error(
						TEXT("BindWidgetMissing"),
						TEXT("common_rotator requires a bound MyText CommonTextBlock"),
						Details);
				}
				Text->SetStyle(StyleClass);
				Readback->SetStringField(TEXT("text_widget"), Text->GetName());
				Readback->SetNumberField(TEXT("selected_index"), Rotator->GetSelectedIndex());
				Readback->SetStringField(TEXT("selected_text"), Text->GetText().ToString());
			}
			else if (UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget))
			{
				Button->SetStyle(StyleClass);
			}
			else if (UCommonTextBlock* Text = Cast<UCommonTextBlock>(Widget))
			{
				Text->SetStyle(StyleClass);
			}
			else if (UCommonBorder* Border = Cast<UCommonBorder>(Widget))
			{
				Border->SetStyle(StyleClass);
			}
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("style_asset")));
			Readback->SetStringField(TEXT("style_asset"), StyleClass->GetPathName());
		}
		else if (Kind == TEXT("size_box"))
		{
			USizeBox* Size = Cast<USizeBox>(Widget);
			if (!Size) { return NotSupportedWidget(TEXT("SizeBox")); }
			if (bA) { if (NumberA <= 0.0) Size->ClearWidthOverride(); else Size->SetWidthOverride(static_cast<float>(NumberA)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("width_override"))); }
			if (bB) { if (NumberB <= 0.0) Size->ClearHeightOverride(); else Size->SetHeightOverride(static_cast<float>(NumberB)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("height_override"))); }
			if (bC) { Size->SetMinDesiredWidth(static_cast<float>(NumberC)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("min_desired_width"))); }
			if (bD) { Size->SetMinDesiredHeight(static_cast<float>(NumberD)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("min_desired_height"))); }
			Readback->SetNumberField(TEXT("width_override"), Size->WidthOverride);
			Readback->SetNumberField(TEXT("height_override"), Size->HeightOverride);
			Readback->SetNumberField(TEXT("min_desired_width"), Size->MinDesiredWidth);
			Readback->SetNumberField(TEXT("min_desired_height"), Size->MinDesiredHeight);
		}
		else if (Kind == TEXT("scale_box"))
		{
			UScaleBox* Scale = Cast<UScaleBox>(Widget);
			if (!Scale) { return NotSupportedWidget(TEXT("ScaleBox")); }
			if (bStringA) { Scale->SetStretch(StretchMode); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("stretch"))); }
			if (bStringB) { Scale->SetStretchDirection(StretchDirection); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("stretch_direction"))); }
			if (bA) { Scale->SetUserSpecifiedScale(static_cast<float>(NumberA)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("user_specified_scale"))); }
			if (bFlagA) { Scale->SetIgnoreInheritedScale(FlagA); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("ignore_inherited_scale"))); }
			Readback->SetNumberField(TEXT("user_specified_scale"), Scale->UserSpecifiedScale);
			Readback->SetBoolField(TEXT("ignore_inherited_scale"), Scale->IgnoreInheritedScale);
		}
		else if (Kind == TEXT("safe_zone"))
		{
			USafeZone* Safe = Cast<USafeZone>(Widget);
			if (!Safe) { return NotSupportedWidget(TEXT("SafeZone")); }
			const bool PadLeft = bFlagA ? FlagA : Safe->PadLeft;
			const bool PadRight = bFlagB ? FlagB : Safe->PadRight;
			const bool PadTop = bFlagC ? FlagC : Safe->PadTop;
			const bool PadBottom = bFlagD ? FlagD : Safe->PadBottom;
			Safe->SetSidesToPad(PadLeft, PadRight, PadTop, PadBottom);
			AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("safe_zone_sides")));
			Readback->SetBoolField(TEXT("pad_left"), Safe->PadLeft);
			Readback->SetBoolField(TEXT("pad_right"), Safe->PadRight);
			Readback->SetBoolField(TEXT("pad_top"), Safe->PadTop);
			Readback->SetBoolField(TEXT("pad_bottom"), Safe->PadBottom);
		}
		else if (Kind == TEXT("window_title_bar_area"))
		{
			UWindowTitleBarArea* Area = Cast<UWindowTitleBarArea>(Widget);
			if (!Area) { return NotSupportedWidget(TEXT("WindowTitleBarArea")); }
			if (bMargin) { Area->SetPadding(Margin); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("padding"))); }
			if (bHAlign) { Area->SetHorizontalAlignment(HAlign); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("horizontal_alignment"))); }
			if (bVAlign) { Area->SetVerticalAlignment(VAlign); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("vertical_alignment"))); }
			if (bFlagA) { Area->bWindowButtonsEnabled = FlagA; AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("window_buttons_enabled"))); }
			if (bFlagB) { Area->bDoubleClickTogglesFullscreen = FlagB; AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("double_click_toggles_fullscreen"))); }
			Readback->SetBoolField(TEXT("window_buttons_enabled"), Area->bWindowButtonsEnabled);
			Readback->SetBoolField(TEXT("double_click_toggles_fullscreen"), Area->bDoubleClickTogglesFullscreen);
		}
		else if (Kind == TEXT("retainer_box"))
		{
			URetainerBox* Retainer = Cast<URetainerBox>(Widget);
			if (!Retainer) { return NotSupportedWidget(TEXT("RetainerBox")); }
			if (bA || bB)
			{
				const TSharedPtr<FJsonValue> PhaseValue = Ext::ReadProperty(Widget, TEXT("Phase"));
				const TSharedPtr<FJsonValue> PhaseCountValue = Ext::ReadProperty(Widget, TEXT("PhaseCount"));
				const int32 CurrentPhase = PhaseValue.IsValid() ? static_cast<int32>(PhaseValue->AsNumber()) : 0;
				const int32 CurrentPhaseCount = PhaseCountValue.IsValid() ? static_cast<int32>(PhaseCountValue->AsNumber()) : 1;
				const int32 Phase = bA ? static_cast<int32>(NumberA) : CurrentPhase;
				const int32 PhaseCount = bB ? static_cast<int32>(NumberB) : CurrentPhaseCount;
				Retainer->SetRenderingPhase(Phase, PhaseCount);
				AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("phase")));
			}
			if (bFlagA || bFlagB)
			{
				TSharedPtr<FJsonObject> Patch = MakeShared<FJsonObject>();
				if (bFlagA) { Patch->SetBoolField(TEXT("RenderOnInvalidation"), FlagA); }
				if (bFlagB) { Patch->SetBoolField(TEXT("RenderOnPhase"), FlagB); }
				FString PatchError;
				if (!FUnrealMCPUtils::PatchEditableObjectProperties(Widget, Patch, PatchError, nullptr, false))
				{
					return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PatchError);
				}
				if (bFlagA) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("render_on_invalidation"))); }
				if (bFlagB) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("render_on_phase"))); }
			}
			if (bFlagC) { Retainer->SetRetainRendering(FlagC); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("retain_rendering"))); }
			if (EffectMaterial) { Retainer->SetEffectMaterial(EffectMaterial); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("effect_material"))); }
			if (bStringB) { Retainer->SetTextureParameter(FName(*StringB)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("texture_parameter"))); }
			Retainer->RequestRender();
			const TSharedPtr<FJsonValue> PhaseAfter = Ext::ReadProperty(Widget, TEXT("Phase"));
			const TSharedPtr<FJsonValue> PhaseCountAfter = Ext::ReadProperty(Widget, TEXT("PhaseCount"));
			if (PhaseAfter.IsValid()) { Readback->SetNumberField(TEXT("phase"), PhaseAfter->AsNumber()); }
			if (PhaseCountAfter.IsValid()) { Readback->SetNumberField(TEXT("phase_count"), PhaseCountAfter->AsNumber()); }
			const TSharedPtr<FJsonValue> RetainAfter = Ext::ReadProperty(Widget, TEXT("bRetainRender"));
			const TSharedPtr<FJsonValue> InvalidationAfter = Ext::ReadProperty(Widget, TEXT("RenderOnInvalidation"));
			const TSharedPtr<FJsonValue> PhaseRenderAfter = Ext::ReadProperty(Widget, TEXT("RenderOnPhase"));
			const TSharedPtr<FJsonValue> EffectAfter = Ext::ReadProperty(Widget, TEXT("EffectMaterial"));
			const TSharedPtr<FJsonValue> TextureAfter = Ext::ReadProperty(Widget, TEXT("TextureParameter"));
			if (RetainAfter.IsValid()) { Readback->SetField(TEXT("retain_render"), RetainAfter); }
			if (InvalidationAfter.IsValid()) { Readback->SetField(TEXT("render_on_invalidation"), InvalidationAfter); }
			if (PhaseRenderAfter.IsValid()) { Readback->SetField(TEXT("render_on_phase"), PhaseRenderAfter); }
			if (EffectAfter.IsValid()) { Readback->SetField(TEXT("effect_material"), EffectAfter); }
			if (TextureAfter.IsValid()) { Readback->SetField(TEXT("texture_parameter"), TextureAfter); }
			Readback->SetBoolField(TEXT("render_requested"), true);
			Readback->SetStringField(TEXT("render_refreshed"), TEXT("not_observable"));
		}
		else if (Kind == TEXT("invalidation_box"))
		{
			UInvalidationBox* Invalidation = Cast<UInvalidationBox>(Widget);
			if (!Invalidation) { return NotSupportedWidget(TEXT("InvalidationBox")); }
			if (bFlagA) { Invalidation->SetCanCache(FlagA); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("can_cache"))); }
			if (bFlagB && FlagB) { Invalidation->InvalidateCache(); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("invalidate_cache"))); Readback->SetBoolField(TEXT("cache_invalidated"), true); }
			Readback->SetBoolField(TEXT("can_cache"), Invalidation->GetCanCache());
		}
		else if (Kind == TEXT("circular_throbber"))
		{
			UCircularThrobber* Circular = Cast<UCircularThrobber>(Widget);
			if (!Circular) { return NotSupportedWidget(TEXT("CircularThrobber")); }
			if (bA) { Circular->SetNumberOfPieces(static_cast<int32>(NumberA)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("number_of_pieces"))); }
			if (bB) { Circular->SetPeriod(static_cast<float>(NumberB)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("period"))); }
			if (bC) { Circular->SetRadius(static_cast<float>(NumberC)); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("radius"))); }
			Readback->SetNumberField(TEXT("number_of_pieces"), Circular->NumberOfPieces);
			Readback->SetNumberField(TEXT("period"), Circular->Period);
			Readback->SetNumberField(TEXT("radius"), Circular->Radius);
		}
		else if (Kind == TEXT("menu_anchor"))
		{
			UMenuAnchor* Anchor = Cast<UMenuAnchor>(Widget);
			if (!Anchor) { return NotSupportedWidget(TEXT("MenuAnchor")); }
			if (bStringA)
			{
				const FString Placement = StringA.ToLower();
				EMenuPlacement Value = MenuPlacement_BelowAnchor;
				if (Placement == TEXT("above_anchor") || Placement == TEXT("above")) Value = MenuPlacement_AboveAnchor;
				else if (Placement == TEXT("below_anchor") || Placement == TEXT("below")) Value = MenuPlacement_BelowAnchor;
				else if (Placement == TEXT("centered_below_anchor")) Value = MenuPlacement_CenteredBelowAnchor;
				else if (Placement == TEXT("centered_above_anchor")) Value = MenuPlacement_CenteredAboveAnchor;
				else if (Placement == TEXT("left_of_anchor") || Placement == TEXT("menu_left") || Placement == TEXT("left")) Value = MenuPlacement_MenuLeft;
				else if (Placement == TEXT("right_of_anchor") || Placement == TEXT("menu_right") || Placement == TEXT("right")) Value = MenuPlacement_MenuRight;
				else if (Placement == TEXT("below_right_anchor")) Value = MenuPlacement_BelowRightAnchor;
				else if (Placement == TEXT("above_right_anchor")) Value = MenuPlacement_AboveRightAnchor;
				else if (Placement == TEXT("combo_box")) Value = MenuPlacement_ComboBox;
				else if (Placement == TEXT("combo_box_right")) Value = MenuPlacement_ComboBoxRight;
				else if (Placement == TEXT("center")) Value = MenuPlacement_Center;
				else if (Placement == TEXT("right_left_center")) Value = MenuPlacement_RightLeftCenter;
				else if (Placement == TEXT("match_bottom_left")) Value = MenuPlacement_MatchBottomLeft;
				else
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("placement must be a menu placement name"));
				}
				Anchor->SetPlacement(Value);
				AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("placement")));
			}
			if (bFlagA) { Anchor->bFitInWindow = FlagA; AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("fit_in_window"))); }
			if (MenuClass) { Anchor->MenuClass = MenuClass; AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("menu_class"))); }
			Readback->SetBoolField(TEXT("fit_in_window"), Anchor->bFitInWindow);
			Readback->SetStringField(
				TEXT("menu_class"),
				Anchor->MenuClass ? Anchor->MenuClass->GetPathName() : FString());
		}
		else if (Kind == TEXT("common_button"))
		{
			UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
			if (!Button) { return NotSupportedWidget(TEXT("CommonButtonBase")); }
			if (bFlagA) { Button->SetIsSelectable(FlagA); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("is_selectable"))); }
			if (bFlagB) { Button->SetIsToggleable(FlagB); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("is_toggleable"))); }
			if (bFlagC) { Button->SetIsInteractionEnabled(FlagC); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("is_interaction_enabled"))); }
			if (bFlagD) { Button->SetIsSelected(FlagD); AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("selected"))); }
			if (bA || bB)
			{
				Button->SetMinDimensions(
					bA ? static_cast<int32>(NumberA) : 0,
					bB ? static_cast<int32>(NumberB) : 0);
				AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("min_dimensions")));
			}
			Readback->SetBoolField(TEXT("selected"), Button->GetSelected());
			Readback->SetBoolField(TEXT("interaction_enabled"), Button->IsInteractionEnabled());
		}
		else if (Kind == TEXT("common_activatable"))
		{
			UCommonActivatableWidget* Activatable = Cast<UCommonActivatableWidget>(Widget);
			if (!Activatable) { return NotSupportedWidget(TEXT("CommonActivatableWidget")); }
			if (bVisibilityA || bVisibilityB || bFlagA || bFlagB)
			{
				TSharedPtr<FJsonObject> Patch = MakeShared<FJsonObject>();
				if (bVisibilityA) { Patch->SetStringField(TEXT("ActivatedVisibility"), Ext::VisibilityName(VisibilityA)); }
				if (bVisibilityB) { Patch->SetStringField(TEXT("DeactivatedVisibility"), Ext::VisibilityName(VisibilityB)); }
				if (bFlagA) { Patch->SetBoolField(TEXT("bAutoActivate"), FlagA); }
				if (bFlagB) { Patch->SetBoolField(TEXT("bIsModal"), FlagB); }
				FString PatchError;
				if (!FUnrealMCPUtils::PatchEditableObjectProperties(Widget, Patch, PatchError, nullptr, false))
				{
					return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PatchError);
				}
				if (bVisibilityA) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("activated_visibility"))); }
				if (bVisibilityB) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("deactivated_visibility"))); }
				if (bFlagA) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("auto_activate"))); }
				if (bFlagB) { AppliedValues.Add(MakeShared<FJsonValueString>(TEXT("is_modal"))); }
			}
			const TSharedPtr<FJsonValue> AutoActivateValue = Ext::ReadProperty(Widget, TEXT("bAutoActivate"));
			if (AutoActivateValue.IsValid())
			{
				Readback->SetBoolField(TEXT("auto_activate"), AutoActivateValue->AsBool());
			}
			Readback->SetBoolField(TEXT("is_modal"), Activatable->IsModal());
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
