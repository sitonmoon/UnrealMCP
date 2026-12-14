#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UWidget;
class UWidgetBlueprint;
class UPanelSlot;
class UUserWidget;

namespace _WidgetLayoutHandler
{
	TArray<FString> SlotAllowedKeys(const FString& SlotClassName);
	TSharedPtr<FJsonObject> BuildSlotLayoutJson(UPanelSlot* Slot);
}

namespace _WidgetSemantics
{
	void Append(UWidget* Widget, const TSharedPtr<FJsonObject>& Payload);
}

class FUnrealMCPWidgetHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("widget"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListWidgets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetParent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSlotLayout(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleApplyLayout(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetLayoutReport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBuild(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClear(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetStyle(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExtendedStyle(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		const FString& Kind,
		const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBackgroundBlurStyle(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		const FString& Kind,
		const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleThrobberStyle(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		const FString& Kind,
		const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDynamicEntryBoxStyle(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		const FString& Kind,
		const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPropertiesMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAnimations(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDeleteAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAnimationRange(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListTracks(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetInfinity(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveTrack(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListBindings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListBindable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClearBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListRequired(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleValidate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleWrap(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReplace(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReplaceWithChild(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListClasses(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListTexts(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetCategory(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCategory(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSlots(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAnimatable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAnimationEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetDesigner(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetDesigner(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetDesignerFlags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicateAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAnimationEvents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveAnimationEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListMaterialParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCopy(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetNavigation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNavigation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAnimationRate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCopyAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCapture(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult ApplyAnimationPreview(
		UWidgetBlueprint* WidgetBlueprint,
		UUserWidget* UserWidget,
		const TSharedPtr<FJsonObject>& Params,
		TSharedPtr<FJsonObject>& OutPayload) const;

	void RetargetWidgetAnimations(UWidgetBlueprint* WidgetBlueprint, FName OldName, FName NewName) const;
	void RemoveWidgetFromAnimations(UWidgetBlueprint* WidgetBlueprint, const TArray<FName>& WidgetNames) const;

	UWidgetBlueprint* LoadWidgetBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
	FUnrealMCPResult FinishWidgetWrite(UWidgetBlueprint* WidgetBlueprint, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& ExtraResult, bool bNewAsset = false, bool bStructural = true) const;
};
