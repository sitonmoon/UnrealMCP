#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UnrealMCPDragProbeWidget.generated.h"

UCLASS(Blueprintable, meta = (DisplayName = "UnrealMCP Drag Probe"))
class UUnrealMCPDragProbeWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	int32 DragDetectedCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	int32 DragEnterCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	int32 DragOverCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	int32 DropCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	bool bLastDropHandled = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UnrealMCP")
	FString LastPayloadName;

protected:
	virtual FReply NativeOnMouseButtonDown(
		const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(
		const FGeometry& InGeometry,
		const FPointerEvent& InMouseEvent,
		UDragDropOperation*& OutOperation) override;
	virtual void NativeOnDragEnter(
		const FGeometry& InGeometry,
		const FDragDropEvent& InDragDropEvent,
		UDragDropOperation* InOperation) override;
	virtual bool NativeOnDragOver(
		const FGeometry& InGeometry,
		const FDragDropEvent& InDragDropEvent,
		UDragDropOperation* InOperation) override;
	virtual bool NativeOnDrop(
		const FGeometry& InGeometry,
		const FDragDropEvent& InDragDropEvent,
		UDragDropOperation* InOperation) override;
};
