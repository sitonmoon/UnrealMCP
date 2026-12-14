#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPPieHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("pie"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetStatus(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleStart(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleStop(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandlePause(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleResume(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListActors(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSearchActorsByProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListComponents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListFunctions(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCallFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetPlayer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleConsole(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCapture(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetSelection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTransformReport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetAnimInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTransform(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListBones(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetBoneTransform(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFocusActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetEntityInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListWidgets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClickWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleHitTest(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandlePointer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleProject(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleInputKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleInputAxis(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetCamera(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleTrace(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetMovement(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetCollision(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSockets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListMaterials(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCamera(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetWorldState(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetWidget(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleWidgetAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSpawnActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDestroyActor(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDestroyActors(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetObject(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDragWidget(const TSharedPtr<FJsonObject>& Params) const;
};
