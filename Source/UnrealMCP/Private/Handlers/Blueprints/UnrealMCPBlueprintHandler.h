#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UBlueprint;
class USCS_Node;
class UActorComponent;

class FUnrealMCPBlueprintHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("blueprint"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListVariables(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetVariableDefault(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListLocalVariables(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddLocalVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetLocalVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveLocalVariable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListComponents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListComponentSockets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicateComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCopyComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddConstructionComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListComponentOverrides(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleResetComponentOverride(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetChildActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetChildActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetCollision(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCollision(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetSpline(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSpline(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListFunctions(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleOpenFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListGraphs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListNodes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddMacro(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveMacro(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetMacro(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleConnectPins(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBreakPinLinks(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPinDefault(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMoveNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListOverrides(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddOverride(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListInterfaces(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInterface(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveInterface(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListCallables(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListComponentEvents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListDispatchers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddDispatcher(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveDispatcher(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetDispatcher(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListTimelines(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddTimeline(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveTimeline(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTimeline(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddTimelineTrack(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveTimelineTrack(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTimelineTrack(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddComponentEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddComment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetComment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddPin(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemovePin(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSplitPin(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRecombinePin(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetClassSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetClassSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListInputActions(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListInputAxes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInputAction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInputAxis(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListInputKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInputKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInputTouch(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddSpawnActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddCreateWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddGetSubsystem(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFindNodes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListLinks(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleTraceFlow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFindNodeReferences(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListActorEvents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddActorEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNodeComment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddKnot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCopyNodes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddEventGraph(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameEventGraph(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEventGraph(const TSharedPtr<FJsonObject>& Params) const;

	UBlueprint* LoadBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
	FUnrealMCPResult LoadFailed(const FString& Error) const;
	FUnrealMCPResult FinishBlueprintWrite(UBlueprint* Blueprint, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& ExtraResult, bool bNewAsset = false) const;
	UObject* ResolvePropertyTarget(UBlueprint* Blueprint, const FString& TargetName, bool bCreateOverride, bool& bOutInherited, FString& OutError, bool* bOutNative = nullptr, FString* OutCode = nullptr, bool* bOutConstruction = nullptr) const;
	void CollectScsNodes(UBlueprint* Blueprint, bool bInherited, TArray<TSharedPtr<FJsonValue>>& OutComponents) const;

	mutable bool bCreateMissingLevelBlueprint = false;
	mutable FString BlueprintLoadCode;
};
