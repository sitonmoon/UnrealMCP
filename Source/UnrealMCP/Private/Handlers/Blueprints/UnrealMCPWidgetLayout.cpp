#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Blueprint/IUserListEntry.h"
#include "Blueprint/WidgetTree.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/ExpandableArea.h"
#include "Components/Image.h"
#include "Components/InputKeySelector.h"
#include "Components/ListView.h"
#include "Components/ListViewBase.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/RichTextBlock.h"
#include "Components/RichTextBlockDecorator.h"
#include "Components/SafeZoneSlot.h"
#include "Components/ScrollBar.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/Throbber.h"
#include "Components/TileView.h"
#include "Components/Widget.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Layout/Margin.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateTypes.h"
#include "Types/SlateEnums.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "Utils/UnrealMCPWidgetCaps.h"
#include "WidgetBlueprint.h"

namespace _WidgetLayoutHandler
{
	bool Has(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key)
	{
		return Params.IsValid() && Params->HasField(Key);
	}

	bool ReadNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, double& OutValue, FString& OutError)
	{
		const TSharedPtr<FJsonValue> Value = Object.IsValid() ? Object->TryGetField(Key) : nullptr;
		if (!Value.IsValid() || Value->Type != EJson::Number)
		{
			OutError = FString::Printf(TEXT("%s must be a number"), Key);
			return false;
		}
		OutValue = Value->AsNumber();
		if (!FMath::IsFinite(OutValue))
		{
			OutError = FString::Printf(TEXT("%s must be finite"), Key);
			return false;
		}
		return true;
	}

	bool ReadBool(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool& bOutValue, FString& OutError)
	{
		const TSharedPtr<FJsonValue> Value = Object.IsValid() ? Object->TryGetField(Key) : nullptr;
		if (!Value.IsValid() || Value->Type != EJson::Boolean)
		{
			OutError = FString::Printf(TEXT("%s must be a bool"), Key);
			return false;
		}
		bOutValue = Value->AsBool();
		return true;
	}

	bool ReadInt(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, int32& OutValue, FString& OutError)
	{
		double Number = 0.0;
		if (!ReadNumber(Object, Key, Number, OutError))
		{
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded, 1e-6))
		{
			OutError = FString::Printf(TEXT("%s must be an integer"), Key);
			return false;
		}
		OutValue = static_cast<int32>(Rounded);
		return true;
	}

	bool JsonValuesMatch(
		const TSharedPtr<FJsonValue>& Left,
		const TSharedPtr<FJsonValue>& Right)
	{
		if (!Left.IsValid() || !Right.IsValid() || Left->Type != Right->Type)
		{
			return false;
		}
		switch (Left->Type)
		{
		case EJson::Number:
			return FMath::IsNearlyEqual(Left->AsNumber(), Right->AsNumber(), 1e-4);
		case EJson::Boolean:
			return Left->AsBool() == Right->AsBool();
		case EJson::String:
			return Left->AsString() == Right->AsString();
		case EJson::Object:
		{
			const TSharedPtr<FJsonObject> LeftObject = Left->AsObject();
			const TSharedPtr<FJsonObject> RightObject = Right->AsObject();
			if (!LeftObject.IsValid() || !RightObject.IsValid())
			{
				return false;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : LeftObject->Values)
			{
				if (!JsonValuesMatch(Pair.Value, RightObject->TryGetField(Pair.Key)))
				{
					return false;
				}
			}
			return true;
		}
		case EJson::Array:
		{
			const TArray<TSharedPtr<FJsonValue>>& LeftArray = Left->AsArray();
			const TArray<TSharedPtr<FJsonValue>>& RightArray = Right->AsArray();
			if (LeftArray.Num() != RightArray.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < LeftArray.Num(); ++Index)
			{
				if (!JsonValuesMatch(LeftArray[Index], RightArray[Index]))
				{
					return false;
				}
			}
			return true;
		}
		default:
			return false;
		}
	}

	bool ReadPreset(const FString& Name, FAnchors& OutAnchors)
	{
		static const TMap<FString, FAnchors> Presets = {
			{TEXT("fill"), FAnchors(0.0f, 0.0f, 1.0f, 1.0f)},
			{TEXT("stretch_horizontal"), FAnchors(0.0f, 0.0f, 1.0f, 0.0f)},
			{TEXT("stretch_vertical"), FAnchors(0.0f, 0.0f, 0.0f, 1.0f)},
			{TEXT("top_left"), FAnchors(0.0f, 0.0f, 0.0f, 0.0f)},
			{TEXT("top_center"), FAnchors(0.5f, 0.0f, 0.5f, 0.0f)},
			{TEXT("top_right"), FAnchors(1.0f, 0.0f, 1.0f, 0.0f)},
			{TEXT("middle_left"), FAnchors(0.0f, 0.5f, 0.0f, 0.5f)},
			{TEXT("center"), FAnchors(0.5f, 0.5f, 0.5f, 0.5f)},
			{TEXT("middle_right"), FAnchors(1.0f, 0.5f, 1.0f, 0.5f)},
			{TEXT("bottom_left"), FAnchors(0.0f, 1.0f, 0.0f, 1.0f)},
			{TEXT("bottom_center"), FAnchors(0.5f, 1.0f, 0.5f, 1.0f)},
			{TEXT("bottom_right"), FAnchors(1.0f, 1.0f, 1.0f, 1.0f)},
		};
		const FAnchors* Found = Presets.Find(Name.ToLower());
		if (!Found)
		{
			return false;
		}
		OutAnchors = *Found;
		return true;
	}

	bool ReadAnchors(const TSharedPtr<FJsonValue>& Value, FAnchors& OutAnchors, FString& OutError)
	{
		if (!Value.IsValid())
		{
			OutError = TEXT("anchors must be a preset name or an object");
			return false;
		}
		if (Value->Type == EJson::String)
		{
			if (!ReadPreset(Value->AsString(), OutAnchors))
			{
				OutError = TEXT("anchors must be fill, stretch_horizontal, stretch_vertical, top_left, top_center, top_right, middle_left, center, middle_right, bottom_left, bottom_center, or bottom_right");
				return false;
			}
			return true;
		}
		if (Value->Type != EJson::Object)
		{
			OutError = TEXT("anchors must be a preset name or an object");
			return false;
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			OutError = TEXT("anchors must be an object with min_x, min_y, max_x, and max_y");
			return false;
		}
		double MinX = 0.0;
		double MinY = 0.0;
		double MaxX = 0.0;
		double MaxY = 0.0;
		if (!ReadNumber(*Object, TEXT("min_x"), MinX, OutError)
			|| !ReadNumber(*Object, TEXT("min_y"), MinY, OutError)
			|| !ReadNumber(*Object, TEXT("max_x"), MaxX, OutError)
			|| !ReadNumber(*Object, TEXT("max_y"), MaxY, OutError))
		{
			return false;
		}
		OutAnchors = FAnchors(MinX, MinY, MaxX, MaxY);
		return true;
	}

	bool ReadMargin(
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
		const bool bHasLeft = Object->HasField(TEXT("left"));
		const bool bHasTop = Object->HasField(TEXT("top"));
		const bool bHasRight = Object->HasField(TEXT("right"));
		const bool bHasBottom = Object->HasField(TEXT("bottom"));
		if (bRequireAll && !(bHasLeft && bHasTop && bHasRight && bHasBottom))
		{
			OutError = TEXT("left, top, right, and bottom are required");
			return false;
		}
		if ((bHasLeft && !ReadNumber(Object, TEXT("left"), Left, OutError))
			|| (bHasTop && !ReadNumber(Object, TEXT("top"), Top, OutError))
			|| (bHasRight && !ReadNumber(Object, TEXT("right"), Right, OutError))
			|| (bHasBottom && !ReadNumber(Object, TEXT("bottom"), Bottom, OutError)))
		{
			return false;
		}
		if (!bHasLeft && !bHasTop && !bHasRight && !bHasBottom)
		{
			OutError = TEXT("at least one of left, top, right, or bottom is required");
			return false;
		}
		OutMargin = FMargin(Left, Top, Right, Bottom);
		return true;
	}

	bool ReadAlignment(
		const TSharedPtr<FJsonObject>& Object,
		const FVector2D& Current,
		FVector2D& OutAlignment,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = TEXT("alignment must be an object with x and y");
			return false;
		}
		FVector2D Result = Current;
		double X = Result.X;
		double Y = Result.Y;
		const bool bHasX = Object->HasField(TEXT("x"));
		const bool bHasY = Object->HasField(TEXT("y"));
		if (!bHasX && !bHasY)
		{
			OutError = TEXT("alignment requires x, y, or both");
			return false;
		}
		if ((bHasX && !ReadNumber(Object, TEXT("x"), X, OutError))
			|| (bHasY && !ReadNumber(Object, TEXT("y"), Y, OutError)))
		{
			return false;
		}
		Result.X = X;
		Result.Y = Y;
		OutAlignment = Result;
		return true;
	}

	bool ReadEnumIndex(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		const TArray<FString>& Allowed,
		int32& OutIndex,
		FString& OutError)
	{
		const FString Value = FUnrealMCPUtils::GetStringParam(Params, Key).ToLower();
		for (int32 Index = 0; Index < Allowed.Num(); ++Index)
		{
			if (Allowed[Index] == Value)
			{
				OutIndex = Index;
				return true;
			}
		}
		OutError = FString::Printf(
			TEXT("%s must be %s"), Key, *FString::Join(Allowed, TEXT(", ")));
		return false;
	}

	bool CheckKeys(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<FString>& Allowed,
		const TCHAR* SlotClassName,
		FUnrealMCPResult& OutError)
	{
		if (!Params.IsValid())
		{
			return true;
		}
		static const TSet<FString> Common = {
			TEXT("path"),
			TEXT("name"),
			TEXT("compile"),
			TEXT("save"),
		};
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Params->Values)
		{
			if (Common.Contains(Pair.Key) || Allowed.Contains(Pair.Key))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Pair.Key);
			Details->SetStringField(TEXT("slot_class"), SlotClassName);
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const FString& Key : Allowed)
			{
				Values.Add(MakeShared<FJsonValueString>(Key));
			}
			Details->SetArrayField(TEXT("allowed"), Values);
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("'%s' is not supported by %s"), *Pair.Key, SlotClassName),
				Details);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> SlotPayload(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		const TArray<FString>& Applied)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Widget->GetName());
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(
			TEXT("slot_class"),
			Widget->Slot && Widget->Slot->GetClass() ? Widget->Slot->GetClass()->GetName() : FString());
		TArray<TSharedPtr<FJsonValue>> AppliedValues;
		for (const FString& Key : Applied)
		{
			AppliedValues.Add(MakeShared<FJsonValueString>(Key));
		}
		Payload->SetArrayField(TEXT("applied"), AppliedValues);
		TSharedPtr<FJsonObject> SlotProperties;
		FString SlotError;
		const TSharedPtr<FJsonObject> SlotLayout =
			_WidgetLayoutHandler::BuildSlotLayoutJson(Widget->Slot);
		if (SlotLayout.IsValid())
		{
			Payload->SetObjectField(TEXT("slot_layout"), SlotLayout);
		}
		if (Widget->Slot && FUnrealMCPUtils::EditableObjectToJson(Widget->Slot, SlotProperties, SlotError))
		{
			Payload->SetObjectField(TEXT("slot_properties"), SlotProperties);
		}
		return Payload;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetSlotLayout(const TSharedPtr<FJsonObject>& Params) const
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
	UPanelSlot* Slot = Widget->Slot;
	if (!Slot)
	{
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Widget '%s' has no panel slot"), *Widget->GetName()));
	}

	const FString SlotClassName = Slot->GetClass() ? Slot->GetClass()->GetName() : FString();
	TArray<FString> Applied;

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
	{
		static const TArray<FString> Allowed = {
			TEXT("anchors"),
			TEXT("offsets"),
			TEXT("alignment"),
			TEXT("auto_size"),
			TEXT("z_order"),
		};
		FUnrealMCPResult KeyError;
		if (!_WidgetLayoutHandler::CheckKeys(Params, Allowed, *SlotClassName, KeyError))
		{
			return KeyError;
		}

		FAnchorData Layout = CanvasSlot->GetLayout();
		bool bLayoutChanged = false;
		bool bHasAutoSize = false;
		bool bAutoSize = CanvasSlot->GetAutoSize();
		bool bHasZOrder = false;
		int32 ZOrder = 0;
		if (_WidgetLayoutHandler::Has(Params, TEXT("anchors")))
		{
			if (!_WidgetLayoutHandler::ReadAnchors(Params->TryGetField(TEXT("anchors")), Layout.Anchors, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			bLayoutChanged = true;
			Applied.Add(TEXT("anchors"));
		}
		if (_WidgetLayoutHandler::Has(Params, TEXT("offsets")))
		{
			const TSharedPtr<FJsonObject> Offsets = FUnrealMCPUtils::GetObjectParam(Params, TEXT("offsets"));
			if (!_WidgetLayoutHandler::ReadMargin(Offsets, Layout.Offsets, false, Layout.Offsets, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			bLayoutChanged = true;
			Applied.Add(TEXT("offsets"));
		}
		if (_WidgetLayoutHandler::Has(Params, TEXT("alignment")))
		{
			const TSharedPtr<FJsonObject> Alignment = FUnrealMCPUtils::GetObjectParam(Params, TEXT("alignment"));
			if (!_WidgetLayoutHandler::ReadAlignment(Alignment, Layout.Alignment, Layout.Alignment, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			bLayoutChanged = true;
			Applied.Add(TEXT("alignment"));
		}
		if (_WidgetLayoutHandler::Has(Params, TEXT("auto_size")))
		{
			if (!_WidgetLayoutHandler::ReadBool(Params, TEXT("auto_size"), bAutoSize, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			bHasAutoSize = true;
			Applied.Add(TEXT("auto_size"));
		}
		if (_WidgetLayoutHandler::Has(Params, TEXT("z_order")))
		{
			if (!_WidgetLayoutHandler::ReadInt(Params, TEXT("z_order"), ZOrder, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			bHasZOrder = true;
			Applied.Add(TEXT("z_order"));
		}
		if (Applied.Num() == 0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("at least one of anchors, offsets, alignment, auto_size, or z_order is required"));
		}

		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		TSharedPtr<FJsonObject> Payload;
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Slot Layout")));
			FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
			FUnrealMCPUtils::PrepareTransactional(Slot);
			if (bLayoutChanged)
			{
				CanvasSlot->SetLayout(Layout);
			}
			if (bHasAutoSize)
			{
				CanvasSlot->SetAutoSize(bAutoSize);
			}
			if (bHasZOrder)
			{
				CanvasSlot->SetZOrder(ZOrder);
			}

			const FAnchorData Actual = CanvasSlot->GetLayout();
			const bool bAnchorsMatch = !_WidgetLayoutHandler::Has(Params, TEXT("anchors"))
				|| (FMath::IsNearlyEqual(Actual.Anchors.Minimum.X, Layout.Anchors.Minimum.X)
					&& FMath::IsNearlyEqual(Actual.Anchors.Minimum.Y, Layout.Anchors.Minimum.Y)
					&& FMath::IsNearlyEqual(Actual.Anchors.Maximum.X, Layout.Anchors.Maximum.X)
					&& FMath::IsNearlyEqual(Actual.Anchors.Maximum.Y, Layout.Anchors.Maximum.Y));
			const bool bOffsetsMatch = !_WidgetLayoutHandler::Has(Params, TEXT("offsets"))
				|| (FMath::IsNearlyEqual(Actual.Offsets.Left, Layout.Offsets.Left)
					&& FMath::IsNearlyEqual(Actual.Offsets.Top, Layout.Offsets.Top)
					&& FMath::IsNearlyEqual(Actual.Offsets.Right, Layout.Offsets.Right)
					&& FMath::IsNearlyEqual(Actual.Offsets.Bottom, Layout.Offsets.Bottom));
			const bool bAlignmentMatch = !_WidgetLayoutHandler::Has(Params, TEXT("alignment"))
				|| (FMath::IsNearlyEqual(Actual.Alignment.X, Layout.Alignment.X)
					&& FMath::IsNearlyEqual(Actual.Alignment.Y, Layout.Alignment.Y));
			const bool bAutoSizeMatch = !bHasAutoSize
				|| CanvasSlot->GetAutoSize() == bAutoSize;
			const bool bZOrderMatch = !bHasZOrder || CanvasSlot->GetZOrder() == ZOrder;
			if (!bAnchorsMatch || !bOffsetsMatch || !bAlignmentMatch || !bAutoSizeMatch || !bZOrderMatch)
			{
				Transaction.Cancel();
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("slot_class"), SlotClassName);
				Details->SetNumberField(TEXT("requested_z_order"), ZOrder);
				Details->SetNumberField(TEXT("actual_z_order"), CanvasSlot->GetZOrder());
				return FUnrealMCPResult::Error(
					TEXT("SlotLayoutFailed"), TEXT("The canvas slot did not keep the requested layout"), Details);
			}
			Payload = _WidgetLayoutHandler::SlotPayload(WidgetBlueprint, Widget, Applied);
		}
		return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	}

	const bool bGridSlot = SlotClassName == TEXT("GridSlot");
	const bool bUniformGridSlot = SlotClassName == TEXT("UniformGridSlot");
	const bool bBoxSlot = SlotClassName == TEXT("HorizontalBoxSlot")
		|| SlotClassName == TEXT("VerticalBoxSlot");
	const bool bWrapBoxSlot = SlotClassName == TEXT("WrapBoxSlot");
	const bool bSafeZoneSlot = SlotClassName == TEXT("SafeZoneSlot");
	const TArray<FString> Allowed = _WidgetLayoutHandler::SlotAllowedKeys(SlotClassName);
	FUnrealMCPResult KeyError;
	if (!_WidgetLayoutHandler::CheckKeys(Params, Allowed, *SlotClassName, KeyError))
	{
		return KeyError;
	}

	TSharedPtr<FJsonObject> Values = MakeShared<FJsonObject>();
	static const TArray<FString> Horizontal = {
		TEXT("fill"), TEXT("left"), TEXT("center"), TEXT("right")};
	static const TArray<FString> Vertical = {
		TEXT("fill"), TEXT("top"), TEXT("center"), TEXT("bottom")};

	if (_WidgetLayoutHandler::Has(Params, TEXT("padding")))
	{
		const TSharedPtr<FJsonObject> Padding = FUnrealMCPUtils::GetObjectParam(Params, TEXT("padding"));
		FMargin Margin;
		if (!_WidgetLayoutHandler::ReadMargin(Padding, FMargin(), true, Margin, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		TSharedPtr<FJsonObject> MarginJson = MakeShared<FJsonObject>();
		MarginJson->SetNumberField(TEXT("left"), Margin.Left);
		MarginJson->SetNumberField(TEXT("top"), Margin.Top);
		MarginJson->SetNumberField(TEXT("right"), Margin.Right);
		MarginJson->SetNumberField(TEXT("bottom"), Margin.Bottom);
		Values->SetObjectField(TEXT("padding"), MarginJson);
		Applied.Add(TEXT("padding"));
	}
	if (_WidgetLayoutHandler::Has(Params, TEXT("horizontal_alignment")))
	{
		int32 Index = 0;
		if (!_WidgetLayoutHandler::ReadEnumIndex(Params, TEXT("horizontal_alignment"), Horizontal, Index, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		Values->SetNumberField(
			bSafeZoneSlot ? TEXT("hAlign") : TEXT("horizontalAlignment"), Index);
		Applied.Add(TEXT("horizontal_alignment"));
	}
	if (_WidgetLayoutHandler::Has(Params, TEXT("vertical_alignment")))
	{
		int32 Index = 0;
		if (!_WidgetLayoutHandler::ReadEnumIndex(Params, TEXT("vertical_alignment"), Vertical, Index, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		Values->SetNumberField(
			bSafeZoneSlot ? TEXT("vAlign") : TEXT("verticalAlignment"), Index);
		Applied.Add(TEXT("vertical_alignment"));
	}
	if (bSafeZoneSlot && _WidgetLayoutHandler::Has(Params, TEXT("title_safe")))
	{
		bool bTitleSafe = false;
		if (!_WidgetLayoutHandler::ReadBool(Params, TEXT("title_safe"), bTitleSafe, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		Values->SetBoolField(TEXT("bIsTitleSafe"), bTitleSafe);
		Applied.Add(TEXT("title_safe"));
	}
	if (bSafeZoneSlot && _WidgetLayoutHandler::Has(Params, TEXT("safe_area_scale")))
	{
		const TSharedPtr<FJsonObject> ScaleObject =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("safe_area_scale"));
		FMargin Scale;
		if (!_WidgetLayoutHandler::ReadMargin(ScaleObject, FMargin(), true, Scale, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		TSharedPtr<FJsonObject> ScaleJson = MakeShared<FJsonObject>();
		ScaleJson->SetNumberField(TEXT("left"), Scale.Left);
		ScaleJson->SetNumberField(TEXT("top"), Scale.Top);
		ScaleJson->SetNumberField(TEXT("right"), Scale.Right);
		ScaleJson->SetNumberField(TEXT("bottom"), Scale.Bottom);
		Values->SetObjectField(TEXT("safeAreaScale"), ScaleJson);
		Applied.Add(TEXT("safe_area_scale"));
	}
	if (bBoxSlot && _WidgetLayoutHandler::Has(Params, TEXT("size")))
	{
		const TSharedPtr<FJsonObject> SizeObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("size"));
		double Value = 1.0;
		if (!_WidgetLayoutHandler::ReadNumber(SizeObject, TEXT("value"), Value, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (Value < 0.0 || Value > 1.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("size.value must be from 0 to 1"));
		}
		FString Rule = FUnrealMCPUtils::GetStringParam(SizeObject, TEXT("rule"), TEXT("fill")).ToLower();
		int32 RuleIndex = 1;
		if (Rule == TEXT("fill"))
		{
			RuleIndex = 1;
		}
		else if (Rule == TEXT("auto") || Rule == TEXT("automatic"))
		{
			RuleIndex = 0;
		}
		else
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("size.rule must be auto, automatic, or fill"));
		}
		TSharedPtr<FJsonObject> SizeJson = MakeShared<FJsonObject>();
		SizeJson->SetNumberField(TEXT("value"), Value);
		SizeJson->SetNumberField(TEXT("sizeRule"), RuleIndex);
		Values->SetObjectField(TEXT("size"), SizeJson);
		Applied.Add(TEXT("size"));
	}
	if (bWrapBoxSlot && _WidgetLayoutHandler::Has(Params, TEXT("fill_empty_space")))
	{
		bool bFill = false;
		if (!_WidgetLayoutHandler::ReadBool(
				Params, TEXT("fill_empty_space"), bFill, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		Values->SetBoolField(TEXT("bFillEmptySpace"), bFill);
		Applied.Add(TEXT("fill_empty_space"));
	}
	if (bWrapBoxSlot && _WidgetLayoutHandler::Has(Params, TEXT("fill_span_when_less_than")))
	{
		double Span = 0.0;
		if (!_WidgetLayoutHandler::ReadNumber(
				Params, TEXT("fill_span_when_less_than"), Span, Error)
			|| !FMath::IsFinite(Span) || Span < 0.0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("fill_span_when_less_than must be a finite number >= 0"));
		}
		Values->SetNumberField(TEXT("fillSpanWhenLessThan"), Span);
		Applied.Add(TEXT("fill_span_when_less_than"));
	}
	if (bGridSlot && _WidgetLayoutHandler::Has(Params, TEXT("layer")))
	{
		int32 Layer = 0;
		if (!_WidgetLayoutHandler::ReadInt(Params, TEXT("layer"), Layer, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (Layer < 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer must be >= 0"));
		}
		Values->SetNumberField(TEXT("layer"), Layer);
		Applied.Add(TEXT("layer"));
	}
	if (bGridSlot && _WidgetLayoutHandler::Has(Params, TEXT("nudge")))
	{
		const TSharedPtr<FJsonObject> NudgeObject =
			FUnrealMCPUtils::GetObjectParam(Params, TEXT("nudge"));
		double X = 0.0;
		double Y = 0.0;
		if (!_WidgetLayoutHandler::ReadNumber(NudgeObject, TEXT("x"), X, Error)
			|| !_WidgetLayoutHandler::ReadNumber(NudgeObject, TEXT("y"), Y, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		TSharedPtr<FJsonObject> NudgeJson = MakeShared<FJsonObject>();
		NudgeJson->SetNumberField(TEXT("x"), X);
		NudgeJson->SetNumberField(TEXT("y"), Y);
		Values->SetObjectField(TEXT("nudge"), NudgeJson);
		Applied.Add(TEXT("nudge"));
	}
	if (bGridSlot || bUniformGridSlot)
	{
		struct FIntKey
		{
			const TCHAR* Parameter;
			const TCHAR* Property;
		};
		const FIntKey IntKeys[] = {
			{TEXT("row"), TEXT("row")},
			{TEXT("column"), TEXT("column")},
			{TEXT("row_span"), TEXT("rowSpan")},
			{TEXT("column_span"), TEXT("columnSpan")},
		};
		for (const FIntKey& Pair : IntKeys)
		{
			if (!_WidgetLayoutHandler::Has(Params, Pair.Parameter))
			{
				continue;
			}
			if (!bGridSlot && (FCString::Strcmp(Pair.Parameter, TEXT("row_span")) == 0
				|| FCString::Strcmp(Pair.Parameter, TEXT("column_span")) == 0))
			{
				continue;
			}
			int32 Value = 0;
			if (!_WidgetLayoutHandler::ReadInt(Params, Pair.Parameter, Value, Error))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			if (Value < 0)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s must be >= 0"), Pair.Parameter));
			}
			Values->SetNumberField(Pair.Property, Value);
			Applied.Add(Pair.Parameter);
		}
	}
	if (Applied.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("at least one layout field is required"));
	}
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Slot, Values, Error, nullptr, true))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Slot Layout")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Slot);
		TArray<FString> PropertyApplied;
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Slot, Values, Error, &PropertyApplied))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (USafeZoneSlot* SafeZoneSlot = Cast<USafeZoneSlot>(Slot))
		{
			SafeZoneSlot->SynchronizeProperties();
		}
		auto VerifyEnumField = [&](const TCHAR* Parameter, const TCHAR* PropertyName) -> bool
		{
			if (!_WidgetLayoutHandler::Has(Params, Parameter))
			{
				return true;
			}
			const TSharedPtr<FJsonValue> Requested = Values->TryGetField(Parameter);
			if (!Requested.IsValid() || Requested->Type != EJson::Number)
			{
				return false;
			}
			FProperty* Property = Slot->GetClass()->FindPropertyByName(FName(PropertyName));
			FByteProperty* ByteProperty = CastField<FByteProperty>(Property);
			if (!ByteProperty)
			{
				return false;
			}
			return ByteProperty->GetPropertyValue_InContainer(Slot)
				== static_cast<uint8>(Requested->AsNumber());
		};
		auto VerifyJsonField = [&](const TCHAR* ValueKey, const TCHAR* PropertyName) -> bool
		{
			TSharedPtr<FJsonValue> Actual;
			FString VerifyError;
			if (!FUnrealMCPUtils::EditablePropertyToJson(Slot, PropertyName, Actual, VerifyError))
			{
				return false;
			}
			return _WidgetLayoutHandler::JsonValuesMatch(Values->TryGetField(ValueKey), Actual);
		};
		struct FVerifyKey
		{
			const TCHAR* Parameter;
			const TCHAR* ValueKey;
			const TCHAR* Property;
		};
		const FVerifyKey VerifyKeys[] = {
			{TEXT("padding"), TEXT("padding"), TEXT("padding")},
			{TEXT("title_safe"), TEXT("bIsTitleSafe"), TEXT("bIsTitleSafe")},
			{TEXT("safe_area_scale"), TEXT("safeAreaScale"), TEXT("safeAreaScale")},
			{TEXT("nudge"), TEXT("nudge"), TEXT("nudge")},
			{TEXT("row"), TEXT("row"), TEXT("row")},
			{TEXT("column"), TEXT("column"), TEXT("column")},
			{TEXT("row_span"), TEXT("rowSpan"), TEXT("rowSpan")},
			{TEXT("column_span"), TEXT("columnSpan"), TEXT("columnSpan")},
			{TEXT("layer"), TEXT("layer"), TEXT("layer")},
			{TEXT("fill_empty_space"), TEXT("bFillEmptySpace"), TEXT("bFillEmptySpace")},
			{TEXT("fill_span_when_less_than"), TEXT("fillSpanWhenLessThan"), TEXT("fillSpanWhenLessThan")}};
		for (const FVerifyKey& Key : VerifyKeys)
		{
			if (!_WidgetLayoutHandler::Has(Params, Key.Parameter)
				|| VerifyJsonField(Key.ValueKey, Key.Property))
			{
				continue;
			}
			Transaction.Cancel();
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("slot_class"), SlotClassName);
			Details->SetStringField(TEXT("parameter"), Key.Parameter);
			return FUnrealMCPResult::Error(
				TEXT("SlotLayoutFailed"),
				FString::Printf(TEXT("%s did not keep the requested value"), Key.Parameter),
				Details);
		}
		const TCHAR* HAlignProperty = bSafeZoneSlot ? TEXT("HAlign") : TEXT("horizontalAlignment");
		const TCHAR* VAlignProperty = bSafeZoneSlot ? TEXT("VAlign") : TEXT("verticalAlignment");
		const TCHAR* HAlignValue = bSafeZoneSlot ? TEXT("hAlign") : TEXT("horizontalAlignment");
		const TCHAR* VAlignValue = bSafeZoneSlot ? TEXT("vAlign") : TEXT("verticalAlignment");
		const bool bHAlignOk = !_WidgetLayoutHandler::Has(Params, TEXT("horizontal_alignment"))
			|| VerifyEnumField(HAlignValue, HAlignProperty);
		const bool bVAlignOk = !_WidgetLayoutHandler::Has(Params, TEXT("vertical_alignment"))
			|| VerifyEnumField(VAlignValue, VAlignProperty);
		if (!bHAlignOk || !bVAlignOk)
		{
			Transaction.Cancel();
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("slot_class"), SlotClassName);
			Details->SetStringField(
				TEXT("parameter"),
				!bHAlignOk ? TEXT("horizontal_alignment") : TEXT("vertical_alignment"));
			return FUnrealMCPResult::Error(
				TEXT("SlotLayoutFailed"), TEXT("alignment did not keep the requested value"), Details);
		}
		Payload = _WidgetLayoutHandler::SlotPayload(WidgetBlueprint, Widget, Applied);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

namespace _WidgetLayoutHandler
{
	const int32 MaxBuildNodes = 500;
	const int32 MaxBuildDepth = 32;

	struct FBuildNode
	{
		UClass* Class = nullptr;
		FString Name;
		FString Slot;
		bool bHasVariable = false;
		bool bVariable = false;
		TSharedPtr<FJsonObject> Properties;
		TSharedPtr<FJsonObject> SlotProperties;
		TArray<TSharedPtr<FBuildNode>> Children;
	};

	const TCHAR* const BuildNodeKeys[] = {
		TEXT("class"),
		TEXT("name"),
		TEXT("slot"),
		TEXT("is_variable"),
		TEXT("properties"),
		TEXT("slot_properties"),
		TEXT("children"),
	};

	FUnrealMCPResult NodeError(
		const FString& Code,
		const FString& Message,
		const FString& NodePath,
		const TArray<FString>* Allowed = nullptr,
		const FString& Parameter = FString())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("node"), NodePath);
		if (!Parameter.IsEmpty())
		{
			Details->SetStringField(TEXT("parameter"), Parameter);
		}
		if (Allowed)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const FString& Key : *Allowed)
			{
				Values.Add(MakeShared<FJsonValueString>(Key));
			}
			Details->SetArrayField(TEXT("allowed"), Values);
		}
		return FUnrealMCPResult::Error(Code, Message, Details);
	}

	const TCHAR* PropertyFailureCode(const FString& Error)
	{
		if (Error.Contains(TEXT("not editable")))
		{
			return TEXT("PropertyNotEditable");
		}
		if (Error.Contains(TEXT("not found")))
		{
			return TEXT("PropertyNotFound");
		}
		return TEXT("InvalidRequest");
	}

	bool ParseBuildNode(
		const TSharedPtr<FJsonObject>& Object,
		UWidgetBlueprint* WidgetBlueprint,
		const FString& NodePath,
		bool bIsRoot,
		int32 Depth,
		int32& NodeCount,
		TSet<FString>& Names,
		TSharedPtr<FBuildNode>& OutNode,
		FUnrealMCPResult& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = NodeError(TEXT("InvalidRequest"), TEXT("node must be an object"), NodePath);
			return false;
		}
		++NodeCount;
		if (NodeCount > MaxBuildNodes)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("max_items"), MaxBuildNodes);
			Details->SetNumberField(TEXT("got"), NodeCount);
			OutError = FUnrealMCPResult::Error(
				TEXT("TooManyItems"),
				FString::Printf(TEXT("widget_build accepts at most %d nodes"), MaxBuildNodes),
				Details);
			return false;
		}
		if (Depth > MaxBuildDepth)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("node"), NodePath);
			Details->SetStringField(TEXT("parameter"), TEXT("children"));
			Details->SetNumberField(TEXT("max_depth"), MaxBuildDepth);
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("widget_build supports at most %d nested levels"), MaxBuildDepth),
				Details);
			return false;
		}

		TArray<FString> Allowed;
		for (const TCHAR* Key : BuildNodeKeys)
		{
			Allowed.Add(Key);
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
		{
			if (!Allowed.Contains(Pair.Key))
			{
				OutError = NodeError(
					TEXT("UnknownParameter"),
					FString::Printf(TEXT("Unknown field '%s' in node %s"), *Pair.Key, *NodePath),
					NodePath,
					&Allowed,
					Pair.Key);
				return false;
			}
		}

		FString ClassName;
		if (!Object->TryGetStringField(TEXT("class"), ClassName) || ClassName.IsEmpty())
		{
			OutError = NodeError(TEXT("InvalidRequest"), TEXT("class is required"), NodePath, nullptr, TEXT("class"));
			return false;
		}
		FString ClassError;
		UClass* WidgetClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
		if (!WidgetClass)
		{
			OutError = FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
			return false;
		}
		if (!FUnrealMCPUtils::IsInstantiableWidgetClass(WidgetClass, ClassError))
		{
			OutError = NodeError(TEXT("InvalidWidgetClass"), ClassError, NodePath, nullptr, TEXT("class"));
			return false;
		}

		FString Name;
		if (Object->HasField(TEXT("name")))
		{
			if (!Object->TryGetStringField(TEXT("name"), Name))
			{
				OutError = NodeError(TEXT("InvalidRequest"), TEXT("name must be a string"), NodePath, nullptr, TEXT("name"));
				return false;
			}
			if (!Name.IsEmpty())
			{
				if (!FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS))
				{
					OutError = NodeError(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("Widget name '%s' contains invalid characters"), *Name),
						NodePath,
						nullptr,
						TEXT("name"));
					return false;
				}
				if (Names.Contains(Name.ToLower()))
				{
					OutError = NodeError(
						TEXT("NameConflict"),
						FString::Printf(TEXT("Widget '%s' is repeated in the build"), *Name),
						NodePath,
						nullptr,
						TEXT("name"));
					return false;
				}
				Names.Add(Name.ToLower());
			}
		}

		FString Slot;
		if (Object->HasField(TEXT("slot")))
		{
			if (!Object->TryGetStringField(TEXT("slot"), Slot))
			{
				OutError = NodeError(TEXT("InvalidRequest"), TEXT("slot must be a string"), NodePath, nullptr, TEXT("slot"));
				return false;
			}
			if (bIsRoot && !Slot.IsEmpty())
			{
				OutError = NodeError(TEXT("InvalidRequest"), TEXT("the root node cannot have a slot"), NodePath, nullptr, TEXT("slot"));
				return false;
			}
		}

		bool bHasVariable = false;
		bool bVariable = false;
		if (Object->HasField(TEXT("is_variable")))
		{
			if (!Object->TryGetBoolField(TEXT("is_variable"), bVariable))
			{
				OutError = NodeError(
					TEXT("InvalidRequest"), TEXT("is_variable must be a bool"), NodePath, nullptr, TEXT("is_variable"));
				return false;
			}
			bHasVariable = true;
		}

		TSharedPtr<FJsonObject> Properties;
		if (Object->HasField(TEXT("properties")))
		{
			Properties = FUnrealMCPUtils::GetObjectParam(Object, TEXT("properties"));
			if (!Properties.IsValid())
			{
				OutError = NodeError(
					TEXT("InvalidRequest"), TEXT("properties must be an object"), NodePath, nullptr, TEXT("properties"));
				return false;
			}
			FString PropertyError;
			if (!FUnrealMCPUtils::PatchEditableObjectProperties(
					WidgetClass->GetDefaultObject(), Properties, PropertyError, nullptr, true))
			{
				OutError = NodeError(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s: %s"), *NodePath, *PropertyError),
					NodePath,
					nullptr,
					TEXT("properties"));
				return false;
			}
		}

		TSharedPtr<FJsonObject> SlotProperties;
		if (Object->HasField(TEXT("slot_properties")))
		{
			SlotProperties = FUnrealMCPUtils::GetObjectParam(Object, TEXT("slot_properties"));
			if (!SlotProperties.IsValid())
			{
				OutError = NodeError(
					TEXT("InvalidRequest"),
					TEXT("slot_properties must be an object"),
					NodePath,
					nullptr,
					TEXT("slot_properties"));
				return false;
			}
		}

		TSharedPtr<FBuildNode> Node = MakeShared<FBuildNode>();
		Node->Class = WidgetClass;
		Node->Name = Name;
		Node->Slot = Slot;
		Node->bHasVariable = bHasVariable;
		Node->bVariable = bVariable;
		Node->Properties = Properties;
		Node->SlotProperties = SlotProperties;

		if (Object->HasField(TEXT("children")))
		{
			const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
			if (!Object->TryGetArrayField(TEXT("children"), Children) || !Children)
			{
				OutError = NodeError(
					TEXT("InvalidRequest"), TEXT("children must be an array"), NodePath, nullptr, TEXT("children"));
				return false;
			}
			for (int32 Index = 0; Index < Children->Num(); ++Index)
			{
				const TSharedPtr<FJsonValue>& ChildValue = (*Children)[Index];
				const TSharedPtr<FJsonObject>* ChildObject = nullptr;
				if (!ChildValue.IsValid()
					|| !ChildValue->TryGetObject(ChildObject)
					|| !ChildObject
					|| !ChildObject->IsValid())
				{
					OutError = NodeError(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("children[%d] must be an object"), Index),
						NodePath,
						nullptr,
						TEXT("children"));
					return false;
				}
				TSharedPtr<FBuildNode> Child;
				if (!ParseBuildNode(
						*ChildObject,
						WidgetBlueprint,
						FString::Printf(TEXT("%s.children[%d]"), *NodePath, Index),
						false,
						Depth + 1,
						NodeCount,
						Names,
						Child,
						OutError))
				{
					return false;
				}
				Node->Children.Add(Child);
			}
		}

		OutNode = Node;
		return true;
	}

	void RemoveBindingsFor(UWidgetBlueprint* WidgetBlueprint, const FString& ObjectName)
	{
		for (int32 BindingIndex = WidgetBlueprint->Bindings.Num() - 1; BindingIndex >= 0; --BindingIndex)
		{
			if (WidgetBlueprint->Bindings[BindingIndex].ObjectName == ObjectName)
			{
				WidgetBlueprint->Bindings.RemoveAt(BindingIndex);
			}
		}
	}

	void DetachExistingRoot(
		UWidgetBlueprint* WidgetBlueprint,
		TArray<FString>& OutRemoved,
		TArray<UWidget*>& OutRemovedWidgets,
		UWidget*& OutOldRoot)
	{
		UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
		OutOldRoot = WidgetTree ? WidgetTree->RootWidget : nullptr;
		if (!OutOldRoot)
		{
			return;
		}
		OutRemovedWidgets.Add(OutOldRoot);
		UWidgetTree::GetChildWidgets(OutOldRoot, OutRemovedWidgets);
		for (UWidget* Widget : OutRemovedWidgets)
		{
			if (Widget)
			{
				OutRemoved.Add(Widget->GetName());
			}
		}
		FUnrealMCPUtils::PrepareTransactional(WidgetTree);
		WidgetTree->RootWidget = nullptr;
	}

	void CleanupRemovedRoot(
		UWidgetBlueprint* WidgetBlueprint,
		const TArray<UWidget*>& RemovedWidgets)
	{
		for (UWidget* Widget : RemovedWidgets)
		{
			if (!Widget)
			{
				continue;
			}
			RemoveBindingsFor(WidgetBlueprint, Widget->GetName());
			if (FBlueprintEditorUtils::IsVariableUsed(WidgetBlueprint, Widget->GetFName()))
			{
				FBlueprintEditorUtils::RemoveVariableNodes(WidgetBlueprint, Widget->GetFName());
			}
			FUnrealMCPUtils::PrepareTransactional(Widget);
		}
	}

	bool ConstructNode(
		const TSharedPtr<FBuildNode>& Node,
		UWidget* Parent,
		UWidgetBlueprint* WidgetBlueprint,
		const FString& NodePath,
		TArray<UWidget*>& Created,
		FUnrealMCPResult& OutError,
		int32 InsertIndex = INDEX_NONE,
		const FString& SlotOverride = FString())
	{
		if (!Node.IsValid())
		{
			OutError = NodeError(TEXT("InvalidRequest"), TEXT("node is invalid"), NodePath);
			return false;
		}
		if (!Node->Name.IsEmpty())
		{
			const FUnrealMCPStatus NameStatus =
				FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, Node->Name, NAME_None);
			if (!NameStatus.bOk)
			{
				OutError = NodeError(NameStatus.Code, NameStatus.Message, NodePath, nullptr, TEXT("name"));
				return false;
			}
		}
		UWidget* Widget = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(
			Node->Class,
			Node->Name.IsEmpty() ? NAME_None : FName(*Node->Name));
		if (!Widget)
		{
			OutError = NodeError(
				TEXT("AddWidgetFailed"),
				FString::Printf(TEXT("Failed to construct %s"), *Node->Class->GetPathName()),
				NodePath);
			return false;
		}
		Created.Add(Widget);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		if (!Node->Name.IsEmpty())
		{
			Widget->SetDisplayLabel(Node->Name);
		}
		if (Node->bHasVariable)
		{
			Widget->bIsVariable = Node->bVariable;
		}
		const FUnrealMCPStatus Circular =
			FUnrealMCPUtils::CheckWidgetCircularReference(WidgetBlueprint, Widget);
		if (!Circular.bOk)
		{
			OutError = NodeError(Circular.Code, Circular.Message, NodePath);
			return false;
		}
		const FString EffectiveSlot = SlotOverride.IsEmpty() ? Node->Slot : SlotOverride;
		const FUnrealMCPStatus Attached = FUnrealMCPUtils::AttachWidgetToParent(
			WidgetBlueprint,
			Widget,
			Parent,
			InsertIndex >= 0,
			InsertIndex >= 0 ? InsertIndex : 0,
			EffectiveSlot);
		if (!Attached.bOk)
		{
			OutError = NodeError(Attached.Code, Attached.Message, NodePath);
			return false;
		}
		if (Node->Properties.IsValid())
		{
			FString PropertyError;
			if (!FUnrealMCPUtils::PatchEditableObjectProperties(Widget, Node->Properties, PropertyError))
			{
				OutError = NodeError(PropertyFailureCode(PropertyError), PropertyError, NodePath);
				return false;
			}
		}
		if (Node->SlotProperties.IsValid())
		{
			if (!Widget->Slot)
			{
				OutError = NodeError(TEXT("SlotNotFound"), TEXT("slot_properties requires a panel slot"), NodePath);
				return false;
			}
			FString PropertyError;
			if (!FUnrealMCPUtils::PatchEditableObjectProperties(
					Widget->Slot, Node->SlotProperties, PropertyError))
			{
				OutError = NodeError(PropertyFailureCode(PropertyError), PropertyError, NodePath);
				return false;
			}
		}
		for (int32 Index = 0; Index < Node->Children.Num(); ++Index)
		{
			if (!ConstructNode(
					Node->Children[Index],
					Widget,
					WidgetBlueprint,
					FString::Printf(TEXT("%s.children[%d]"), *NodePath, Index),
					Created,
					OutError))
			{
				return false;
			}
		}
		return true;
	}

	bool ParseColor(
		const TSharedPtr<FJsonObject>& Object,
		FLinearColor& OutColor,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = TEXT("color must be an object with r, g, b, and optional a");
			return false;
		}
		double R = 0.0;
		double G = 0.0;
		double B = 0.0;
		double A = 1.0;
		if (!ReadNumber(Object, TEXT("r"), R, OutError)
			|| !ReadNumber(Object, TEXT("g"), G, OutError)
			|| !ReadNumber(Object, TEXT("b"), B, OutError))
		{
			return false;
		}
		if (Object->HasField(TEXT("a")) && !ReadNumber(Object, TEXT("a"), A, OutError))
		{
			return false;
		}
		OutColor = FLinearColor(R, G, B, A);
		return true;
	}

	bool IsExtendedStyleKind(const FString& Kind)
	{
		return Kind == TEXT("scroll_box") || Kind == TEXT("scroll_bar")
			|| Kind == TEXT("spin_box") || Kind == TEXT("expandable_area")
			|| Kind == TEXT("combobox") || Kind == TEXT("input_key_selector");
	}

	void StyleTargetsForKind(const FString& Kind, TArray<FString>& OutTargets)
	{
		OutTargets.Reset();
		if (Kind == TEXT("scroll_box"))
		{
			OutTargets = {
				TEXT("top_shadow"),
				TEXT("bottom_shadow"),
				TEXT("left_shadow"),
				TEXT("right_shadow"),
				TEXT("bar_horizontal_background"),
				TEXT("bar_vertical_background"),
				TEXT("bar_vertical_top_slot"),
				TEXT("bar_horizontal_top_slot"),
				TEXT("bar_vertical_bottom_slot"),
				TEXT("bar_horizontal_bottom_slot"),
				TEXT("bar_normal_thumb"),
				TEXT("bar_hovered_thumb"),
				TEXT("bar_dragged_thumb")};
		}
		else if (Kind == TEXT("scroll_bar"))
		{
			OutTargets = {
				TEXT("horizontal_background"),
				TEXT("vertical_background"),
				TEXT("vertical_top_slot"),
				TEXT("horizontal_top_slot"),
				TEXT("vertical_bottom_slot"),
				TEXT("horizontal_bottom_slot"),
				TEXT("normal_thumb"),
				TEXT("hovered_thumb"),
				TEXT("dragged_thumb")};
		}
		else if (Kind == TEXT("spin_box"))
		{
			OutTargets = {
				TEXT("background"),
				TEXT("hovered_background"),
				TEXT("active_fill"),
				TEXT("inactive_fill"),
				TEXT("arrows")};
		}
		else if (Kind == TEXT("expandable_area"))
		{
			OutTargets = {
				TEXT("collapsed_image"),
				TEXT("expanded_image"),
				TEXT("border")};
		}
		else if (Kind == TEXT("editable"))
		{
			OutTargets = {
				TEXT("background_normal"),
				TEXT("background_hovered"),
				TEXT("background_focused"),
				TEXT("background_readonly"),
				TEXT("selected_background"),
				TEXT("composing_background"),
				TEXT("caret")};
		}
		else if (Kind == TEXT("combobox"))
		{
			OutTargets = {
				TEXT("combo_button_normal"),
				TEXT("combo_button_hovered"),
				TEXT("combo_button_pressed"),
				TEXT("combo_button_disabled"),
				TEXT("item_normal"),
				TEXT("item_hovered"),
				TEXT("item_selected")};
		}
		else if (Kind == TEXT("input_key_selector"))
		{
			OutTargets = {
				TEXT("button_normal"),
				TEXT("button_hovered"),
				TEXT("button_pressed"),
				TEXT("button_disabled")};
		}
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleBuild(const TSharedPtr<FJsonObject>& Params) const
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

	const TSharedPtr<FJsonObject> RootObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("root"));
	if (!RootObject.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("root must be an object"));
	}
	const bool bReplace = FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), false);
	const FString ParentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	if (bReplace && !ParentName.IsEmpty())
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("parent cannot be combined with replace"));
	}
	if (!bReplace && ParentName.IsEmpty() && WidgetBlueprint->WidgetTree->RootWidget)
	{
		return FUnrealMCPResult::Error(
			TEXT("TreeNotEmpty"),
			TEXT("the WidgetTree already has a root; pass replace=true to rebuild it"));
	}

	int32 NodeCount = 0;
	TSet<FString> Names;
	TSharedPtr<_WidgetLayoutHandler::FBuildNode> Root;
	FUnrealMCPResult ParseError;
	if (!_WidgetLayoutHandler::ParseBuildNode(
			RootObject,
			WidgetBlueprint,
			TEXT("root"),
			true,
			0,
			NodeCount,
			Names,
			Root,
			ParseError))
	{
		return ParseError;
	}

	UWidget* ParentWidget = nullptr;
	FString ParentSlot;
	int32 InsertIndex = INDEX_NONE;
	if (!ParentName.IsEmpty())
	{
		const FUnrealMCPWidgetLookup ParentLookup =
			FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, ParentName);
		if (!ParentLookup.Widget)
		{
			return FUnrealMCPResult::Error(
				ParentLookup.Code, ParentLookup.Message, ParentLookup.Details);
		}
		ParentWidget = ParentLookup.Widget;
		if (!Cast<UPanelWidget>(ParentWidget) && !Cast<INamedSlotInterface>(ParentWidget))
		{
			return FUnrealMCPResult::Error(
				TEXT("NotAPanel"),
				FString::Printf(TEXT("Widget '%s' cannot host children"), *ParentWidget->GetName()));
		}
		ParentSlot = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
		if (!ParentSlot.IsEmpty() && !Cast<INamedSlotInterface>(ParentWidget))
		{
			return FUnrealMCPResult::Error(
				TEXT("NotANamedSlot"),
				FString::Printf(TEXT("Widget '%s' has no named slots"), *ParentWidget->GetName()));
		}
		if (Params.IsValid() && Params->HasField(TEXT("index")))
		{
			FUnrealMCPResult IndexError;
			if (!FUnrealMCPUtils::ReadIntRange(
					Params, TEXT("index"), 0, 0, MAX_int32, InsertIndex, IndexError))
			{
				return IndexError;
			}
			if (!Cast<UPanelWidget>(ParentWidget))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("index requires a panel parent"));
			}
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPDirtyGuard DirtyGuard(WidgetBlueprint);
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Build Widget Tree")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);

		TArray<FString> Replaced;
		TArray<UWidget*> ReplacedWidgets;
		UWidget* OldRoot = nullptr;
		if (bReplace)
		{
			_WidgetLayoutHandler::DetachExistingRoot(
				WidgetBlueprint, Replaced, ReplacedWidgets, OldRoot);
		}

		TArray<UWidget*> Created;
		FUnrealMCPResult BuildError;
		UWidget* BuiltRoot = nullptr;
		if (_WidgetLayoutHandler::ConstructNode(
				Root,
				ParentWidget,
				WidgetBlueprint,
				TEXT("root"),
				Created,
				BuildError,
				InsertIndex,
				ParentSlot))
		{
			BuiltRoot = ParentWidget
				? (Created.Num() > 0 ? Created[0] : nullptr)
				: WidgetBlueprint->WidgetTree->RootWidget;
		}
		if (!BuiltRoot)
		{
			Transaction.Cancel();
			if (OldRoot)
			{
				WidgetBlueprint->WidgetTree->RootWidget = OldRoot;
			}
			for (UWidget* Widget : Created)
			{
				FUnrealMCPUtils::ReleaseToTransient(Widget);
			}
			DirtyGuard.Restore();
			if (!BuildError.bOk)
			{
				return BuildError;
			}
			return FUnrealMCPResult::Error(TEXT("BuildFailed"), TEXT("widget_build did not create a root widget"));
		}

		TArray<TSharedPtr<FJsonValue>> CreatedNames;
		for (UWidget* Widget : Created)
		{
			if (Widget)
			{
				CreatedNames.Add(MakeShared<FJsonValueString>(Widget->GetName()));
			}
		}
		TArray<TSharedPtr<FJsonValue>> ReplacedNames;
		for (const FString& Name : Replaced)
		{
			ReplacedNames.Add(MakeShared<FJsonValueString>(Name));
		}

		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("root"), BuiltRoot->GetName());
		Payload->SetStringField(TEXT("parent"), ParentWidget ? ParentWidget->GetName() : FString());
		Payload->SetArrayField(TEXT("created"), CreatedNames);
		Payload->SetNumberField(TEXT("widget_count"), Created.Num());
		Payload->SetArrayField(TEXT("replaced"), ReplacedNames);
		Payload->SetNumberField(TEXT("replaced_count"), Replaced.Num());
		Payload->SetBoolField(TEXT("replace"), bReplace);

		if (ReplacedWidgets.Num() > 0)
		{
			TArray<FName> RemovedNames;
			for (const FString& Name : Replaced)
			{
				RemovedNames.Add(FName(*Name));
			}
			RemoveWidgetFromAnimations(WidgetBlueprint, RemovedNames);
			_WidgetLayoutHandler::CleanupRemovedRoot(WidgetBlueprint, ReplacedWidgets);
			for (UWidget* Widget : ReplacedWidgets)
			{
				if (Widget)
				{
					FUnrealMCPUtils::ReleaseToTransient(Widget);
				}
			}
		}
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleClear(const TSharedPtr<FJsonObject>& Params) const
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
	if (!WidgetBlueprint->WidgetTree->RootWidget)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetArrayField(TEXT("removed"), {});
		Payload->SetNumberField(TEXT("removed_count"), 0);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(
			TEXT("dirty"),
			WidgetBlueprint->GetOutermost() && WidgetBlueprint->GetOutermost()->IsDirty());
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Clear Widget Tree")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		TArray<FString> Removed;
		TArray<UWidget*> RemovedWidgets;
		UWidget* OldRoot = nullptr;
		_WidgetLayoutHandler::DetachExistingRoot(
			WidgetBlueprint, Removed, RemovedWidgets, OldRoot);
		TArray<FName> RemovedNames;
		for (const FString& Name : Removed)
		{
			RemovedNames.Add(FName(*Name));
		}
		if (RemovedNames.Num() > 0)
		{
			RemoveWidgetFromAnimations(WidgetBlueprint, RemovedNames);
		}
		_WidgetLayoutHandler::CleanupRemovedRoot(WidgetBlueprint, RemovedWidgets);
		for (UWidget* Widget : RemovedWidgets)
		{
			if (Widget)
			{
				FUnrealMCPUtils::ReleaseToTransient(Widget);
			}
		}
		TArray<TSharedPtr<FJsonValue>> RemovedJson;
		for (const FString& Name : Removed)
		{
			RemovedJson.Add(MakeShared<FJsonValueString>(Name));
		}
		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetArrayField(TEXT("removed"), RemovedJson);
		Payload->SetNumberField(TEXT("removed_count"), Removed.Num());
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, true);
}

#include "Handlers/Blueprints/UnrealMCPWidgetLayoutContent.inl"
