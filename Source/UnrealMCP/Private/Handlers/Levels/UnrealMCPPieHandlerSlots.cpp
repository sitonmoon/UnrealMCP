#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Components/BorderSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/GridSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/SafeZoneSlot.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBoxSlot.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBoxSlot.h"
#include "Utils/UnrealMCPUtils.h"
#include "Utils/UnrealMCPWidgetCaps.h"

namespace _PieHandler
{
	namespace SlotWrite
	{
		FString HAlignName(EHorizontalAlignment Value)
		{
			switch (Value)
			{
			case HAlign_Left: return TEXT("left");
			case HAlign_Center: return TEXT("center");
			case HAlign_Right: return TEXT("right");
			default: return TEXT("fill");
			}
		}

		FString VAlignName(EVerticalAlignment Value)
		{
			switch (Value)
			{
			case VAlign_Top: return TEXT("top");
			case VAlign_Center: return TEXT("center");
			case VAlign_Bottom: return TEXT("bottom");
			default: return TEXT("fill");
			}
		}

		bool ReadVector2(
			const TSharedPtr<FJsonObject>& Object,
			const TCHAR* Key,
			FVector2D& OutValue,
			bool& bOutPresent,
			FString& OutError)
		{
			bOutPresent = false;
			if (!Object.IsValid() || !Object->HasField(Key))
			{
				return true;
			}
			const TSharedPtr<FJsonObject> Sub = FUnrealMCPUtils::GetObjectParam(Object, Key);
			if (!Sub.IsValid())
			{
				OutError = FString::Printf(TEXT("%s must be an object"), Key);
				return false;
			}
			double X = 0.0;
			double Y = 0.0;
			if (!Sub->TryGetNumberField(TEXT("x"), X) || !Sub->TryGetNumberField(TEXT("y"), Y)
				|| !FMath::IsFinite(X) || !FMath::IsFinite(Y))
			{
				OutError = FString::Printf(TEXT("%s needs finite x and y"), Key);
				return false;
			}
			OutValue = FVector2D(X, Y);
			bOutPresent = true;
			return true;
		}

		bool ReadMargin(
			const TSharedPtr<FJsonObject>& Object,
			const TCHAR* Key,
			FMargin& OutValue,
			bool& bOutPresent,
			FString& OutError)
		{
			bOutPresent = false;
			if (!Object.IsValid() || !Object->HasField(Key))
			{
				return true;
			}
			const TSharedPtr<FJsonObject> Sub = FUnrealMCPUtils::GetObjectParam(Object, Key);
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
			const TSharedPtr<FJsonObject>& Object,
			EHorizontalAlignment& OutValue,
			bool& bOutPresent,
			FString& OutError)
		{
			bOutPresent = false;
			if (!Object.IsValid() || !Object->HasField(TEXT("horizontal_alignment")))
			{
				return true;
			}
			const FString Value =
				FUnrealMCPUtils::GetStringParam(Object, TEXT("horizontal_alignment")).ToLower();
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
		}

		bool ReadVAlign(
			const TSharedPtr<FJsonObject>& Object,
			EVerticalAlignment& OutValue,
			bool& bOutPresent,
			FString& OutError)
		{
			bOutPresent = false;
			if (!Object.IsValid() || !Object->HasField(TEXT("vertical_alignment")))
			{
				return true;
			}
			const FString Value =
				FUnrealMCPUtils::GetStringParam(Object, TEXT("vertical_alignment")).ToLower();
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
		}

