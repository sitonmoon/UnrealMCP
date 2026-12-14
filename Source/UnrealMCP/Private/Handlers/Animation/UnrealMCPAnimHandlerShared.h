// Shared declarations for _AnimHandler. Definitions live in UnrealMCPAnimHandler.cpp.
#pragma once

#include "Handlers/Animation/UnrealMCPAnimHandler.h"

#include "AlphaBlend.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AimOffsetBlendSpace1D.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendProfile.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "AnimationBlueprintLibrary.h"
#include "Factories/AnimCompositeFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Curves/CurveFloat.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"

namespace _AnimHandler
{
bool ReadNumberArray(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, TArray<float>& OutValues, FString& OutError);

	FUnrealMCPResult SegmentNotFoundError(int32 Index, int32 Count, const FString& SlotName = FString());

	FString RetargetModeToString(EBoneTranslationRetargetingMode::Type Mode);

	bool ParseRetargetMode(const FString& Text, EBoneTranslationRetargetingMode::Type& OutMode, FString& OutError);

	FString AdditiveTypeToString(EAdditiveAnimationType Type);

	FString RootLockToString(ERootMotionRootLock::Type Lock);

	bool ParseRootLock(const FString& Text, ERootMotionRootLock::Type& OutLock, FString& OutError);

	TSharedPtr<FJsonObject> SocketToJson(const USkeletalMeshSocket* Socket);

	TArray<TSharedPtr<FJsonValue>> SocketsToJson(const TArray<USkeletalMeshSocket*>& Sockets);

	int32 FindBoneIndex(const USkeleton* Skeleton, const FString& BoneName);

	FString BoneSuggestion(const USkeleton* Skeleton, const FString& BoneName);

	TArray<FString> SocketNames(const USkeleton* Skeleton);

	void CollectCurveNames(const USkeleton* Skeleton, TArray<FName>& OutNames);

	int32 CountSlotNames(const USkeleton* Skeleton);

	int32 CountBlendProfiles(const USkeleton* Skeleton);

	const FVirtualBone* FindVirtualBone(const USkeleton* Skeleton, FName Name);

	bool VirtualBonePairExists(const USkeleton* Skeleton, FName Source, FName Target);

	TSharedPtr<FJsonObject> VirtualBoneToJson(const FVirtualBone& Bone);

	TSharedPtr<FJsonObject> SkeletonCurveToJson(const USkeleton* Skeleton, FName Name);

	TArray<TSharedPtr<FJsonValue>> NameArrayToJson(const TArray<FName>& Names);

	TSharedPtr<FJsonObject> NamedListPayload(
		const USkeleton* Skeleton,
		const TCHAR* Field,
		const TArray<TSharedPtr<FJsonValue>>& Values,
		const TSharedPtr<FJsonObject>& Params = nullptr);

	bool ReadSlotGroup(const TSharedPtr<FJsonObject>& Params, bool bRequired, FName& OutGroup, FString& OutError);

	TSharedPtr<FJsonObject> SlotPayload(const USkeleton* Skeleton, FName SlotName);

	TSharedPtr<FJsonObject> SkeletonToJson(
		USkeleton* Skeleton,
		bool bIncludeCompatibleAnimations,
		const FUnrealMCPJsonFieldSet* BoneFields = nullptr,
		int32 Offset = 0,
		int32 Limit = 0,
		const TArray<FString>& CompatiblePaths = TArray<FString>(),
		int32 MaxCompatibleAssets = 5000,
		double MaxCompatibleSeconds = 2.0);

	FString NotifyClassPath(const FAnimNotifyEvent& Event);

	FString NotifyTrackName(const UAnimSequenceBase* Sequence, int32 TrackIndex);

	TSharedPtr<FJsonObject> NotifyToJson(const UAnimSequenceBase* Sequence, int32 Index);

	TSharedPtr<FJsonObject> NotifiesToJson(const UAnimSequenceBase* Sequence);

	int32 EnsureNotifyTrack(UAnimSequenceBase* Sequence, const FString& TrackName);

	int32 FindNotifyByGuid(const UAnimSequenceBase* Sequence, const FGuid& Guid);

	void ReleaseNotifyObjects(FAnimNotifyEvent& Event);

	bool IsNotifyTimeValid(const UAnimSequenceBase* Sequence, float Time, float Duration, FString& OutError);

	TSharedPtr<FJsonObject> SequenceToJson(UAnimSequence* Sequence);

	TSharedPtr<FJsonObject> BlendToJson(const FAlphaBlend& Blend);

	FString SlotNameForIndex(const UAnimMontage* Montage, int32 SlotIndex);

	int32 FindSlotIndex(const UAnimMontage* Montage, const FString& SlotName);

	void CollectSlotNames(const UAnimMontage* Montage, TArray<FString>& Out);

	void CollectSectionNames(const UAnimMontage* Montage, TArray<FString>& Out);

	TSharedPtr<FJsonObject> SectionToJson(const UAnimMontage* Montage, int32 Index);

	TSharedPtr<FJsonObject> MontageToJson(UAnimMontage* Montage);

	int32 BlendAxisCount(const UBlendSpaceBase* BlendSpace);

