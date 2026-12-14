#include "Testing/UnrealMCPDragProbeWidget.h"

#include "Blueprint/DragDropOperation.h"
#include "Input/Reply.h"

FReply UUnrealMCPDragProbeWidget::NativeOnMouseButtonDown(
	const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
}

void UUnrealMCPDragProbeWidget::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	++DragDetectedCount;
	UDragDropOperation* Operation = NewObject<UDragDropOperation>(this);
	Operation->Payload = this;
	Operation->Pivot = EDragPivot::CenterCenter;
	OutOperation = Operation;
}

void UUnrealMCPDragProbeWidget::NativeOnDragEnter(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	++DragEnterCount;
	LastPayloadName = InOperation && InOperation->Payload
		? InOperation->Payload->GetName()
		: FString();
}

bool UUnrealMCPDragProbeWidget::NativeOnDragOver(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	++DragOverCount;
	return true;
}

bool UUnrealMCPDragProbeWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	++DropCount;
	bLastDropHandled = true;
	LastPayloadName = InOperation && InOperation->Payload
		? InOperation->Payload->GetName()
		: FString();
	return true;
}