		template <typename SlotType>
		bool ApplyPaddingSlot(
			SlotType* Slot,
			const TSharedPtr<FJsonObject>& Params,
			TSharedPtr<FJsonObject>& Readback,
			TArray<FString>& Applied,
			FString& Error)
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			if (!ReadMargin(Params, TEXT("padding"), Padding, bHasPadding, Error)
				|| !ReadHAlign(Params, HAlign, bHasHAlign, Error)
				|| !ReadVAlign(Params, VAlign, bHasVAlign, Error))
			{
				return false;
			}
			if (bHasPadding)
			{
				Slot->SetPadding(Padding);
				Applied.Add(TEXT("padding"));
			}
			if (bHasHAlign)
			{
				Slot->SetHorizontalAlignment(HAlign);
				Applied.Add(TEXT("horizontal_alignment"));
			}
			if (bHasVAlign)
			{
				Slot->SetVerticalAlignment(VAlign);
				Applied.Add(TEXT("vertical_alignment"));
			}
			auto ReadProperty = [&Readback, Slot](const TCHAR* PropertyName, const TCHAR* Key)
			{
				TSharedPtr<FJsonValue> Value;
				FString ReadError;
				if (FUnrealMCPUtils::EditablePropertyToJson(Slot, PropertyName, Value, ReadError)
					&& Value.IsValid())
				{
					Readback->SetField(Key, Value);
				}
			};
			ReadProperty(TEXT("Padding"), TEXT("padding"));
			ReadProperty(TEXT("HorizontalAlignment"), TEXT("horizontal_alignment"));
			ReadProperty(TEXT("VerticalAlignment"), TEXT("vertical_alignment"));
			return true;
		}
	}

	bool ApplySlotWrite(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& SlotParams,
		TSharedPtr<FJsonObject>& Payload,
		TArray<FString>& Applied,
		FUnrealMCPResult& OutError)
	{
		UPanelSlot* Slot = Target ? Target->Slot : nullptr;
		if (!Slot)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("'%s' has no panel slot"), Target ? *Target->GetName() : TEXT("")));
			return false;
		}
		const FString SlotClass = Slot->GetClass() ? Slot->GetClass()->GetName() : FString();
		const TArray<FString> Allowed = _WidgetCaps::SlotKeysFor(SlotClass);
		if (SlotParams.IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : SlotParams->Values)
			{
				if (!Allowed.Contains(Pair.Key))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("slot"));
					Details->SetStringField(TEXT("unknown"), Pair.Key);
					Details->SetStringField(TEXT("slot_class"), SlotClass);
					TArray<TSharedPtr<FJsonValue>> AllowedValues;
					for (const FString& Key : Allowed)
					{
						AllowedValues.Add(MakeShared<FJsonValueString>(Key));
					}
					Details->SetArrayField(TEXT("allowed"), AllowedValues);
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						FString::Printf(TEXT("'%s' is not supported by %s"), *Pair.Key, *SlotClass),
						Details);
					return false;
				}
			}
		}

		TSharedPtr<FJsonObject> Readback = MakeShared<FJsonObject>();
		Readback->SetStringField(TEXT("slot_class"), SlotClass);
		FString Error;
		if (UCanvasPanelSlot* Canvas = Cast<UCanvasPanelSlot>(Slot))
		{
			FVector2D Position;
			bool bHasPosition = false;
			FVector2D Size;
			bool bHasSize = false;
			FVector2D Alignment;
			bool bHasAlignment = false;
			bool bAutoSize = false;
			bool bHasAutoSize = false;
			double ZOrder = 0.0;
			bool bHasZOrder = false;
			if (!SlotWrite::ReadVector2(SlotParams, TEXT("position"), Position, bHasPosition, Error)
				|| !SlotWrite::ReadVector2(SlotParams, TEXT("size"), Size, bHasSize, Error)
				|| !SlotWrite::ReadVector2(SlotParams, TEXT("alignment"), Alignment, bHasAlignment, Error)
				|| !_PieHandler::ReadBool(SlotParams, TEXT("auto_size"), bAutoSize, bHasAutoSize, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("z_order"), ZOrder, bHasZOrder, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPosition)
			{
				Canvas->SetPosition(Position);
				Applied.Add(TEXT("position"));
			}
			if (bHasSize)
			{
				Canvas->SetSize(Size);
				Applied.Add(TEXT("size"));
			}
			if (bHasAlignment)
			{
				Canvas->SetAlignment(Alignment);
				Applied.Add(TEXT("alignment"));
			}
			if (bHasAutoSize)
			{
				Canvas->SetAutoSize(bAutoSize);
				Applied.Add(TEXT("auto_size"));
			}
			if (bHasZOrder)
			{
				Canvas->SetZOrder(static_cast<int32>(ZOrder));
				Applied.Add(TEXT("z_order"));
			}
			if (SlotParams.IsValid() && SlotParams->HasField(TEXT("anchors")))
			{
				const TSharedPtr<FJsonObject> AnchorsObject =
					FUnrealMCPUtils::GetObjectParam(SlotParams, TEXT("anchors"));
				double MinX = 0.0;
				double MinY = 0.0;
				double MaxX = 0.0;
				double MaxY = 0.0;
				if (!AnchorsObject.IsValid()
					|| !AnchorsObject->TryGetNumberField(TEXT("min_x"), MinX)
					|| !AnchorsObject->TryGetNumberField(TEXT("min_y"), MinY)
					|| !AnchorsObject->TryGetNumberField(TEXT("max_x"), MaxX)
					|| !AnchorsObject->TryGetNumberField(TEXT("max_y"), MaxY))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"),
						TEXT("anchors needs min_x, min_y, max_x, and max_y"));
					return false;
				}
				FAnchors Anchors(MinX, MinY, MaxX, MaxY);
				Canvas->SetAnchors(Anchors);
				Applied.Add(TEXT("anchors"));
			}
			if (SlotParams.IsValid() && SlotParams->HasField(TEXT("offsets")))
			{
				FMargin Offsets;
				bool bHasOffsets = false;
				if (!SlotWrite::ReadMargin(SlotParams, TEXT("offsets"), Offsets, bHasOffsets, Error))
				{
					OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
					return false;
				}
				if (bHasOffsets)
				{
					Canvas->SetOffsets(Offsets);
					Applied.Add(TEXT("offsets"));
				}
			}
			Readback->SetObjectField(TEXT("position"), FUnrealMCPUtils::Vector2ToJson(Canvas->GetPosition()));
			Readback->SetObjectField(TEXT("size"), FUnrealMCPUtils::Vector2ToJson(Canvas->GetSize()));
			Readback->SetObjectField(TEXT("alignment"), FUnrealMCPUtils::Vector2ToJson(Canvas->GetAlignment()));
			Readback->SetBoolField(TEXT("auto_size"), Canvas->GetAutoSize());
			Readback->SetNumberField(TEXT("z_order"), Canvas->GetZOrder());
			const FAnchors Anchors = Canvas->GetAnchors();
			TSharedPtr<FJsonObject> AnchorsJson = MakeShared<FJsonObject>();
			AnchorsJson->SetNumberField(TEXT("min_x"), Anchors.Minimum.X);
			AnchorsJson->SetNumberField(TEXT("min_y"), Anchors.Minimum.Y);
			AnchorsJson->SetNumberField(TEXT("max_x"), Anchors.Maximum.X);
			AnchorsJson->SetNumberField(TEXT("max_y"), Anchors.Maximum.Y);
			Readback->SetObjectField(TEXT("anchors"), AnchorsJson);
			Readback->SetObjectField(TEXT("offsets"), FUnrealMCPUtils::MarginToJson(Canvas->GetOffsets()));
		}
		else if (UGridSlot* Grid = Cast<UGridSlot>(Slot))
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			FVector2D Nudge;
			bool bHasNudge = false;
			double Row = 0.0, Column = 0.0, RowSpan = 1.0, ColumnSpan = 1.0, Layer = 0.0;
			bool bHasRow = false, bHasColumn = false, bHasRowSpan = false, bHasColumnSpan = false, bHasLayer = false;
			if (!SlotWrite::ReadMargin(SlotParams, TEXT("padding"), Padding, bHasPadding, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error)
				|| !SlotWrite::ReadVector2(SlotParams, TEXT("nudge"), Nudge, bHasNudge, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("row"), Row, bHasRow, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("column"), Column, bHasColumn, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("row_span"), RowSpan, bHasRowSpan, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("column_span"), ColumnSpan, bHasColumnSpan, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("layer"), Layer, bHasLayer, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPadding) { Grid->SetPadding(Padding); Applied.Add(TEXT("padding")); }
			if (bHasHAlign) { Grid->SetHorizontalAlignment(HAlign); Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { Grid->SetVerticalAlignment(VAlign); Applied.Add(TEXT("vertical_alignment")); }
			if (bHasNudge) { Grid->SetNudge(Nudge); Applied.Add(TEXT("nudge")); }
			if (bHasRow) { Grid->SetRow(static_cast<int32>(Row)); Applied.Add(TEXT("row")); }
			if (bHasColumn) { Grid->SetColumn(static_cast<int32>(Column)); Applied.Add(TEXT("column")); }
			if (bHasRowSpan) { Grid->SetRowSpan(static_cast<int32>(RowSpan)); Applied.Add(TEXT("row_span")); }
			if (bHasColumnSpan) { Grid->SetColumnSpan(static_cast<int32>(ColumnSpan)); Applied.Add(TEXT("column_span")); }
			if (bHasLayer) { Grid->SetLayer(static_cast<int32>(Layer)); Applied.Add(TEXT("layer")); }
			Readback->SetNumberField(TEXT("row"), Grid->Row);
			Readback->SetNumberField(TEXT("column"), Grid->Column);
			Readback->SetNumberField(TEXT("row_span"), Grid->RowSpan);
			Readback->SetNumberField(TEXT("column_span"), Grid->ColumnSpan);
			Readback->SetNumberField(TEXT("layer"), Grid->Layer);
			Readback->SetObjectField(TEXT("nudge"), FUnrealMCPUtils::Vector2ToJson(Grid->Nudge));
			Readback->SetObjectField(TEXT("padding"), FUnrealMCPUtils::MarginToJson(Grid->Padding));
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(Grid->HorizontalAlignment));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(Grid->VerticalAlignment));
		}
		else if (UUniformGridSlot* Uniform = Cast<UUniformGridSlot>(Slot))
		{
			double Row = 0.0, Column = 0.0;
			bool bHasRow = false, bHasColumn = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			if (!_PieHandler::ReadNumber(SlotParams, TEXT("row"), Row, bHasRow, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("column"), Column, bHasColumn, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasRow) { Uniform->SetRow(static_cast<int32>(Row)); Applied.Add(TEXT("row")); }
			if (bHasColumn) { Uniform->SetColumn(static_cast<int32>(Column)); Applied.Add(TEXT("column")); }
			if (bHasHAlign) { Uniform->SetHorizontalAlignment(HAlign); Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { Uniform->SetVerticalAlignment(VAlign); Applied.Add(TEXT("vertical_alignment")); }
			Readback->SetNumberField(TEXT("row"), Uniform->Row);
			Readback->SetNumberField(TEXT("column"), Uniform->Column);
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(Uniform->HorizontalAlignment));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(Uniform->VerticalAlignment));
		}
		else if (UHorizontalBoxSlot* HBox = Cast<UHorizontalBoxSlot>(Slot))
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			if (!SlotWrite::ReadMargin(SlotParams, TEXT("padding"), Padding, bHasPadding, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPadding) { HBox->SetPadding(Padding); Applied.Add(TEXT("padding")); }
			if (bHasHAlign) { HBox->SetHorizontalAlignment(HAlign); Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { HBox->SetVerticalAlignment(VAlign); Applied.Add(TEXT("vertical_alignment")); }
			if (SlotParams.IsValid() && SlotParams->HasField(TEXT("size")))
			{
				const TSharedPtr<FJsonObject> SizeObject =
					FUnrealMCPUtils::GetObjectParam(SlotParams, TEXT("size"));
				double Value = 1.0;
				FString Rule = TEXT("automatic");
				if (!SizeObject.IsValid()
					|| (SizeObject->HasField(TEXT("value")) && !SizeObject->TryGetNumberField(TEXT("value"), Value))
					|| (SizeObject->HasField(TEXT("rule")) && !SizeObject->TryGetStringField(TEXT("rule"), Rule)))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("size needs numeric value and rule automatic or fill"));
					return false;
				}
				const bool bFill = Rule.Equals(TEXT("fill"), ESearchCase::IgnoreCase);
				FSlateChildSize ChildSize(bFill ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic);
				ChildSize.Value = static_cast<float>(Value);
				HBox->SetSize(ChildSize);
				Applied.Add(TEXT("size"));
			}
			Readback->SetObjectField(TEXT("padding"), FUnrealMCPUtils::MarginToJson(HBox->Padding));
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(HBox->HorizontalAlignment));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(HBox->VerticalAlignment));
			const FSlateChildSize Size = HBox->Size;
			TSharedPtr<FJsonObject> SizeJson = MakeShared<FJsonObject>();
			SizeJson->SetNumberField(TEXT("value"), Size.Value);
			SizeJson->SetStringField(
				TEXT("rule"),
				Size.SizeRule == ESlateSizeRule::Fill ? TEXT("fill") : TEXT("automatic"));
			Readback->SetObjectField(TEXT("size"), SizeJson);
		}
		else if (UVerticalBoxSlot* VBox = Cast<UVerticalBoxSlot>(Slot))
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			if (!SlotWrite::ReadMargin(SlotParams, TEXT("padding"), Padding, bHasPadding, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPadding) { VBox->SetPadding(Padding); Applied.Add(TEXT("padding")); }
			if (bHasHAlign) { VBox->SetHorizontalAlignment(HAlign); Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { VBox->SetVerticalAlignment(VAlign); Applied.Add(TEXT("vertical_alignment")); }
			if (SlotParams.IsValid() && SlotParams->HasField(TEXT("size")))
			{
				const TSharedPtr<FJsonObject> SizeObject =
					FUnrealMCPUtils::GetObjectParam(SlotParams, TEXT("size"));
				double Value = 1.0;
				FString Rule = TEXT("automatic");
				if (!SizeObject.IsValid()
					|| (SizeObject->HasField(TEXT("value")) && !SizeObject->TryGetNumberField(TEXT("value"), Value))
					|| (SizeObject->HasField(TEXT("rule")) && !SizeObject->TryGetStringField(TEXT("rule"), Rule)))
				{
					OutError = FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("size needs numeric value and rule automatic or fill"));
					return false;
				}
				const bool bFill = Rule.Equals(TEXT("fill"), ESearchCase::IgnoreCase);
				FSlateChildSize ChildSize(bFill ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic);
				ChildSize.Value = static_cast<float>(Value);
				VBox->SetSize(ChildSize);
				Applied.Add(TEXT("size"));
			}
			Readback->SetObjectField(TEXT("padding"), FUnrealMCPUtils::MarginToJson(VBox->Padding));
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(VBox->HorizontalAlignment));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(VBox->VerticalAlignment));
			const FSlateChildSize Size = VBox->Size;
			TSharedPtr<FJsonObject> SizeJson = MakeShared<FJsonObject>();
			SizeJson->SetNumberField(TEXT("value"), Size.Value);
			SizeJson->SetStringField(
				TEXT("rule"),
				Size.SizeRule == ESlateSizeRule::Fill ? TEXT("fill") : TEXT("automatic"));
			Readback->SetObjectField(TEXT("size"), SizeJson);
		}
		else if (UWrapBoxSlot* Wrap = Cast<UWrapBoxSlot>(Slot))
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			bool bFillEmptySpace = false;
			bool bHasFillEmptySpace = false;
			double FillSpan = 0.0;
			bool bHasFillSpan = false;
			if (!SlotWrite::ReadMargin(SlotParams, TEXT("padding"), Padding, bHasPadding, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error)
				|| !_PieHandler::ReadBool(SlotParams, TEXT("fill_empty_space"), bFillEmptySpace, bHasFillEmptySpace, Error)
				|| !_PieHandler::ReadNumber(SlotParams, TEXT("fill_span_when_less_than"), FillSpan, bHasFillSpan, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPadding) { Wrap->SetPadding(Padding); Applied.Add(TEXT("padding")); }
			if (bHasHAlign) { Wrap->SetHorizontalAlignment(HAlign); Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { Wrap->SetVerticalAlignment(VAlign); Applied.Add(TEXT("vertical_alignment")); }
			if (bHasFillEmptySpace) { Wrap->SetFillEmptySpace(bFillEmptySpace); Applied.Add(TEXT("fill_empty_space")); }
			if (bHasFillSpan) { Wrap->SetFillSpanWhenLessThan(static_cast<float>(FillSpan)); Applied.Add(TEXT("fill_span_when_less_than")); }
			Readback->SetObjectField(TEXT("padding"), FUnrealMCPUtils::MarginToJson(Wrap->Padding));
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(Wrap->HorizontalAlignment));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(Wrap->VerticalAlignment));
			Readback->SetBoolField(TEXT("fill_empty_space"), Wrap->bFillEmptySpace);
			Readback->SetNumberField(TEXT("fill_span_when_less_than"), Wrap->FillSpanWhenLessThan);
		}
		else if (USafeZoneSlot* Safe = Cast<USafeZoneSlot>(Slot))
		{
			FMargin Padding;
			bool bHasPadding = false;
			EHorizontalAlignment HAlign = HAlign_Fill;
			bool bHasHAlign = false;
			EVerticalAlignment VAlign = VAlign_Fill;
			bool bHasVAlign = false;
			bool bTitleSafe = false;
			bool bHasTitleSafe = false;
			if (!SlotWrite::ReadMargin(SlotParams, TEXT("padding"), Padding, bHasPadding, Error)
				|| !SlotWrite::ReadHAlign(SlotParams, HAlign, bHasHAlign, Error)
				|| !SlotWrite::ReadVAlign(SlotParams, VAlign, bHasVAlign, Error)
				|| !_PieHandler::ReadBool(SlotParams, TEXT("title_safe"), bTitleSafe, bHasTitleSafe, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
			if (bHasPadding) { Safe->Padding = Padding; Applied.Add(TEXT("padding")); }
			if (bHasHAlign) { Safe->HAlign = HAlign; Applied.Add(TEXT("horizontal_alignment")); }
			if (bHasVAlign) { Safe->VAlign = VAlign; Applied.Add(TEXT("vertical_alignment")); }
			if (bHasTitleSafe) { Safe->bIsTitleSafe = bTitleSafe; Applied.Add(TEXT("title_safe")); }
			Safe->SynchronizeProperties();
			Readback->SetObjectField(TEXT("padding"), FUnrealMCPUtils::MarginToJson(Safe->Padding));
			Readback->SetStringField(TEXT("horizontal_alignment"), SlotWrite::HAlignName(Safe->HAlign));
			Readback->SetStringField(TEXT("vertical_alignment"), SlotWrite::VAlignName(Safe->VAlign));
			Readback->SetBoolField(TEXT("title_safe"), Safe->bIsTitleSafe);
		}
		else if (UOverlaySlot* Overlay = Cast<UOverlaySlot>(Slot))
		{
			if (!SlotWrite::ApplyPaddingSlot(Overlay, SlotParams, Readback, Applied, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
		}
		else if (UScrollBoxSlot* Scroll = Cast<UScrollBoxSlot>(Slot))
		{
			if (!SlotWrite::ApplyPaddingSlot(Scroll, SlotParams, Readback, Applied, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
		}
		else if (UBorderSlot* Border = Cast<UBorderSlot>(Slot))
		{
			if (!SlotWrite::ApplyPaddingSlot(Border, SlotParams, Readback, Applied, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
		}
		else if (USizeBoxSlot* SizeSlot = Cast<USizeBoxSlot>(Slot))
		{
			if (!SlotWrite::ApplyPaddingSlot(SizeSlot, SlotParams, Readback, Applied, Error))
			{
				OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
				return false;
			}
		}
		else
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				FString::Printf(TEXT("slot class '%s' has no runtime writer"), *SlotClass));
			return false;
		}

		Payload->SetObjectField(TEXT("slot_readback"), Readback);
		Payload->SetStringField(TEXT("slot_class"), SlotClass);
		return true;
	}
}
