// Methods split out of UnrealMCPAnimHandler.cpp as an independent translation unit.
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
#include "Handlers/Animation/UnrealMCPAnimHandlerShared.h"

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddNotify(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Skeleton->AnimationNotifies.Contains(Name))
	{
		return FUnrealMCPResult::Error(TEXT("NotifyExists"), FString::Printf(TEXT("Notify '%s' already exists"), *Name.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->AddNewAnimationNotify(Name);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveNotify(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Skeleton->AnimationNotifies.Contains(Name))
	{
		TArray<FString> NotifyNames;
		for (const FName& NotifyName : Skeleton->AnimationNotifies)
		{
			NotifyNames.Add(NotifyName.ToString());
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("NotifyNotFound"),
			TEXT("notify"),
			Name.ToString(),
			FString::Printf(TEXT("Notify '%s' was not found"), *Name.ToString()),
			NotifyNames);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->AnimationNotifies.Remove(Name);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListSyncMarkers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("markers"), _AnimHandler::NameArrayToJson(Skeleton->GetExistingMarkerNames()), Params));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddSyncMarker(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Skeleton->GetExistingMarkerNames().Contains(Name))
	{
		return FUnrealMCPResult::Error(TEXT("MarkerExists"), FString::Printf(TEXT("Sync marker '%s' already exists"), *Name.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RegisterMarkerName(Name);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveSyncMarker(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Skeleton->GetExistingMarkerNames().Contains(Name))
	{
		TArray<FString> MarkerCandidates;
		for (const FName& MarkerName : Skeleton->GetExistingMarkerNames())
		{
			MarkerCandidates.AddUnique(MarkerName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("MarkerNotFound"),
			FString::Printf(TEXT("Sync marker '%s' was not found"), *Name.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("marker"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					MarkerCandidates,
					Name.ToString(),
					5)));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RemoveMarkerName(Name);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListBlendProfiles(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Profiles;
	for (const UBlendProfile* Profile : Skeleton->BlendProfiles)
	{
		if (!Profile)
		{
			continue;
		}
		TArray<TSharedPtr<FJsonValue>> Bones;
		for (const FBlendProfileBoneEntry& Entry : Profile->ProfileEntries)
		{
			TSharedPtr<FJsonObject> Bone = MakeShared<FJsonObject>();
			Bone->SetStringField(TEXT("bone"), Entry.BoneReference.BoneName.ToString());
			Bone->SetNumberField(TEXT("blend_scale"), Entry.BlendScale);
			Bones.Add(MakeShared<FJsonValueObject>(Bone));
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Profile->GetName());
		Json->SetArrayField(TEXT("bones"), Bones);
		Profiles.Add(MakeShared<FJsonValueObject>(Json));
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("profiles"), Profiles, Params));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListRetargetSources(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Sources;
	for (const TPair<FName, FReferencePose>& Pair : Skeleton->AnimRetargetSources)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Pair.Key.ToString());
		Json->SetStringField(TEXT("mesh"), Pair.Value.SourceReferenceMesh.IsNull() ? FString() : Pair.Value.SourceReferenceMesh.ToString());
		Json->SetNumberField(TEXT("bone_count"), Pair.Value.ReferencePose.Num());
		Sources.Add(MakeShared<FJsonValueObject>(Json));
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("retarget_sources"), Sources, Params));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString SkeletonPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("skeleton"));
	const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	const FString PreviewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("preview_mesh"));
	if (SkeletonPath.IsEmpty() && AnimationPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("skeleton or animation is required"));
	}

	FString Code;
	FString Error;
	USkeleton* RequestedSkeleton = nullptr;
	if (!SkeletonPath.IsEmpty())
	{
		UObject* SkeletonObject = FUnrealMCPUtils::LoadAsset(SkeletonPath, Error);
		RequestedSkeleton = Cast<USkeleton>(SkeletonObject);
		if (!SkeletonObject)
		{
			return _AnimHandler::AssetNotFoundResult(TEXT("SkeletonNotFound"), SkeletonPath, Error);
		}
		if (!RequestedSkeleton)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeleton"), FString::Printf(TEXT("Asset '%s' is not a Skeleton"), *SkeletonPath));
		}
	}

	UAnimSequenceBase* Animation = nullptr;
	if (!AnimationPath.IsEmpty())
	{
		Animation = _AnimHandler::LoadComposableAnimation(AnimationPath, nullptr, Code, Error);
		if (!Animation)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	USkeleton* MontageSkeleton = Animation ? Animation->GetSkeleton() : RequestedSkeleton;
	if (Animation && RequestedSkeleton && (!MontageSkeleton || !MontageSkeleton->IsCompatible(RequestedSkeleton)))
	{
		return FUnrealMCPResult::Error(TEXT("SkeletonMismatch"), TEXT("Animation skeleton is not compatible with the requested skeleton"));
	}
	if (!MontageSkeleton)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation has no skeleton"));
	}

	USkeletalMesh* PreviewMesh = nullptr;
	if (!PreviewPath.IsEmpty())
	{
		UObject* MeshObject = FUnrealMCPUtils::LoadAsset(PreviewPath, Error);
		PreviewMesh = Cast<USkeletalMesh>(MeshObject);
		if (!MeshObject)
		{
			return _AnimHandler::AssetNotFoundResult(TEXT("MeshNotFound"), PreviewPath, Error);
		}
		if (!PreviewMesh)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), FString::Printf(TEXT("Asset '%s' is not a Skeletal Mesh"), *PreviewPath));
		}
		if (!MontageSkeleton->IsCompatibleMesh(PreviewMesh))
		{
			return FUnrealMCPResult::Error(TEXT("MeshIncompatible"), TEXT("Preview mesh is not compatible with the target skeleton"));
		}
	}

	UAnimSequence* SequenceSource = Cast<UAnimSequence>(Animation);
	if (Animation && !SequenceSource)
	{
		FAnimTrack EmptyTrack;
		if (!EmptyTrack.IsValidToAdd(Animation))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added"), *AnimationPath));
		}
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
	Factory->bEditAfterNew = false;
	Factory->TargetSkeleton = MontageSkeleton;
	Factory->SourceAnimation = SequenceSource;
	Factory->PreviewSkeletalMesh = PreviewMesh;
	UAnimMontage* Montage = Cast<UAnimMontage>(Factory->FactoryCreateNew(
		UAnimMontage::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone,
		nullptr,
		GWarn));
	if (!Montage)
	{
		Package->MarkPendingKill();
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("AnimMontage factory failed"));
	}

	if (Animation && !SequenceSource)
	{
		if (_AnimHandler::ReferencesOwner(Montage, Animation))
		{
			FUnrealMCPUtils::DiscardNewAsset(Montage);
			return FUnrealMCPResult::Error(TEXT("RecursiveReference"), TEXT("The animation references this asset"));
		}
		if (Montage->SlotAnimTracks.Num() == 0)
		{
			FUnrealMCPUtils::DiscardNewAsset(Montage);
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("AnimMontage factory did not create a slot"));
		}
	}

	bool bSkeletonModified = false;
	if (!MontageSkeleton->ContainsSlotName(FAnimSlotGroup::DefaultSlotName))
	{
		if (!FUnrealMCPUtils::CheckoutForEdit(MontageSkeleton, Error))
		{
			FUnrealMCPUtils::DiscardNewAsset(Montage);
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		MontageSkeleton->RegisterSlotNode(FAnimSlotGroup::DefaultSlotName);
		bSkeletonModified = true;
		const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
		if (!FUnrealMCPUtils::CheckoutAndSave(MontageSkeleton, bSave, Error))
		{
			FUnrealMCPUtils::DiscardNewAsset(Montage);
			return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
		}
	}

	if (Animation && !SequenceSource)
	{
		FAnimSegment NewSegment;
		NewSegment.AnimReference = Animation;
		NewSegment.AnimStartTime = 0.f;
		NewSegment.AnimEndTime = Animation->GetPlayLength();
		NewSegment.AnimPlayRate = 1.f;
		NewSegment.LoopingCount = 1;
		NewSegment.StartPos = 0.f;
		Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Add(NewSegment);
		_AnimHandler::RefreshMontageStructure(Montage);
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Montage);
	TSharedPtr<FJsonObject> Payload = _AnimHandler::MontageToJson(Montage);
	Payload->SetBoolField(TEXT("skeleton_modified"), bSkeletonModified);
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload, true);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageAddSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bHasGroup = Params->HasField(TEXT("group"));
	FName GroupName = NAME_None;
	if (bHasGroup && !_AnimHandler::ReadRequiredName(Params, TEXT("group"), GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (_AnimHandler::FindSlotIndex(Montage, SlotName.ToString()) != INDEX_NONE)
	{
		return FUnrealMCPResult::Error(TEXT("SlotExists"), FString::Printf(TEXT("Slot '%s' already exists"), *SlotName.ToString()));
	}

	bool bSkeletonModified = false;
	if (!_AnimHandler::PrepareSkeletonSlot(Montage, SlotName, bHasGroup, GroupName, bSkeletonModified, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bSkeletonModified)
	{
		_AnimHandler::WriteSkeletonSlot(Montage->GetSkeleton(), SlotName, bHasGroup, GroupName);
	}
	Montage->AddSlot(SlotName);
	const int32 NewIndex = Montage->SlotAnimTracks.Num() - 1;
	return _AnimHandler::FinishMontageAndSkeleton(Montage, Params, _AnimHandler::MontageSlotToJson(Montage, NewIndex, bSkeletonModified), bSkeletonModified);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageRemoveSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const int32 SlotIndex = _AnimHandler::FindSlotIndex(Montage, SlotName.ToString());
	if (SlotIndex == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(TEXT("SlotNotFound"), FString::Printf(TEXT("Slot '%s' was not found"), *SlotName.ToString()));
	}
	if (Montage->SlotAnimTracks.Num() <= 1)
	{
		return FUnrealMCPResult::Error(TEXT("SlotRequired"), TEXT("A montage must keep at least one slot"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Montage->SlotAnimTracks.RemoveAt(SlotIndex);
	_AnimHandler::RelinkAfterSlotRemoved(Montage, SlotIndex);
	_AnimHandler::RefreshMontageStructure(Montage);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	Payload->SetStringField(TEXT("slot"), SlotName.ToString());
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageSetSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const int32 SlotIndex = _AnimHandler::FindSlotIndex(Montage, SlotName.ToString());
	if (SlotIndex == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(TEXT("SlotNotFound"), FString::Printf(TEXT("Slot '%s' was not found"), *SlotName.ToString()));
	}

	const bool bRename = Params->HasField(TEXT("new_name"));
	const bool bHasGroup = Params->HasField(TEXT("group"));
	if (!bRename && !bHasGroup)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name or group is required"));
	}
	FName NewName = SlotName;
	if (bRename && !_AnimHandler::ReadRequiredName(Params, TEXT("new_name"), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName GroupName = NAME_None;
	if (bHasGroup && !_AnimHandler::ReadRequiredName(Params, TEXT("group"), GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (NewName != SlotName)
	{
		const int32 Existing = _AnimHandler::FindSlotIndex(Montage, NewName.ToString());
		if (Existing != INDEX_NONE && Existing != SlotIndex)
		{
			return FUnrealMCPResult::Error(TEXT("SlotExists"), FString::Printf(TEXT("Slot '%s' already exists"), *NewName.ToString()));
		}
	}

	bool bSkeletonModified = false;
	if (!_AnimHandler::PrepareSkeletonSlot(Montage, NewName, bHasGroup, GroupName, bSkeletonModified, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bSkeletonModified)
	{
		_AnimHandler::WriteSkeletonSlot(Montage->GetSkeleton(), NewName, bHasGroup, GroupName);
	}
	Montage->SlotAnimTracks[SlotIndex].SlotName = NewName;
	return _AnimHandler::FinishMontageAndSkeleton(Montage, Params, _AnimHandler::MontageSlotToJson(Montage, SlotIndex, bSkeletonModified), bSkeletonModified);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageAddSegment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const int32 SlotIndex = _AnimHandler::FindSlotIndex(Montage, SlotName);
	if (SlotName.IsEmpty() || SlotIndex == INDEX_NONE)
	{
		TArray<FString> SlotNames;
		_AnimHandler::CollectSlotNames(Montage, SlotNames);
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Slot '%s' was not found"), *SlotName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("slot"),
				SlotName,
				FUnrealMCPUtils::SuggestNameMatches(SlotNames, SlotName, 5)));
	}

	const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	if (AnimationPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation is required"));
	}
	UAnimSequenceBase* Animation = _AnimHandler::LoadComposableAnimation(AnimationPath, Montage->GetSkeleton(), Code, Error);
	if (!Animation)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[SlotIndex];
	if (!Slot.AnimTrack.IsValidToAdd(Animation))
	{
		return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added to slot '%s'"), *AnimationPath, *SlotName));
	}
	if (_AnimHandler::ReferencesOwner(Montage, Animation))
	{
		return FUnrealMCPResult::Error(TEXT("RecursiveReference"), TEXT("The animation references this asset"));
	}

	const bool bStart = Params->HasField(TEXT("start_pos"));
	const bool bAnimStart = Params->HasField(TEXT("anim_start"));
	const bool bAnimEnd = Params->HasField(TEXT("anim_end"));
	const bool bRate = Params->HasField(TEXT("play_rate"));
	const bool bLoop = Params->HasField(TEXT("loop_count"));
	const float AnimStart = bAnimStart ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_start"), 0.0)) : 0.f;
	const float AnimEnd = bAnimEnd ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_end"), Animation->GetPlayLength())) : Animation->GetPlayLength();
	if (!_AnimHandler::ValidateSegmentRange(Animation, AnimStart, AnimEnd, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const float StartPos = bStart ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("start_pos"), 0.0)) : Slot.AnimTrack.GetLength();
	if (StartPos < -KINDA_SMALL_NUMBER)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start_pos must be >= 0"));
	}
	const float PlayRate = bRate ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("play_rate"), 1.0)) : 1.f;
	if (!_AnimHandler::ValidatePlayRate(PlayRate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const int32 LoopCount = bLoop ? FUnrealMCPUtils::GetIntParam(Params, TEXT("loop_count"), 1) : 1;
	if (!_AnimHandler::ValidateLoopCount(LoopCount, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FAnimSegment NewSegment;
	NewSegment.AnimReference = Animation;
	NewSegment.AnimStartTime = AnimStart;
	NewSegment.AnimEndTime = AnimEnd;
	NewSegment.AnimPlayRate = PlayRate;
	NewSegment.LoopingCount = LoopCount;
	NewSegment.StartPos = StartPos;
	Slot.AnimTrack.AnimSegments.Add(NewSegment);
	_AnimHandler::RefreshMontageStructure(Montage);

	const int32 Index = Slot.AnimTrack.AnimSegments.Num() - 1;
	TSharedPtr<FJsonObject> Payload = _AnimHandler::SegmentToJson(Slot.AnimTrack.AnimSegments[Index], Index, SlotName);
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageRemoveSegment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const int32 SlotIndex = _AnimHandler::FindSlotIndex(Montage, SlotName);
	if (SlotName.IsEmpty() || SlotIndex == INDEX_NONE)
	{
		TArray<FString> SlotNames;
		_AnimHandler::CollectSlotNames(Montage, SlotNames);
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Slot '%s' was not found"), *SlotName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("slot"),
				SlotName,
				FUnrealMCPUtils::SuggestNameMatches(SlotNames, SlotName, 5)));
	}
	if (!Params->HasField(TEXT("index")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index is required"));
	}
	int32 Index = INDEX_NONE;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[SlotIndex];
	if (!Slot.AnimTrack.AnimSegments.IsValidIndex(Index))
	{
		return _AnimHandler::SegmentNotFoundError(Index, Slot.AnimTrack.AnimSegments.Num(), SlotName);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Slot.AnimTrack.AnimSegments.RemoveAt(Index);
	_AnimHandler::RefreshMontageStructure(Montage);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	Payload->SetStringField(TEXT("slot"), SlotName);
	Payload->SetNumberField(TEXT("index"), Index);
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageRemoveSection(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	const int32 Index = Montage->GetSectionIndex(*Name);
	if (Index == INDEX_NONE)
	{
		TArray<FString> SectionNames;
		_AnimHandler::CollectSectionNames(Montage, SectionNames);
		return FUnrealMCPResult::Error(
			TEXT("SectionNotFound"),
			FString::Printf(TEXT("Section '%s' was not found"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("section"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(SectionNames, Name, 5)));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FName RemovedName = Montage->CompositeSections[Index].SectionName;
	Montage->CompositeSections.RemoveAt(Index);
	for (FCompositeSection& Section : Montage->CompositeSections)
	{
		if (Section.NextSectionName == RemovedName)
		{
			Section.NextSectionName = NAME_None;
		}
	}
	struct FSectionTimeSort
	{
		FORCEINLINE bool operator()(const FCompositeSection& A, const FCompositeSection& B) const
		{
			return A.GetTime() < B.GetTime();
		}
	};
	Montage->CompositeSections.Sort(FSectionTimeSort());
	UAnimMontageFactory::EnsureStartingSection(Montage);
	Montage->RefreshCacheData();

	TArray<TSharedPtr<FJsonValue>> Sections;
	for (int32 SectionIndex = 0; SectionIndex < Montage->CompositeSections.Num(); ++SectionIndex)
	{
		Sections.Add(MakeShared<FJsonValueObject>(_AnimHandler::SectionToJson(Montage, SectionIndex)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetArrayField(TEXT("sections"), Sections);
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bRate = Params->HasField(TEXT("rate_scale"));
	const bool bAuto = Params->HasField(TEXT("auto_blend_out"));
	const bool bSync = Params->HasField(TEXT("sync_group"));
	const bool bPreview = Params->HasField(TEXT("preview_base_pose"));
	if (!bRate && !bAuto && !bSync && !bPreview)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale, auto_blend_out, sync_group, or preview_base_pose is required"));
	}

	const float RateScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("rate_scale"), Montage->RateScale));
	if (bRate && (!FMath::IsFinite(RateScale) || FMath::IsNearlyZero(RateScale)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale must be a non-zero finite number"));
	}

	UAnimSequence* PreviewPose = Montage->PreviewBasePose;
	if (bPreview)
	{
		const FString PreviewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("preview_base_pose"));
		if (PreviewPath.IsEmpty())
		{
			PreviewPose = nullptr;
		}
		else
		{
			PreviewPose = _AnimHandler::LoadCompatibleSequence(PreviewPath, Montage->GetSkeleton(), Code, Error);
			if (!PreviewPose)
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bRate)
	{
		Montage->RateScale = RateScale;
	}
	if (bAuto)
	{
		Montage->bEnableAutoBlendOut = FUnrealMCPUtils::GetBoolParam(Params, TEXT("auto_blend_out"), Montage->bEnableAutoBlendOut);
	}
	if (bSync)
	{
		const FString SyncGroup = FUnrealMCPUtils::GetStringParam(Params, TEXT("sync_group"));
		Montage->SyncGroup = SyncGroup.IsEmpty() ? NAME_None : FName(*SyncGroup);
	}
	if (bPreview)
	{
		Montage->PreviewBasePose = PreviewPose;
	}
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, _AnimHandler::MontageToJson(Montage));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::CompositeToJson(Composite));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeListSegments(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Composite->GetPathName());
	Payload->SetArrayField(TEXT("segments"), _AnimHandler::CompositeSegmentsToJson(Composite));
	Payload->SetNumberField(TEXT("count"), Composite->AnimationTrack.AnimSegments.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("segments"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeAddSegment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	if (AnimationPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation is required"));
	}
	UAnimSequenceBase* Animation = _AnimHandler::LoadComposableAnimation(AnimationPath, Composite->GetSkeleton(), Code, Error);
	if (!Animation)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Composite->AnimationTrack.IsValidToAdd(Animation))
	{
		return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added"), *AnimationPath));
	}
	if (_AnimHandler::ReferencesOwner(Composite, Animation))
	{
		return FUnrealMCPResult::Error(TEXT("RecursiveReference"), TEXT("The animation references this asset"));
	}

	const bool bStart = Params->HasField(TEXT("start_pos"));
	const bool bAnimStart = Params->HasField(TEXT("anim_start"));
	const bool bAnimEnd = Params->HasField(TEXT("anim_end"));
	const bool bRate = Params->HasField(TEXT("play_rate"));
	const bool bLoop = Params->HasField(TEXT("loop_count"));
	const float StartPos = bStart
		? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("start_pos"), 0.0))
		: Composite->AnimationTrack.GetLength();
	FAnimSegment NewSegment;
	if (!_AnimHandler::MakeSegment(
		Animation,
		StartPos,
		bAnimStart,
		static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_start"), 0.0)),
		bAnimEnd,
		static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_end"), 0.0)),
		bRate,
		static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("play_rate"), 1.0)),
		bLoop,
		FUnrealMCPUtils::GetIntParam(Params, TEXT("loop_count"), 1),
		NewSegment,
		Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Composite, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Composite->AnimationTrack.AnimSegments.Add(NewSegment);
	const int32 PackedIndex = _AnimHandler::RefreshComposite(Composite, Composite->AnimationTrack.AnimSegments.Num() - 1);
	TSharedPtr<FJsonObject> Payload = _AnimHandler::CompositeSegmentToJson(Composite->AnimationTrack.AnimSegments[PackedIndex], PackedIndex);
	Payload->SetStringField(TEXT("path"), Composite->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Composite, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeSetSegment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params->HasField(TEXT("index")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index is required"));
	}
	int32 Index = INDEX_NONE;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	if (!Composite->AnimationTrack.AnimSegments.IsValidIndex(Index))
	{
		return _AnimHandler::SegmentNotFoundError(Index, Composite->AnimationTrack.AnimSegments.Num());
	}

	const bool bAnimation = Params->HasField(TEXT("animation"));
	const bool bStart = Params->HasField(TEXT("start_pos"));
	const bool bAnimStart = Params->HasField(TEXT("anim_start"));
	const bool bAnimEnd = Params->HasField(TEXT("anim_end"));
	const bool bRate = Params->HasField(TEXT("play_rate"));
	const bool bLoop = Params->HasField(TEXT("loop_count"));
	if (!bAnimation && !bStart && !bAnimStart && !bAnimEnd && !bRate && !bLoop)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation, start_pos, anim_start, anim_end, play_rate, or loop_count is required"));
	}

	FAnimSegment& Segment = Composite->AnimationTrack.AnimSegments[Index];
	UAnimSequenceBase* NewAnimation = nullptr;
	if (bAnimation)
	{
		const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
		NewAnimation = _AnimHandler::LoadComposableAnimation(AnimationPath, Composite->GetSkeleton(), Code, Error);
		if (!NewAnimation)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		FAnimTrack Trial = Composite->AnimationTrack;
		Trial.AnimSegments[Index].AnimReference = NewAnimation;
		if (!Trial.IsValidToAdd(NewAnimation))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added"), *AnimationPath));
		}
		if (_AnimHandler::ReferencesOwner(Composite, NewAnimation))
		{
			return FUnrealMCPResult::Error(TEXT("RecursiveReference"), TEXT("The animation references this asset"));
		}
	}

	UAnimSequenceBase* Source = bAnimation ? NewAnimation : Segment.AnimReference;
	const float AnimStart = bAnimStart ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_start"), Segment.AnimStartTime)) : Segment.AnimStartTime;
	const float AnimEnd = bAnimEnd ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("anim_end"), Segment.AnimEndTime)) : Segment.AnimEndTime;
	if (bAnimStart || bAnimEnd || bAnimation)
	{
		if (!_AnimHandler::ValidateSegmentRange(Source, AnimStart, AnimEnd, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	const float StartPos = bStart ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("start_pos"), Segment.StartPos)) : Segment.StartPos;
	if (bStart && StartPos < -KINDA_SMALL_NUMBER)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start_pos must be >= 0"));
	}
	const float PlayRate = bRate ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("play_rate"), Segment.AnimPlayRate)) : Segment.AnimPlayRate;
	if (bRate && !_AnimHandler::ValidatePlayRate(PlayRate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const int32 LoopCount = bLoop ? FUnrealMCPUtils::GetIntParam(Params, TEXT("loop_count"), Segment.LoopingCount) : Segment.LoopingCount;
	if (bLoop && !_AnimHandler::ValidateLoopCount(LoopCount, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Composite, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bAnimation)
	{
		Segment.AnimReference = NewAnimation;
	}
	if (bStart)
	{
		Segment.StartPos = StartPos;
	}
	if (bAnimStart || bAnimation)
	{
		Segment.AnimStartTime = AnimStart;
	}
	if (bAnimEnd || bAnimation)
	{
		Segment.AnimEndTime = AnimEnd;
	}
	if (bRate)
	{
		Segment.AnimPlayRate = PlayRate;
	}
	if (bLoop)
	{
		Segment.LoopingCount = LoopCount;
	}

	const int32 PackedIndex = _AnimHandler::RefreshComposite(Composite, Index);
	TSharedPtr<FJsonObject> Payload = _AnimHandler::CompositeSegmentToJson(Composite->AnimationTrack.AnimSegments[PackedIndex], PackedIndex);
	Payload->SetStringField(TEXT("path"), Composite->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Composite, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeRemoveSegment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params->HasField(TEXT("index")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index is required"));
	}
	int32 Index = INDEX_NONE;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	if (!Composite->AnimationTrack.AnimSegments.IsValidIndex(Index))
	{
		return _AnimHandler::SegmentNotFoundError(Index, Composite->AnimationTrack.AnimSegments.Num());
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Composite, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Composite->AnimationTrack.AnimSegments.RemoveAt(Index);
	_AnimHandler::RefreshComposite(Composite, INDEX_NONE);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Composite->GetPathName());
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetNumberField(TEXT("length"), Composite->GetPlayLength());
	Payload->SetArrayField(TEXT("segments"), _AnimHandler::CompositeSegmentsToJson(Composite));
	return FUnrealMCPUtils::FinishAssetWrite(Composite, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimComposite* Composite = FUnrealMCPUtils::LoadExactAsset<UAnimComposite>(Params, TEXT("NotAnimComposite"), Code, Error);
	if (!Composite)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bRate = Params->HasField(TEXT("rate_scale"));
	const bool bPreview = Params->HasField(TEXT("preview_base_pose"));
	if (!bRate && !bPreview)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale or preview_base_pose is required"));
	}

	const float RateScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("rate_scale"), Composite->RateScale));
	if (bRate && (!FMath::IsFinite(RateScale) || FMath::IsNearlyZero(RateScale)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale must be a non-zero finite number"));
	}

	UAnimSequence* PreviewPose = Composite->PreviewBasePose;
	if (bPreview)
	{
		const FString PreviewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("preview_base_pose"));
		if (PreviewPath.IsEmpty())
		{
			PreviewPose = nullptr;
		}
		else
		{
			PreviewPose = _AnimHandler::LoadCompatibleSequence(PreviewPath, Composite->GetSkeleton(), Code, Error);
			if (!PreviewPose)
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Composite, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bRate)
	{
		Composite->RateScale = RateScale;
	}
	if (bPreview)
	{
		Composite->PreviewBasePose = PreviewPose;
	}
	return FUnrealMCPUtils::FinishAssetWrite(Composite, Params, _AnimHandler::CompositeToJson(Composite));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleCompositeCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString SkeletonPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("skeleton"));
	const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	const FString PreviewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("preview_mesh"));
	if (SkeletonPath.IsEmpty() && AnimationPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("skeleton or animation is required"));
	}

	FString Code;
	FString Error;
	USkeleton* RequestedSkeleton = nullptr;
	if (!SkeletonPath.IsEmpty())
	{
		UObject* SkeletonObject = FUnrealMCPUtils::LoadAsset(SkeletonPath, Error);
		RequestedSkeleton = Cast<USkeleton>(SkeletonObject);
		if (!SkeletonObject)
		{
			return _AnimHandler::AssetNotFoundResult(TEXT("SkeletonNotFound"), SkeletonPath, Error);
		}
		if (!RequestedSkeleton)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeleton"), FString::Printf(TEXT("Asset '%s' is not a Skeleton"), *SkeletonPath));
		}
	}

	UAnimSequenceBase* Animation = nullptr;
	if (!AnimationPath.IsEmpty())
	{
		Animation = _AnimHandler::LoadComposableAnimation(AnimationPath, nullptr, Code, Error);
		if (!Animation)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	USkeleton* CompositeSkeleton = Animation ? Animation->GetSkeleton() : RequestedSkeleton;
	if (Animation && RequestedSkeleton && (!CompositeSkeleton || !CompositeSkeleton->IsCompatible(RequestedSkeleton)))
	{
		return FUnrealMCPResult::Error(TEXT("SkeletonMismatch"), TEXT("Animation skeleton is not compatible with the requested skeleton"));
	}
	if (!CompositeSkeleton)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation has no skeleton"));
	}
	if (Animation)
	{
		FAnimTrack EmptyTrack;
		if (!EmptyTrack.IsValidToAdd(Animation))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added"), *AnimationPath));
		}
	}

	USkeletalMesh* PreviewMesh = nullptr;
	if (!PreviewPath.IsEmpty())
	{
		UObject* MeshObject = FUnrealMCPUtils::LoadAsset(PreviewPath, Error);
		PreviewMesh = Cast<USkeletalMesh>(MeshObject);
		if (!MeshObject)
		{
			return _AnimHandler::AssetNotFoundResult(TEXT("MeshNotFound"), PreviewPath, Error);
		}
		if (!PreviewMesh)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), FString::Printf(TEXT("Asset '%s' is not a Skeletal Mesh"), *PreviewPath));
		}
		if (!CompositeSkeleton->IsCompatibleMesh(PreviewMesh))
		{
			return FUnrealMCPResult::Error(TEXT("MeshIncompatible"), TEXT("Preview mesh is not compatible with the target skeleton"));
		}
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UAnimSequence* SequenceSource = Cast<UAnimSequence>(Animation);
	UAnimCompositeFactory* Factory = NewObject<UAnimCompositeFactory>();
	Factory->bEditAfterNew = false;
	Factory->TargetSkeleton = CompositeSkeleton;
	Factory->SourceAnimation = SequenceSource;
	Factory->PreviewSkeletalMesh = PreviewMesh;
	UAnimComposite* Composite = Cast<UAnimComposite>(Factory->FactoryCreateNew(
		UAnimComposite::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone,
		nullptr,
		GWarn));
	if (!Composite)
	{
		Package->MarkPendingKill();
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("AnimComposite factory failed"));
	}

	if (Animation && !SequenceSource)
	{
		FAnimSegment NewSegment;
		NewSegment.AnimReference = Animation;
		NewSegment.AnimStartTime = 0.f;
		NewSegment.AnimEndTime = Animation->GetPlayLength();
		NewSegment.AnimPlayRate = 1.f;
		NewSegment.LoopingCount = 1;
		NewSegment.StartPos = 0.f;
		Composite->AnimationTrack.AnimSegments.Add(NewSegment);
	}
	if (Animation)
	{
		_AnimHandler::RefreshComposite(Composite, INDEX_NONE);
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Composite);
	return FUnrealMCPUtils::FinishAssetWrite(Composite, Params, _AnimHandler::CompositeToJson(Composite), true);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleBlendSpaceGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBlendSpaceBase* BlendSpace = FUnrealMCPUtils::LoadExactAsset<UBlendSpaceBase>(Params, TEXT("NotBlendSpace"), Code, Error);
	if (!BlendSpace)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::BlendSpaceToJson(BlendSpace));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleBlendSpaceSetSamples(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBlendSpaceBase* BlendSpace = FUnrealMCPUtils::LoadExactAsset<UBlendSpaceBase>(Params, TEXT("NotBlendSpace"), Code, Error);
	if (!BlendSpace)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	USkeleton* Skeleton = BlendSpace->GetSkeleton();
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(TEXT("NoSkeleton"), TEXT("BlendSpace has no Skeleton"));
	}

	const int32 AxisCount = _AnimHandler::BlendAxisCount(BlendSpace);
	struct FAxisUpdate
	{
		bool bPresent = false;
		FString Name;
		float Min = 0.f;
		float Max = 0.f;
		int32 GridNum = 4;
		bool bName = false;
		bool bMin = false;
		bool bMax = false;
		bool bGrid = false;
	};
	TArray<FAxisUpdate> AxisUpdates;
	AxisUpdates.SetNum(AxisCount);
	if (Params->HasField(TEXT("axes")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Axes = nullptr;
		if (!Params->TryGetArrayField(TEXT("axes"), Axes) || !Axes || Axes->Num() != AxisCount)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("axes must contain %d objects"), AxisCount));
		}
		for (int32 Index = 0; Index < AxisCount; ++Index)
		{
			const TSharedPtr<FJsonObject> AxisJson = (*Axes)[Index].IsValid() ? (*Axes)[Index]->AsObject() : nullptr;
			if (!AxisJson.IsValid())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("axes must contain objects"));
			}
			FBlendParameter* Current = _AnimHandler::GetBlendAxis(BlendSpace, Index);
			if (!Current)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Blend parameters are unavailable"));
			}
			FAxisUpdate& Update = AxisUpdates[Index];
			Update.bPresent = true;
			Update.Name = Current->DisplayName;
			Update.Min = Current->Min;
			Update.Max = Current->Max;
			Update.GridNum = Current->GridNum;
			if (AxisJson->HasField(TEXT("name")))
			{
				Update.bName = true;
				Update.Name = FUnrealMCPUtils::GetStringParam(AxisJson, TEXT("name"));
			}
			if (AxisJson->HasField(TEXT("min")))
			{
				Update.bMin = true;
				Update.Min = static_cast<float>(FUnrealMCPUtils::GetNumberParam(AxisJson, TEXT("min"), Update.Min));
			}
			if (AxisJson->HasField(TEXT("max")))
			{
				Update.bMax = true;
				Update.Max = static_cast<float>(FUnrealMCPUtils::GetNumberParam(AxisJson, TEXT("max"), Update.Max));
			}
			if (AxisJson->HasField(TEXT("grid_num")))
			{
				Update.bGrid = true;
				Update.GridNum = FUnrealMCPUtils::GetIntParam(AxisJson, TEXT("grid_num"), Update.GridNum);
			}
			if (Update.GridNum < 1 || Update.Min >= Update.Max)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Axis %d needs min < max and grid_num >= 1"), Index));
			}
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* SampleValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("samples"), SampleValues) || !SampleValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("samples must be an array"));
	}

	struct FSampleUpdate
	{
		UAnimSequence* Animation = nullptr;
		FVector Value = FVector::ZeroVector;
		float RateScale = 1.f;
		bool bRate = false;
	};
	TArray<FSampleUpdate> Samples;
	const bool bAimOffset = BlendSpace->IsA<UAimOffsetBlendSpace>() || BlendSpace->IsA<UAimOffsetBlendSpace1D>();
	EAdditiveAnimationType AdditiveType = AAT_None;
	bool bHaveAdditiveType = false;

	auto AxisMin = [&](int32 AxisIndex, float Current) -> float
	{
		return AxisUpdates.IsValidIndex(AxisIndex) && AxisUpdates[AxisIndex].bPresent ? AxisUpdates[AxisIndex].Min : Current;
	};
	auto AxisMax = [&](int32 AxisIndex, float Current) -> float
	{
		return AxisUpdates.IsValidIndex(AxisIndex) && AxisUpdates[AxisIndex].bPresent ? AxisUpdates[AxisIndex].Max : Current;
	};
	const FBlendParameter* AxisX = _AnimHandler::GetBlendAxis(BlendSpace, 0);
	const FBlendParameter* AxisY = _AnimHandler::GetBlendAxis(BlendSpace, 1);
	if (!AxisX || !AxisY)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Blend parameters are unavailable"));
	}

	for (const TSharedPtr<FJsonValue>& SampleValue : *SampleValues)
	{
		const TSharedPtr<FJsonObject> SampleJson = SampleValue.IsValid() ? SampleValue->AsObject() : nullptr;
		if (!SampleJson.IsValid() || !SampleJson->HasField(TEXT("x")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each sample requires animation and x"));
		}
		if (AxisCount > 1 && !SampleJson->HasField(TEXT("y")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each 2D sample requires y"));
		}

		const FString AnimationPath = FUnrealMCPUtils::GetStringParam(SampleJson, TEXT("animation"));
		FString LoadError;
		UAnimSequence* Animation = FUnrealMCPUtils::LoadAssetOfClass<UAnimSequence>(AnimationPath, LoadError);
		if (!Animation)
		{
			return FUnrealMCPResult::Error(TEXT("AnimSequenceNotFound"), LoadError);
		}
		if (!Animation->GetSkeleton() || !Animation->GetSkeleton()->IsCompatible(Skeleton))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleSkeleton"), FString::Printf(TEXT("Animation '%s' is not compatible with this Skeleton"), *AnimationPath));
		}
		if (!bHaveAdditiveType)
		{
			AdditiveType = Animation->AdditiveAnimType;
			bHaveAdditiveType = true;
		}
		else if (Animation->AdditiveAnimType != AdditiveType)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("samples must use the same additive type"));
		}

		FSampleUpdate Sample;
		Sample.Animation = Animation;
		Sample.Value.X = static_cast<float>(FUnrealMCPUtils::GetNumberParam(SampleJson, TEXT("x"), 0.0));
		Sample.Value.Y = SampleJson->HasField(TEXT("y"))
			? static_cast<float>(FUnrealMCPUtils::GetNumberParam(SampleJson, TEXT("y"), 0.0))
			: (AxisMin(1, AxisY->Min) + AxisMax(1, AxisY->Max)) * 0.5f;
		Sample.Value.Z = static_cast<float>(FUnrealMCPUtils::GetNumberParam(SampleJson, TEXT("z"), 0.0));
		if (SampleJson->HasField(TEXT("rate_scale")))
		{
			Sample.bRate = true;
			Sample.RateScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(SampleJson, TEXT("rate_scale"), 1.0));
			if (Sample.RateScale < 0.01f || Sample.RateScale > 64.f)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale must be between 0.01 and 64"));
			}
		}
		const float MinX = AxisMin(0, AxisX->Min);
		const float MaxX = AxisMax(0, AxisX->Max);
		const float MinY = AxisMin(1, AxisY->Min);
		const float MaxY = AxisMax(1, AxisY->Max);
		if (Sample.Value.X < MinX || Sample.Value.X > MaxX || Sample.Value.Y < MinY || Sample.Value.Y > MaxY)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidSample"), FString::Printf(TEXT("Sample (%.3f, %.3f) is outside the blend axes"), Sample.Value.X, Sample.Value.Y));
		}
		for (const FSampleUpdate& Existing : Samples)
		{
			const bool bSameX = FMath::IsNearlyEqual(Existing.Value.X, Sample.Value.X);
			const bool bSameY = AxisCount == 1 || FMath::IsNearlyEqual(Existing.Value.Y, Sample.Value.Y);
			if (bSameX && bSameY)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidSample"), TEXT("Sample positions must be unique"));
			}
		}
		Samples.Add(Sample);
	}
	if (bAimOffset && bHaveAdditiveType && AdditiveType == AAT_None)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Aim Offset samples must be additive animations"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(BlendSpace, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	while (BlendSpace->GetNumberOfBlendSamples() > 0)
	{
		if (!BlendSpace->DeleteSample(BlendSpace->GetNumberOfBlendSamples() - 1))
		{
			return FUnrealMCPResult::Error(TEXT("SampleFailed"), TEXT("Failed to clear existing samples"));
		}
	}
	for (int32 Index = 0; Index < AxisUpdates.Num(); ++Index)
	{
		if (!AxisUpdates[Index].bPresent)
		{
			continue;
		}
		FBlendParameter* Axis = _AnimHandler::GetBlendAxis(BlendSpace, Index);
		if (!Axis)
		{
			return FUnrealMCPResult::Error(TEXT("SampleFailed"), TEXT("Blend parameters are unavailable"));
		}
		Axis->DisplayName = AxisUpdates[Index].Name;
		Axis->Min = AxisUpdates[Index].Min;
		Axis->Max = AxisUpdates[Index].Max;
		Axis->GridNum = AxisUpdates[Index].GridNum;
	}
	for (int32 Index = 0; Index < Samples.Num(); ++Index)
	{
		if (!BlendSpace->AddSample(Samples[Index].Animation, Samples[Index].Value))
		{
			return FUnrealMCPResult::Error(TEXT("SampleFailed"), FString::Printf(TEXT("Failed to add sample %d"), Index));
		}
		if (Samples[Index].bRate && !_AnimHandler::SetSampleRate(BlendSpace, Index, Samples[Index].RateScale))
		{
			return FUnrealMCPResult::Error(TEXT("SampleFailed"), FString::Printf(TEXT("Failed to set rate_scale on sample %d"), Index));
		}
	}
	BlendSpace->ValidateSampleData();
	BlendSpace->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(BlendSpace, Params, _AnimHandler::BlendSpaceToJson(BlendSpace));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonGetRefPose(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	FString Error;
	UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}

	USkeleton* Skeleton = Cast<USkeleton>(Asset);
	if (!Skeleton)
	{
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset))
		{
			Skeleton = Mesh->GetSkeleton();
		}
	}
	if (!Skeleton)
	{
		if (UAnimSequence* Sequence = Cast<UAnimSequence>(Asset))
		{
			Skeleton = Sequence->GetSkeleton();
		}
	}
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(TEXT("NotSkeleton"), TEXT("Asset has no Skeleton"));
	}

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 Total = RefPose.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	TArray<TSharedPtr<FJsonValue>> Bones;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FTransform& Transform = RefPose[Index];
		const int32 ParentIndex = RefSkeleton.GetParentIndex(Index);
		TSharedPtr<FJsonObject> BoneJson = MakeShared<FJsonObject>();
		BoneJson->SetNumberField(TEXT("index"), Index);
		BoneJson->SetStringField(TEXT("name"), RefSkeleton.GetBoneName(Index).ToString());
		BoneJson->SetNumberField(TEXT("parent_index"), ParentIndex);
		BoneJson->SetStringField(TEXT("parent"), ParentIndex >= 0 ? RefSkeleton.GetBoneName(ParentIndex).ToString() : FString());
		BoneJson->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Transform.GetLocation()));
		BoneJson->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Transform.Rotator()));
		BoneJson->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(Transform.GetScale3D()));
		Bones.Add(MakeShareable(new FJsonValueObject(BoneJson)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("skeleton"), Skeleton->GetPathName());
	Payload->SetNumberField(TEXT("bone_count"), Total);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Bones.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Bones.Num() < Total);
	Payload->SetArrayField(TEXT("bones"), Bones);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceCapture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 MaxEdge = 1024;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	USkeletalMesh* Mesh = nullptr;
	const FString MeshPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("mesh"));
	if (!MeshPath.IsEmpty())
	{
		Mesh = FUnrealMCPUtils::LoadAssetOfClass<USkeletalMesh>(MeshPath, Error);
		if (!Mesh)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), Error);
		}
	}
	else if (USkeleton* Skeleton = Sequence->GetSkeleton())
	{
		Mesh = Skeleton->GetPreviewMesh(true);
	}
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(TEXT("PreviewMeshNotSet"), TEXT("Pass mesh, or set a preview mesh on the skeleton"));
	}

	double Time = 0.0;
	FUnrealMCPResult TimeError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("time"), 0.0, 0.0, Sequence->GetPlayLength(), Time, TimeError))
	{
		return TimeError;
	}
	const float Yaw = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("yaw"), 225.0));
	const float Pitch = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("pitch"), -20.0));
	const float DistanceScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("distance_scale"), 1.15));

	FUnrealMCPResult Result = FUnrealMCPUtils::CaptureSkeletalPreview(Mesh, Sequence, Time, Yaw, Pitch, DistanceScale, MaxEdge);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Result.Payload->SetStringField(TEXT("mesh"), Mesh->GetPathName());
	}
	return Result;
}
