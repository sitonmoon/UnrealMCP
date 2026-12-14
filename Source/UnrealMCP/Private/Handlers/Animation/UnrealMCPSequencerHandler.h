#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class ULevelSequence;
class UMovieScene;

class FUnrealMCPSequencerHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("sequencer"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPlayback(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListBindings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddPossessable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddSpawnable(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListTracks(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTransformKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTransformKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetVisibilityKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetVisibilityKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAnimations(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAnimation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListCameraCuts(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCameraCuts(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAudio(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAudio(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetFadeKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetFadeKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSubsequences(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddSubsequence(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListEvents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveTrack(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveSection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleOpen(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTime(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTime(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandlePlay(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandlePause(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetSpawnKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSpawnKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAttachments(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAttachment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListMaterialParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetMaterialParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListCollectionParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCollectionParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListLevelVisibility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetLevelVisibility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetSlomoKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSlomoKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddComponent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetPropertyKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetPropertyKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetCameraKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCameraKeys(const TSharedPtr<FJsonObject>& Params) const;

	ULevelSequence* LoadSequence(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
	UMovieScene* LoadMovieScene(const TSharedPtr<FJsonObject>& Params, ULevelSequence*& OutSequence, FString& OutCode, FString& OutError) const;
};
