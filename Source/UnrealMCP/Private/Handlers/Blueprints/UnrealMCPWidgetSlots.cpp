#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/PanelSlot.h"
#include "Components/Widget.h"
#include "Layout/Margin.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "Utils/UnrealMCPWidgetCaps.h"
#include "WidgetBlueprint.h"

namespace _WidgetLayoutHandler
{
	TArray<FString> SlotAllowedKeys(const FString& SlotClassName)
	{
		return _WidgetCaps::SlotKeysFor(SlotClassName);
	}

	TSharedPtr<FJsonValue> SlotLayoutReadValue(UPanelSlot* Slot, const TCHAR* PropertyName)
	{
		TSharedPtr<FJsonValue> Value;
		FString Error;
		if (!Slot || !FUnrealMCPUtils::EditablePropertyToJson(Slot, PropertyName, Value, Error))
		{
			return nullptr;
		}
		return Value;
	}

	void SlotLayoutAddValue(
		UPanelSlot* Slot,
		const TSharedPtr<FJsonObject>& Out,
		const TCHAR* Key,
		const TCHAR* PropertyName)
	{
		const TSharedPtr<FJsonValue> Value = SlotLayoutReadValue(Slot, PropertyName);
		if (Value.IsValid())
		{
			Out->SetField(Key, Value);
		}
	}

	FString SlotLayoutReadEnumName(UPanelSlot* Slot, const TCHAR* PropertyName)
	{
		FProperty* Property = Slot ? Slot->GetClass()->FindPropertyByName(FName(PropertyName)) : nullptr;
		FByteProperty* ByteProperty = CastField<FByteProperty>(Property);
		if (!ByteProperty)
		{
			return FString();
		}
		const uint8 Value = ByteProperty->GetPropertyValue_InContainer(Slot);
		if (ByteProperty->Enum)
		{
			FString Name = ByteProperty->Enum->GetNameStringByValue(Value);
			int32 Underscore = INDEX_NONE;
			if (Name.FindLastChar(TEXT('_'), Underscore))
			{
				Name = Name.RightChop(Underscore + 1);
			}
			return Name.ToLower();
		}
		return FString::FromInt(Value);
	}

	void SlotLayoutAddEnum(
		UPanelSlot* Slot,
		const TSharedPtr<FJsonObject>& Out,
		const TCHAR* Key,
		const TCHAR* PropertyName)
	{
		const FString Name = SlotLayoutReadEnumName(Slot, PropertyName);
		if (!Name.IsEmpty())
		{
			Out->SetStringField(Key, Name);
		}
	}

