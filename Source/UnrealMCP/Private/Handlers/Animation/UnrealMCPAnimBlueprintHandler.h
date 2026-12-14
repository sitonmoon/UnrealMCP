#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UAnimBlueprint;

class FUnrealMCPAnimBlueprintHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("animblueprint"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListGraphs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListStateMachines(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListPlayers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSlots(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListLayers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListOverrides(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPreview(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPlayer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameCache(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameStateMachine(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListBlendLayers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddBlendPose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveBlendPose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetBlendLayer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPinVisibility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetLayer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTransition(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTransitionRule(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetConduitRule(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPinBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddBlendListPose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveBlendListPose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetIk(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetModifyBone(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAdditive(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddState(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddConduit(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameState(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveState(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddTransition(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveTransition(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEntry(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetState(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListNodes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPin(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleConnect(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDisconnect(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetOverride(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
};