	FBlendParameter* GetBlendAxis(UBlendSpaceBase* BlendSpace, int32 Index);

	bool SetSampleRate(UBlendSpaceBase* BlendSpace, int32 Index, float Rate);

	TSharedPtr<FJsonObject> BlendSpaceToJson(UBlendSpaceBase* BlendSpace);

	bool IsIdentityQuat(const FQuat& Rotation);

	FString AdditiveBasePoseToString(EAdditiveBasePoseType Type);

	bool ParseAdditiveType(const FString& Text, EAdditiveAnimationType& OutType, FString& OutError);

	bool ParseAdditiveBasePose(const FString& Text, EAdditiveBasePoseType& OutType, FString& OutError);

	TSharedPtr<FJsonObject> AdditiveToJson(const UAnimSequence* Sequence);

	TSharedPtr<FJsonObject> BoneOffsetPayload(
		const UAnimSequence* Sequence,
		const FString& Bone,
		int32 KeyCount,
		bool bTrackCreated,
		const TCHAR* OffsetField,
		const TSharedPtr<FJsonObject>& Offset);

	bool ResolveSequenceBone(
		UAnimSequence* Sequence,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutBoneIndex,
		FString& OutBoneName,
		FString& OutCode,
		FString& OutError);

	void OffsetRotationKeys(TArray<FQuat>& Keys, const FQuat& Delta);

	void WriteSegmentFields(const TSharedPtr<FJsonObject>& Json, const FAnimSegment& Segment, int32 Index);

	TSharedPtr<FJsonObject> SegmentToJson(const FAnimSegment& Segment, int32 Index, const FString& SlotName);

	TSharedPtr<FJsonObject> CompositeSegmentToJson(const FAnimSegment& Segment, int32 Index);

	FString SlotGroupName(const UAnimMontage* Montage, FName SlotName);

	bool ReadRequiredName(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FName& OutName, FString& OutError);

	bool SkeletonSlotNeedsWrite(const USkeleton* Skeleton, FName SlotName, bool bHasGroup, FName GroupName);

	void WriteSkeletonSlot(USkeleton* Skeleton, FName SlotName, bool bHasGroup, FName GroupName);

	void RefreshMontageStructure(UAnimMontage* Montage);

	void RelinkAfterSlotRemoved(UAnimMontage* Montage, int32 RemovedIndex);

	bool ValidatePlayRate(float PlayRate, FString& OutError);

	bool ValidateLoopCount(int32 LoopCount, FString& OutError);

	bool ValidateSegmentRange(UAnimSequenceBase* Source, float AnimStart, float AnimEnd, FString& OutError);

	UAnimSequence* LoadCompatibleSequence(
		const FString& Path,
		const USkeleton* Skeleton,
		FString& OutCode,
		FString& OutError);

	UAnimSequenceBase* LoadComposableAnimation(
		const FString& Path,
		const USkeleton* Skeleton,
		FString& OutCode,
		FString& OutError);

	bool ReferencesOwner(const UAnimCompositeBase* Owner, const UAnimSequenceBase* Source);

	bool MakeSegment(
		UAnimSequenceBase* Animation,
		float StartPos,
		bool bAnimStart,
		float AnimStart,
		bool bAnimEnd,
		float AnimEnd,
		bool bRate,
		float PlayRate,
		bool bLoop,
		int32 LoopCount,
		FAnimSegment& OutSegment,
		FString& OutError);

	void StableSortSegments(TArray<FAnimSegment>& Segments);

	int32 PackedSegmentIndex(const TArray<FAnimSegment>& Segments, int32 TargetIndex);

	void ClampNotifiesToLength(UAnimSequenceBase* Sequence);

	int32 RefreshComposite(UAnimComposite* Composite, int32 TargetIndex);

	TSharedPtr<FJsonObject> CompositeToJson(UAnimComposite* Composite);

	TArray<TSharedPtr<FJsonValue>> CompositeSegmentsToJson(const UAnimComposite* Composite);

	TSharedPtr<FJsonObject> MontageSlotToJson(const UAnimMontage* Montage, int32 SlotIndex, bool bSkeletonModified);

	bool PrepareSkeletonSlot(
		UAnimMontage* Montage,
		FName SlotName,
		bool bHasGroup,
		FName GroupName,
		bool& bSkeletonModified,
		FString& OutCode,
		FString& OutError);

	FUnrealMCPResult FinishMontageAndSkeleton(
		UAnimMontage* Montage,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload,
		bool bSkeletonModified);

	FUnrealMCPResult AssetNotFoundResult(
		const TCHAR* Code, const FString& Path, const FString& Message);

	FUnrealMCPResult NotifyIndexNotFound(const UAnimSequenceBase* Sequence, int32 Index);

	struct FAnimCompatibleScan
	{
		int32 Count = 0;
		int32 Scanned = 0;
		bool bTruncated = false;
		FString StoppedReason;
		int32 ElapsedMs = 0;
	};

	FAnimCompatibleScan CountCompatibleAnimations(
		const USkeleton* Skeleton,
		const TArray<FString>& Paths,
		int32 MaxAssets,
		double MaxSeconds);
}