	TSharedPtr<FJsonObject> BuildSlotLayoutJson(UPanelSlot* Slot)
	{
		if (!Slot)
		{
			return nullptr;
		}
		const FString SlotClassName = Slot->GetClass() ? Slot->GetClass()->GetName() : FString();
		TSharedPtr<FJsonObject> Layout = MakeShared<FJsonObject>();
		Layout->SetStringField(TEXT("slot_class"), SlotClassName);
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (const FString& Key : SlotAllowedKeys(SlotClassName))
		{
			Keys.Add(MakeShared<FJsonValueString>(Key));
		}
		Layout->SetArrayField(TEXT("keys"), Keys);

		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
		{
			const FAnchorData Data = CanvasSlot->GetLayout();
			TSharedPtr<FJsonObject> Anchors = MakeShared<FJsonObject>();
			Anchors->SetNumberField(TEXT("min_x"), Data.Anchors.Minimum.X);
			Anchors->SetNumberField(TEXT("min_y"), Data.Anchors.Minimum.Y);
			Anchors->SetNumberField(TEXT("max_x"), Data.Anchors.Maximum.X);
			Anchors->SetNumberField(TEXT("max_y"), Data.Anchors.Maximum.Y);
			Layout->SetObjectField(TEXT("anchors"), Anchors);
			TSharedPtr<FJsonObject> Offsets = MakeShared<FJsonObject>();
			Offsets->SetNumberField(TEXT("left"), Data.Offsets.Left);
			Offsets->SetNumberField(TEXT("top"), Data.Offsets.Top);
			Offsets->SetNumberField(TEXT("right"), Data.Offsets.Right);
			Offsets->SetNumberField(TEXT("bottom"), Data.Offsets.Bottom);
			Layout->SetObjectField(TEXT("offsets"), Offsets);
			TSharedPtr<FJsonObject> Alignment = MakeShared<FJsonObject>();
			Alignment->SetNumberField(TEXT("x"), Data.Alignment.X);
			Alignment->SetNumberField(TEXT("y"), Data.Alignment.Y);
			Layout->SetObjectField(TEXT("alignment"), Alignment);
			Layout->SetBoolField(TEXT("auto_size"), CanvasSlot->GetAutoSize());
			Layout->SetNumberField(TEXT("z_order"), CanvasSlot->GetZOrder());
			return Layout;
		}

		const bool bSafeZone = SlotClassName == TEXT("SafeZoneSlot");
		SlotLayoutAddValue(Slot, Layout, TEXT("padding"), TEXT("padding"));
		SlotLayoutAddEnum(
			Slot,
			Layout,
			TEXT("horizontal_alignment"),
			bSafeZone ? TEXT("HAlign") : TEXT("horizontalAlignment"));
		SlotLayoutAddEnum(
			Slot,
			Layout,
			TEXT("vertical_alignment"),
			bSafeZone ? TEXT("VAlign") : TEXT("verticalAlignment"));

		if (SlotClassName == TEXT("GridSlot"))
		{
			SlotLayoutAddValue(Slot, Layout, TEXT("row"), TEXT("row"));
			SlotLayoutAddValue(Slot, Layout, TEXT("column"), TEXT("column"));
			SlotLayoutAddValue(Slot, Layout, TEXT("row_span"), TEXT("rowSpan"));
			SlotLayoutAddValue(Slot, Layout, TEXT("column_span"), TEXT("columnSpan"));
			SlotLayoutAddValue(Slot, Layout, TEXT("layer"), TEXT("layer"));
			SlotLayoutAddValue(Slot, Layout, TEXT("nudge"), TEXT("nudge"));
		}
		else if (SlotClassName == TEXT("UniformGridSlot"))
		{
			SlotLayoutAddValue(Slot, Layout, TEXT("row"), TEXT("row"));
			SlotLayoutAddValue(Slot, Layout, TEXT("column"), TEXT("column"));
		}
		else if (SlotClassName == TEXT("HorizontalBoxSlot") || SlotClassName == TEXT("VerticalBoxSlot"))
		{
			SlotLayoutAddValue(Slot, Layout, TEXT("size"), TEXT("size"));
		}
		else if (SlotClassName == TEXT("WrapBoxSlot"))
		{
			SlotLayoutAddValue(Slot, Layout, TEXT("fill_empty_space"), TEXT("bFillEmptySpace"));
			SlotLayoutAddValue(
				Slot, Layout, TEXT("fill_span_when_less_than"), TEXT("fillSpanWhenLessThan"));
		}
		else if (bSafeZone)
		{
			SlotLayoutAddValue(Slot, Layout, TEXT("title_safe"), TEXT("bIsTitleSafe"));
			SlotLayoutAddValue(Slot, Layout, TEXT("safe_area_scale"), TEXT("safeAreaScale"));
		}
		return Layout;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleApplyLayout(
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("widgets"), Values)
		|| !Values || Values->Num() == 0 || Values->Num() > 500)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("widgets"));
		Details->SetNumberField(TEXT("min_items"), 1);
		Details->SetNumberField(TEXT("max_items"), 500);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("widgets must contain from 1 to 500 items"),
			Details);
	}
	struct FLayoutItem
	{
		FString Name;
		FVector2D Position = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;
		bool bHasZOrder = false;
		int32 ZOrder = 0;
		UCanvasPanelSlot* Slot = nullptr;
	};
	const TSet<FString> Allowed = {
		TEXT("name"),
		TEXT("x"),
		TEXT("y"),
		TEXT("width"),
		TEXT("height"),
		TEXT("z_order")};
	TSet<FString> Names;
	TArray<FLayoutItem> Items;
	Items.Reserve(Values->Num());
	for (int32 Index = 0; Index < Values->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetObject(Object)
			|| !Object || !(*Object).IsValid())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("each widgets item must be an object"), Details);
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
		{
			if (!Allowed.Contains(Pair.Key))
			{
				TArray<TSharedPtr<FJsonValue>> AllowedValues;
				for (const FString& Key : Allowed)
				{
					AllowedValues.Add(MakeShared<FJsonValueString>(Key));
				}
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), Pair.Key);
				Details->SetArrayField(TEXT("allowed"), AllowedValues);
				return FUnrealMCPResult::Error(
					TEXT("UnknownParameter"),
					FString::Printf(TEXT("Unknown widget layout field '%s'"), *Pair.Key),
					Details);
			}
		}
		FLayoutItem Item;
		if (!(*Object)->TryGetStringField(TEXT("name"), Item.Name) || Item.Name.IsEmpty())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("name"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("name is required for each layout item"), Details);
		}
		if (Names.Contains(Item.Name))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("name"));
			Details->SetStringField(TEXT("name"), Item.Name);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("layout items must have unique names"), Details);
		}
		Names.Add(Item.Name);
		auto ReadNumber = [&](const TCHAR* Key, double& OutValue) -> FUnrealMCPResult
		{
			double Value = 0.0;
			if (!(*Object)->TryGetNumberField(Key, Value) || !FMath::IsFinite(Value))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), Key);
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("%s must be a finite number"), Key),
					Details);
			}
			OutValue = Value;
			return FUnrealMCPResult::Ok();
		};
		double PositionX = 0.0;
		double PositionY = 0.0;
		double SizeX = 0.0;
		double SizeY = 0.0;
		FUnrealMCPResult NumberError = ReadNumber(TEXT("x"), PositionX);
		if (!NumberError.bOk)
		{
			return NumberError;
		}
		NumberError = ReadNumber(TEXT("y"), PositionY);
		if (!NumberError.bOk)
		{
			return NumberError;
		}
		NumberError = ReadNumber(TEXT("width"), SizeX);
		if (!NumberError.bOk)
		{
			return NumberError;
		}
		NumberError = ReadNumber(TEXT("height"), SizeY);
		if (!NumberError.bOk)
		{
			return NumberError;
		}
		Item.Position = FVector2D(PositionX, PositionY);
		Item.Size = FVector2D(SizeX, SizeY);
		if (Item.Size.X < 0.0 || Item.Size.Y < 0.0 || Item.Size.X > 10000000.0
			|| Item.Size.Y > 10000000.0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("size"));
			Details->SetStringField(TEXT("hint"), TEXT("width and height must be from 0 to 10000000"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("width and height must be from 0 to 10000000"), Details);
		}
		if ((*Object)->HasField(TEXT("z_order")))
		{
			double ZOrder = 0.0;
			if (!(*Object)->TryGetNumberField(TEXT("z_order"), ZOrder)
				|| !FMath::IsFinite(ZOrder) || !FMath::IsNearlyEqual(ZOrder, FMath::RoundToDouble(ZOrder), 1e-6)
				|| ZOrder < -100000.0 || ZOrder > 100000.0)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), TEXT("z_order"));
				Details->SetStringField(TEXT("hint"), TEXT("z_order must be an integer from -100000 to 100000"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("z_order must be an integer from -100000 to 100000"), Details);
			}
			Item.ZOrder = static_cast<int32>(ZOrder);
			Item.bHasZOrder = true;
		}
		FUnrealMCPWidgetLookup Lookup =
			FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Item.Name);
		if (!Lookup.Widget)
		{
			return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
		}
		Item.Slot = Cast<UCanvasPanelSlot>(Lookup.Widget->Slot);
		if (!Item.Slot)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("name"), Item.Name);
			Details->SetStringField(
				TEXT("slot_class"),
				Lookup.Widget->Slot && Lookup.Widget->Slot->GetClass()
					? Lookup.Widget->Slot->GetClass()->GetName()
					: FString());
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("Widget '%s' does not use a CanvasPanelSlot"), *Item.Name),
				Details);
		}
		Items.Add(Item);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Apply Widget Layout")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			FLayoutItem& Item = Items[Index];
			FUnrealMCPUtils::PrepareTransactional(Item.Slot);
			FAnchorData Data = Item.Slot->GetLayout();
			Data.Anchors = FAnchors(0.0f, 0.0f, 0.0f, 0.0f);
			Item.Slot->SetLayout(Data);
			Item.Slot->SetPosition(Item.Position);
			Item.Slot->SetSize(Item.Size);
			if (Item.bHasZOrder)
			{
				Item.Slot->SetZOrder(Item.ZOrder);
			}
			const FVector2D ActualPosition = Item.Slot->GetPosition();
			const FVector2D ActualSize = Item.Slot->GetSize();
			const FAnchors ActualAnchors = Item.Slot->GetLayout().Anchors;
			const bool bMatches =
				FMath::IsNearlyEqual(ActualPosition.X, Item.Position.X, 1e-3f)
				&& FMath::IsNearlyEqual(ActualPosition.Y, Item.Position.Y, 1e-3f)
				&& FMath::IsNearlyEqual(ActualSize.X, Item.Size.X, 1e-3f)
				&& FMath::IsNearlyEqual(ActualSize.Y, Item.Size.Y, 1e-3f)
				&& FMath::IsNearlyEqual(ActualAnchors.Minimum.X, 0.0f, 1e-6f)
				&& FMath::IsNearlyEqual(ActualAnchors.Minimum.Y, 0.0f, 1e-6f)
				&& FMath::IsNearlyEqual(ActualAnchors.Maximum.X, 0.0f, 1e-6f)
				&& FMath::IsNearlyEqual(ActualAnchors.Maximum.Y, 0.0f, 1e-6f)
				&& (!Item.bHasZOrder || Item.Slot->GetZOrder() == Item.ZOrder);
			if (!bMatches)
			{
				Transaction.Cancel();
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("name"), Item.Name);
				Details->SetObjectField(TEXT("requested_position"), FUnrealMCPUtils::VectorToJson(FVector(Item.Position.X, Item.Position.Y, 0.0)));
				Details->SetObjectField(TEXT("actual_position"), FUnrealMCPUtils::VectorToJson(FVector(ActualPosition.X, ActualPosition.Y, 0.0)));
				Details->SetObjectField(TEXT("requested_size"), FUnrealMCPUtils::VectorToJson(FVector(Item.Size.X, Item.Size.Y, 0.0)));
				Details->SetObjectField(TEXT("actual_size"), FUnrealMCPUtils::VectorToJson(FVector(ActualSize.X, ActualSize.Y, 0.0)));
				return FUnrealMCPResult::Error(
					TEXT("SlotLayoutFailed"),
					FString::Printf(TEXT("Widget '%s' did not keep the requested layout"), *Item.Name),
					Details);
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Item.Name);
			Row->SetStringField(TEXT("slot_class"), TEXT("CanvasPanelSlot"));
			Row->SetObjectField(
				TEXT("position"),
				FUnrealMCPUtils::VectorToJson(FVector(ActualPosition.X, ActualPosition.Y, 0.0)));
			Row->SetObjectField(
				TEXT("size"),
				FUnrealMCPUtils::VectorToJson(FVector(ActualSize.X, ActualSize.Y, 0.0)));
			Row->SetNumberField(TEXT("z_order"), Item.Slot->GetZOrder());
			Row->SetObjectField(
				TEXT("slot_layout"),
				_WidgetLayoutHandler::BuildSlotLayoutJson(Item.Slot));
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetNumberField(TEXT("count"), Rows.Num());
		Payload->SetArrayField(TEXT("widgets"), Rows);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}
