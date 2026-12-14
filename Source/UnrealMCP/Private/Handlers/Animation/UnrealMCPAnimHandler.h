#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UBlendSpaceBase;
class USkeletalMesh;
class USkeletalMeshSocket;
class USkeleton;

class FUnrealMCPAnimHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("anim"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleSkeletonGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonGetRefPose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceCapture(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListSockets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonSetSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonSetRetargetMode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListSlots(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonSetPreviewMesh(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRenameSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonSetSlotGroup(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddSlotGroup(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveSlotGroup(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListVirtualBones(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddVirtualBone(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveVirtualBone(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRenameVirtualBone(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListCurves(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddCurve(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveCurve(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListNotifies(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddNotify(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveNotify(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListSyncMarkers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonAddSyncMarker(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonRemoveSyncMarker(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListBlendProfiles(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSkeletonListRetargetSources(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMeshGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMeshListSockets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceListNotifies(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceAddNotify(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceRemoveNotify(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceSetNotify(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceListCurves(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceGetCurve(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceSetCurve(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceListBoneTracks(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceGetBonePose(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceOffsetBoneRotation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceOffsetBoneTranslation(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceListSyncMarkers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceAddSyncMarker(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceRemoveSyncMarker(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSequenceSetAdditive(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageListSections(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageSetSection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageListSegments(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageSetSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageSetBlend(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageAddSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageRemoveSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageSetSlot(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageAddSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageRemoveSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageRemoveSection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMontageSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeListSegments(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeAddSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeSetSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeRemoveSegment(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompositeSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBlendSpaceGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBlendSpaceSetSamples(const TSharedPtr<FJsonObject>& Params) const;
};
