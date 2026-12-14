#include "Handlers/Levels/UnrealMCPPieHandler.h"
#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "InputCoreTypes.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPPieHandler::HandleDragWidget(
	const TSharedPtr<FJsonObject>& Params) const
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
	const FString SourceName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	UWidget* Source = _PieHandler::FindDescendantWidget(Root, SourceName, FindError);
	if (!Source)
	{
		return FindError;
	}

	const FString TargetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("to_widget"));
	const bool bHasTargetWidget = !TargetName.IsEmpty();
	const bool bHasTargetX = Params.IsValid() && Params->HasField(TEXT("to_x"));
	const bool bHasTargetY = Params.IsValid() && Params->HasField(TEXT("to_y"));
	if (bHasTargetWidget && (bHasTargetX || bHasTargetY))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("to_widget and to_x/to_y are mutually exclusive"));
	}
	if (!bHasTargetWidget && (!bHasTargetX || !bHasTargetY))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("to_widget or both to_x and to_y are required"));
	}
	UWidget* Target = nullptr;
	FVector2D TargetCenter = FVector2D::ZeroVector;
	if (bHasTargetWidget)
	{
		Target = _PieHandler::FindDescendantWidget(Root, TargetName, FindError);
		if (!Target)
		{
			return FindError;
		}
		if (!Target->GetCachedWidget().IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("WidgetNotConstructed"), TEXT("target widget has no constructed Slate geometry"));
		}
		FVector2D Size;
		bool bOnScreen = false;
		_PieHandler::WidgetGeometryToViewport(
			World, Target->GetCachedGeometry(), TargetCenter, Size, bOnScreen);
		if (!bOnScreen)
		{
			return FUnrealMCPResult::Error(
				TEXT("OutsideViewport"), TEXT("target widget is outside the viewport"));
		}
	}
	else
	{
		double ToX = 0.0;
		double ToY = 0.0;
		if (!Params->TryGetNumberField(TEXT("to_x"), ToX)
			|| !Params->TryGetNumberField(TEXT("to_y"), ToY)
			|| !FMath::IsFinite(ToX) || !FMath::IsFinite(ToY))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("to_x and to_y must be finite numbers"));
		}
		TargetCenter = FVector2D(ToX, ToY);
	}
	if (!Source->GetCachedWidget().IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("WidgetNotConstructed"), TEXT("source widget has no constructed Slate geometry"));
	}
	FVector2D SourceCenter = FVector2D::ZeroVector;
	FVector2D SourceSize;
	bool bSourceOnScreen = false;
	_PieHandler::WidgetGeometryToViewport(
		World, Source->GetCachedGeometry(), SourceCenter, SourceSize, bSourceOnScreen);
	if (!bSourceOnScreen)
	{
		return FUnrealMCPResult::Error(
			TEXT("OutsideViewport"), TEXT("source widget is outside the viewport"));
	}

	int32 Steps = 8;
	FUnrealMCPResult StepsError;
	if (!FUnrealMCPUtils::ReadIntRange(Params, TEXT("steps"), 8, 2, 32, Steps, StepsError))
	{
		return StepsError;
	}
	int32 IntervalMs = 0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("interval_ms"), 0, 0, 1000, IntervalMs, StepsError))
	{
		return StepsError;
	}
	int32 UserIndex = 0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("user_index"), 0, 0, 9, UserIndex, StepsError))
	{
		return StepsError;
	}
	int32 TouchIndex = 0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("touch_index"), 0, 0, 9, TouchIndex, StepsError))
	{
		return StepsError;
	}
	const bool bTouch = FUnrealMCPUtils::GetBoolParam(Params, TEXT("touch"), false);
	const FString ButtonName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("button"), TEXT("left")).ToLower();
	FKey ButtonKey = EKeys::LeftMouseButton;
	if (ButtonName == TEXT("left"))
	{
		ButtonKey = EKeys::LeftMouseButton;
	}
	else if (ButtonName == TEXT("right"))
	{
		ButtonKey = EKeys::RightMouseButton;
	}
	else if (ButtonName == TEXT("middle"))
	{
		ButtonKey = EKeys::MiddleMouseButton;
	}
	else
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("button must be left, right, or middle"));
	}

	FWidgetPath Path;
	FVector2D SlatePos = FVector2D::ZeroVector;
	FString PathError;
	if (!_PieHandler::LocatePointerPath(
			World, SourceCenter, UserIndex, Path, SlatePos, PathError))
	{
		return FUnrealMCPResult::Error(
			TEXT("PathNotFound"), PathError.IsEmpty() ? TEXT("no Slate path at source widget") : PathError);
	}
	TSet<FKey> Pressed;
	TSet<int32> ActiveTouches;
	Pressed.Add(ButtonKey);
	if (bTouch)
	{
		ActiveTouches.Add(TouchIndex);
	}
	bool bHandled = false;
	_PieHandler::SendPointerEvent(
		Path,
		SlatePos,
		TEXT("down"),
		Pressed,
		ButtonKey,
		UserIndex,
		bTouch,
		bTouch ? true : false,
		TouchIndex,
		bHandled);

	UDragDropOperation* Operation = nullptr;
	TArray<TSharedPtr<FJsonValue>> StepRows;
	int32 PathFailures = 0;
	int32 SleepBudgetMs = 5000;
	FWidgetPath LastPath = Path;
	FVector2D LastSlatePos = SlatePos;
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const double Alpha = static_cast<double>(Step) / static_cast<double>(Steps);
		const FVector2D Pos(
			FMath::Lerp(SourceCenter.X, TargetCenter.X, Alpha),
			FMath::Lerp(SourceCenter.Y, TargetCenter.Y, Alpha));
		FWidgetPath MovePath;
		FVector2D MoveSlatePos;
		FString MoveError;
		bool bMoveHandled = false;
		bool bPathOk = _PieHandler::LocatePointerPath(
			World, Pos, UserIndex, MovePath, MoveSlatePos, MoveError);
		if (bPathOk)
		{
			if (IntervalMs > 0 && SleepBudgetMs > 0)
			{
				const int32 WaitMs = FMath::Min(IntervalMs, SleepBudgetMs);
				FPlatformProcess::Sleep(static_cast<float>(WaitMs) / 1000.0f);
				SleepBudgetMs -= WaitMs;
			}
			_PieHandler::SendPointerEvent(
				MovePath,
				MoveSlatePos,
				TEXT("move"),
				Pressed,
				FKey(),
				UserIndex,
				bTouch,
				bTouch ? true : false,
				TouchIndex,
				bMoveHandled);
			LastPath = MovePath;
			LastSlatePos = MoveSlatePos;
			bHandled = bHandled || bMoveHandled;
			if (!Operation)
			{
				Operation = UWidgetBlueprintLibrary::GetDragDroppingContent();
			}
		}
		else
		{
			++PathFailures;
		}
		TSharedPtr<FJsonObject> StepRow = MakeShared<FJsonObject>();
		StepRow->SetNumberField(TEXT("x"), Pos.X);
		StepRow->SetNumberField(TEXT("y"), Pos.Y);
		StepRow->SetBoolField(TEXT("path_ok"), bPathOk);
		StepRow->SetBoolField(TEXT("handled"), bMoveHandled);
		StepRow->SetBoolField(TEXT("dragging"), Operation != nullptr);
		StepRows.Add(MakeShareable(new FJsonValueObject(StepRow)));
	}

	bool bUpHandled = false;
	Pressed.Remove(ButtonKey);
	ActiveTouches.Remove(TouchIndex);
	_PieHandler::SendPointerEvent(
		LastPath,
		LastSlatePos,
		TEXT("up"),
		Pressed,
		ButtonKey,
		UserIndex,
		bTouch,
		false,
		TouchIndex,
		bUpHandled);
	const bool bDragDroppingAfterRelease =
		UWidgetBlueprintLibrary::GetDragDroppingContent() != nullptr;
	if (bDragDroppingAfterRelease)
	{
		UWidgetBlueprintLibrary::CancelDragDrop();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("drag_started"), Operation != nullptr);
	Payload->SetBoolField(TEXT("drop_completed"), Operation != nullptr && bUpHandled);
	Payload->SetBoolField(TEXT("is_drag_dropping_after_release"), bDragDroppingAfterRelease);
	Payload->SetNumberField(TEXT("path_failures"), PathFailures);
	Payload->SetArrayField(TEXT("steps"), StepRows);
	Payload->SetBoolField(TEXT("handled"), bHandled || bUpHandled);
	Payload->SetStringField(TEXT("source"), Source->GetName());
	Payload->SetStringField(TEXT("target"), Target ? Target->GetName() : FString());
	if (Operation)
	{
		TSharedPtr<FJsonObject> OperationJson = MakeShared<FJsonObject>();
		OperationJson->SetStringField(
			TEXT("class"), Operation->GetClass() ? Operation->GetClass()->GetPathName() : FString());
		if (Operation->Payload)
		{
			OperationJson->SetStringField(
				TEXT("payload_class"), Operation->Payload->GetClass()->GetPathName());
			OperationJson->SetStringField(TEXT("payload_name"), Operation->Payload->GetName());
			OperationJson->SetStringField(TEXT("payload_path"), Operation->Payload->GetPathName());
		}
		if (Operation->DefaultDragVisual)
		{
			OperationJson->SetStringField(
				TEXT("default_drag_visual"), Operation->DefaultDragVisual->GetName());
		}
		OperationJson->SetNumberField(TEXT("pivot"), static_cast<int32>(Operation->Pivot));
		OperationJson->SetNumberField(TEXT("offset_x"), Operation->Offset.X);
		OperationJson->SetNumberField(TEXT("offset_y"), Operation->Offset.Y);
		Payload->SetObjectField(TEXT("operation"), OperationJson);
	}
	_PieHandler::SetInstance(Payload, Instance);

	if (!Operation)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("source"), Source->GetName());
		Details->SetStringField(
			TEXT("hint"),
			TEXT("The source widget must request DetectDrag from its mouse-down handler; otherwise Slate never starts a drag."));
		return FUnrealMCPResult::Error(
			TEXT("DragNotStarted"), TEXT("pointer drag did not start"), Details);
	}
	return FUnrealMCPResult::Ok(Payload);
}
