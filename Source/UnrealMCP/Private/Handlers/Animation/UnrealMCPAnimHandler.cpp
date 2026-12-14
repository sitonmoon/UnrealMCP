#include "Handlers/Animation/UnrealMCPAnimHandler.h"
#include "Handlers/Animation/UnrealMCPAnimHandlerShared.h"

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
	FUnrealMCPResult SegmentNotFoundError(int32 Index, int32 Count, const FString& SlotName){
		TArray<FString> Candidates;
		for (int32 Candidate = 0; Candidate < Count && Candidates.Num() < 5; ++Candidate)
		{
			Candidates.Add(FString::FromInt(Candidate));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(TEXT("segment"), FString::FromInt(Index), Candidates);
		Details->SetNumberField(TEXT("requested_index"), Index);
		Details->SetNumberField(TEXT("segment_count"), Count);
		if (!SlotName.IsEmpty())
		{
			Details->SetStringField(TEXT("slot"), SlotName);
		}
		const FString Message = SlotName.IsEmpty()
			? FString::Printf(TEXT("Segment %d was not found (%d segments)"), Index, Count)
			: FString::Printf(TEXT("Segment %d was not found on slot '%s' (%d segments)"), Index, *SlotName, Count);
		return FUnrealMCPResult::Error(TEXT("SegmentNotFound"), Message, Details);
	}

	bool ReadNumberArray(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, TArray<float>& OutValues, FString& OutError){
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Params->TryGetArrayField(Key, Array) || !Array)
		{
			OutError = FString::Printf(TEXT("%s must be an array of numbers"), Key);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Array)
		{
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				OutError = FString::Printf(TEXT("%s must be an array of numbers"), Key);
				return false;
			}
			OutValues.Add(static_cast<float>(Value->AsNumber()));
		}
		return true;
	}

	FString RetargetModeToString(EBoneTranslationRetargetingMode::Type Mode){
		switch (Mode)
		{
		case EBoneTranslationRetargetingMode::Skeleton:
			return TEXT("skeleton");
		case EBoneTranslationRetargetingMode::AnimationScaled:
			return TEXT("animation_scaled");
		case EBoneTranslationRetargetingMode::AnimationRelative:
			return TEXT("animation_relative");
		case EBoneTranslationRetargetingMode::OrientAndScale:
			return TEXT("orient_and_scale");
		case EBoneTranslationRetargetingMode::Animation:
		default:
			return TEXT("animation");
		}
	}

	bool ParseRetargetMode(const FString& Text, EBoneTranslationRetargetingMode::Type& OutMode, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("animation"))
		{
			OutMode = EBoneTranslationRetargetingMode::Animation;
		}
		else if (Key == TEXT("skeleton"))
		{
			OutMode = EBoneTranslationRetargetingMode::Skeleton;
		}
		else if (Key == TEXT("animation_scaled"))
		{
			OutMode = EBoneTranslationRetargetingMode::AnimationScaled;
		}
		else if (Key == TEXT("animation_relative"))
		{
			OutMode = EBoneTranslationRetargetingMode::AnimationRelative;
		}
		else if (Key == TEXT("orient_and_scale"))
		{
			OutMode = EBoneTranslationRetargetingMode::OrientAndScale;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown retarget mode '%s'"), *Text);
			return false;
		}
		return true;
	}

	FString AdditiveTypeToString(EAdditiveAnimationType Type){
		switch (Type)
		{
		case AAT_LocalSpaceBase:
			return TEXT("local_space");
		case AAT_RotationOffsetMeshSpace:
			return TEXT("mesh_space");
		case AAT_None:
		default:
			return TEXT("none");
		}
	}

	FString RootLockToString(ERootMotionRootLock::Type Lock){
		switch (Lock)
		{
		case ERootMotionRootLock::AnimFirstFrame:
			return TEXT("anim_first_frame");
		case ERootMotionRootLock::Zero:
			return TEXT("zero");
		case ERootMotionRootLock::RefPose:
		default:
			return TEXT("ref_pose");
		}
	}

	bool ParseRootLock(const FString& Text, ERootMotionRootLock::Type& OutLock, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("ref_pose"))
		{
			OutLock = ERootMotionRootLock::RefPose;
		}
		else if (Key == TEXT("anim_first_frame"))
		{
			OutLock = ERootMotionRootLock::AnimFirstFrame;
		}
		else if (Key == TEXT("zero"))
		{
			OutLock = ERootMotionRootLock::Zero;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown root_motion_lock '%s'"), *Text);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> SocketToJson(const USkeletalMeshSocket* Socket){
		TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::NamedTransformToJson(
			Socket->SocketName.ToString(),
			Socket->RelativeLocation,
			Socket->RelativeRotation,
			Socket->RelativeScale);
		Json->SetStringField(TEXT("bone"), Socket->BoneName.ToString());
		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> SocketsToJson(const TArray<USkeletalMeshSocket*>& Sockets){
		TArray<TSharedPtr<FJsonValue>> Values;
		for (int32 Index = 0; Index < Sockets.Num(); ++Index)
		{
			const USkeletalMeshSocket* Socket = Sockets[Index];
			if (!Socket)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Json = SocketToJson(Socket);
			Json->SetNumberField(TEXT("index"), Index);
			Values.Add(MakeShared<FJsonValueObject>(Json));
		}
		return Values;
	}

	int32 FindBoneIndex(const USkeleton* Skeleton, const FString& BoneName){
		if (!Skeleton || BoneName.IsEmpty())
		{
			return INDEX_NONE;
		}
		return Skeleton->GetReferenceSkeleton().FindBoneIndex(*BoneName);
	}

	FString BoneSuggestion(const USkeleton* Skeleton, const FString& BoneName){
		return FUnrealMCPUtils::SuggestBoneNames(Skeleton, BoneName);
	}

	FAnimCompatibleScan CountCompatibleAnimations(
		const USkeleton* Skeleton,
		const TArray<FString>& Paths,
		int32 MaxAssets,
		double MaxSeconds){
		FAnimCompatibleScan Result;
		if (!Skeleton)
		{
			return Result;
		}
		const double Started = FPlatformTime::Seconds();

		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		TArray<FName> Referencers;
		AssetRegistryModule.Get().GetReferencers(Skeleton->GetOutermost()->GetFName(), Referencers);

		TSet<FName> AnimationClasses;
		AnimationClasses.Add(FName(TEXT("AnimSequence")));
		AnimationClasses.Add(FName(TEXT("AnimMontage")));
		AnimationClasses.Add(FName(TEXT("AnimComposite")));
		AnimationClasses.Add(FName(TEXT("BlendSpace")));
		AnimationClasses.Add(FName(TEXT("BlendSpace1D")));
		AnimationClasses.Add(FName(TEXT("AimOffsetBlendSpace")));
		AnimationClasses.Add(FName(TEXT("AimOffsetBlendSpace1D")));

		FARFilter Filter;
		Filter.bRecursivePaths = true;
		for (const FString& Path : Paths)
		{
			if (!Path.IsEmpty())
			{
				Filter.PackagePaths.Add(FName(*Path));
			}
		}
		for (const FName& ClassName : AnimationClasses)
		{
			Filter.ClassNames.Add(ClassName);
		}
		TArray<FAssetData> Assets;
		AssetRegistryModule.Get().GetAssets(Filter, Assets);
		const TSet<FName> ReferencerSet(Referencers);

		const int32 ScanCount = FMath::Min(Assets.Num(), FMath::Max(0, MaxAssets));
		if (MaxSeconds > 0.0)
		{
			for (int32 Index = 0; Index < ScanCount; ++Index)
			{
				if (FPlatformTime::Seconds() - Started > MaxSeconds)
				{
					Result.bTruncated = true;
					Result.StoppedReason = TEXT("time");
					break;
				}
				++Result.Scanned;
				if (ReferencerSet.Contains(Assets[Index].PackageName))
				{
					++Result.Count;
				}
			}
		}
		else if (ScanCount > 0)
		{
			Result.bTruncated = true;
			Result.StoppedReason = TEXT("time");
		}
		if (!Result.bTruncated && Assets.Num() > ScanCount)
		{
			Result.bTruncated = true;
			Result.StoppedReason = TEXT("count");
		}
		Result.ElapsedMs = static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0);
		return Result;
	}

	TArray<FString> SocketNames(const USkeleton* Skeleton){
		TArray<FString> Names;
		if (!Skeleton)
		{
			return Names;
		}
		for (const USkeletalMeshSocket* Socket : Skeleton->Sockets)
		{
			if (Socket)
			{
				Names.AddUnique(Socket->SocketName.ToString());
			}
		}
		return Names;
	}

	void CollectCurveNames(const USkeleton* Skeleton, TArray<FName>& OutNames){
		OutNames.Reset();
		if (!Skeleton)
		{
			return;
		}
		const FSmartNameMapping* Mapping = Skeleton->GetSmartNameContainer(USkeleton::AnimCurveMappingName);
		if (Mapping)
		{
			Mapping->FillNameArray(OutNames);
		}
	}

	int32 CountSlotNames(const USkeleton* Skeleton){
		int32 Count = 0;
		if (!Skeleton)
		{
			return Count;
		}
		for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
		{
			Count += Group.SlotNames.Num();
		}
		return Count;
	}

	int32 CountBlendProfiles(const USkeleton* Skeleton){
		int32 Count = 0;
		if (!Skeleton)
		{
			return Count;
		}
		for (const UBlendProfile* Profile : Skeleton->BlendProfiles)
		{
			if (Profile)
			{
				++Count;
			}
		}
		return Count;
	}

	const FVirtualBone* FindVirtualBone(const USkeleton* Skeleton, FName Name){
		if (!Skeleton || Name.IsNone())
		{
			return nullptr;
		}
		for (const FVirtualBone& Bone : Skeleton->GetVirtualBones())
		{
			if (Bone.VirtualBoneName == Name)
			{
				return &Bone;
			}
		}
		return nullptr;
	}

	bool VirtualBonePairExists(const USkeleton* Skeleton, FName Source, FName Target){
		if (!Skeleton)
		{
			return false;
		}
		for (const FVirtualBone& Bone : Skeleton->GetVirtualBones())
		{
			if (Bone.SourceBoneName == Source && Bone.TargetBoneName == Target)
			{
				return true;
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> VirtualBoneToJson(const FVirtualBone& Bone){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Bone.VirtualBoneName.ToString());
		Json->SetStringField(TEXT("source"), Bone.SourceBoneName.ToString());
		Json->SetStringField(TEXT("target"), Bone.TargetBoneName.ToString());
		return Json;
	}

	TSharedPtr<FJsonObject> SkeletonCurveToJson(const USkeleton* Skeleton, FName Name){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Name.ToString());
		bool bMaterial = false;
		bool bMorph = false;
		int32 MaxLod = 255;
		TArray<TSharedPtr<FJsonValue>> Bones;
		if (const FCurveMetaData* Meta = Skeleton->GetCurveMetaData(Name))
		{
			bMaterial = Meta->Type.bMaterial;
			bMorph = Meta->Type.bMorphtarget;
			MaxLod = static_cast<int32>(Meta->MaxLOD);
			for (const FBoneReference& Bone : Meta->LinkedBones)
			{
				Bones.Add(MakeShared<FJsonValueString>(Bone.BoneName.ToString()));
			}
		}
		Json->SetBoolField(TEXT("material"), bMaterial);
		Json->SetBoolField(TEXT("morph"), bMorph);
		Json->SetNumberField(TEXT("max_lod"), MaxLod);
		Json->SetArrayField(TEXT("bones"), Bones);
		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> NameArrayToJson(const TArray<FName>& Names){
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FName& Name : Names)
		{
			Values.Add(MakeShared<FJsonValueString>(Name.ToString()));
		}
		return Values;
	}

	TSharedPtr<FJsonObject> NamedListPayload(
		const USkeleton* Skeleton,
		const TCHAR* Field,
		const TArray<TSharedPtr<FJsonValue>>& Values,
		const TSharedPtr<FJsonObject>& Params){
		int32 Total = Values.Num();
		int32 Offset = 0;
		int32 Limit = 0;
		TArray<TSharedPtr<FJsonValue>> Page = Values;
		if (Params.IsValid())
		{
			Offset = FMath::Max(0, FUnrealMCPUtils::GetIntParam(Params, TEXT("offset"), 0));
			Limit = FMath::Clamp(FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), 0), 0, 2000);
			Page = FUnrealMCPUtils::PageJsonValues(Values, Offset, Limit, &Total);
			Offset = FMath::Min(Offset, Total);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
		Payload->SetArrayField(Field, Page);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), Offset);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Page.Num());
		Payload->SetBoolField(TEXT("truncated"), Offset + Page.Num() < Total);
		return Payload;
	}

	bool ReadSlotGroup(const TSharedPtr<FJsonObject>& Params, bool bRequired, FName& OutGroup, FString& OutError){
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, TEXT("group")).TrimStartAndEnd();
		if (Text.IsEmpty())
		{
			if (bRequired)
			{
				OutError = TEXT("group is required");
				return false;
			}
			OutGroup = FAnimSlotGroup::DefaultGroupName;
			return true;
		}
		OutGroup = FName(*Text);
		if (OutGroup.IsNone())
		{
			OutError = TEXT("group is required");
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> SlotPayload(const USkeleton* Skeleton, FName SlotName){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
		Payload->SetStringField(TEXT("slot"), SlotName.ToString());
		Payload->SetStringField(TEXT("group"), Skeleton->GetSlotGroupName(SlotName).ToString());
		return Payload;
	}

	TSharedPtr<FJsonObject> SkeletonToJson(
		USkeleton* Skeleton,
		bool bIncludeCompatibleAnimations,
		const FUnrealMCPJsonFieldSet* BoneFields,
		int32 Offset,
		int32 Limit,
		const TArray<FString>& CompatiblePaths,
		int32 MaxCompatibleAssets,
		double MaxCompatibleSeconds){
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const int32 Total = RefSkeleton.GetNum();
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 PageLimit = FMath::Clamp(Limit, 0, 2000);
		const int32 End = PageLimit > 0 ? FMath::Min(Total, Start + PageLimit) : Total;
		TSet<FName> VirtualNames;
		if (!BoneFields || BoneFields->Matches(TEXT("virtual")))
		{
			for (const FVirtualBone& Bone : Skeleton->GetVirtualBones())
			{
				VirtualNames.Add(Bone.VirtualBoneName);
			}
		}

		TArray<TSharedPtr<FJsonValue>> Bones;
		for (int32 Index = Start; Index < End; ++Index)
		{
			const FName BoneName = RefSkeleton.GetBoneName(Index);
			TSharedPtr<FJsonObject> Bone = MakeShared<FJsonObject>();
			if (!BoneFields || BoneFields->Matches(TEXT("index")))
			{
				Bone->SetNumberField(TEXT("index"), Index);
			}
			if (!BoneFields || BoneFields->Matches(TEXT("name")))
			{
				Bone->SetStringField(TEXT("name"), BoneName.ToString());
			}
			if (!BoneFields || BoneFields->Matches(TEXT("parent")))
			{
				const int32 ParentIndex = RefSkeleton.GetParentIndex(Index);
				Bone->SetStringField(TEXT("parent"), ParentIndex != INDEX_NONE ? RefSkeleton.GetBoneName(ParentIndex).ToString() : FString());
			}
			if (!BoneFields || BoneFields->Matches(TEXT("retarget_mode")))
			{
				Bone->SetStringField(TEXT("retarget_mode"), RetargetModeToString(Skeleton->GetBoneTranslationRetargetingMode(Index)));
			}
			if (!BoneFields || BoneFields->Matches(TEXT("virtual")))
			{
				Bone->SetBoolField(TEXT("virtual"), VirtualNames.Contains(BoneName));
			}
			Bones.Add(MakeShared<FJsonValueObject>(Bone));
		}

		TArray<FName> CurveNames;
		CollectCurveNames(Skeleton, CurveNames);

		const USkeleton* ConstSkeleton = Skeleton;
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
		Payload->SetStringField(TEXT("name"), Skeleton->GetName());
		Payload->SetNumberField(TEXT("bone_count"), Total);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), Start);
		Payload->SetNumberField(TEXT("limit"), PageLimit);
		Payload->SetNumberField(TEXT("count"), Bones.Num());
		Payload->SetBoolField(TEXT("truncated"), Start + Bones.Num() < Total);
		Payload->SetArrayField(TEXT("bones"), Bones);
		Payload->SetStringField(TEXT("preview_mesh"), FUnrealMCPUtils::AssetPathOrEmpty(ConstSkeleton->GetPreviewMesh()));
		Payload->SetNumberField(TEXT("socket_count"), Skeleton->Sockets.Num());
		Payload->SetNumberField(TEXT("virtual_bone_count"), Skeleton->GetVirtualBones().Num());
		Payload->SetNumberField(TEXT("slot_count"), CountSlotNames(Skeleton));
		Payload->SetNumberField(TEXT("group_count"), Skeleton->GetSlotGroups().Num());
		Payload->SetNumberField(TEXT("curve_count"), CurveNames.Num());
		Payload->SetNumberField(TEXT("notify_count"), Skeleton->AnimationNotifies.Num());
		Payload->SetNumberField(TEXT("marker_count"), Skeleton->GetExistingMarkerNames().Num());
		Payload->SetNumberField(TEXT("blend_profile_count"), CountBlendProfiles(Skeleton));
		Payload->SetNumberField(TEXT("retarget_source_count"), Skeleton->AnimRetargetSources.Num());
		if (bIncludeCompatibleAnimations)
		{
			const FAnimCompatibleScan Scan = CountCompatibleAnimations(
				Skeleton, CompatiblePaths, MaxCompatibleAssets, MaxCompatibleSeconds);
			Payload->SetNumberField(TEXT("compatible_animation_count"), Scan.Count);
			Payload->SetBoolField(TEXT("compatible_animation_count_exact"), !Scan.bTruncated);
			TSharedPtr<FJsonObject> ScanJson = MakeShared<FJsonObject>();
			ScanJson->SetNumberField(TEXT("scanned_assets"), Scan.Scanned);
			ScanJson->SetNumberField(TEXT("max_assets"), MaxCompatibleAssets);
			ScanJson->SetNumberField(TEXT("max_seconds"), MaxCompatibleSeconds);
			ScanJson->SetNumberField(TEXT("elapsed_ms"), Scan.ElapsedMs);
			ScanJson->SetBoolField(TEXT("scan_truncated"), Scan.bTruncated);
			ScanJson->SetBoolField(TEXT("total_exact"), !Scan.bTruncated);
			ScanJson->SetStringField(TEXT("stopped_reason"), Scan.StoppedReason);
			if (CompatiblePaths.Num() > 0)
			{
				TArray<TSharedPtr<FJsonValue>> PathValues;
				for (const FString& Path : CompatiblePaths)
				{
					if (!Path.IsEmpty())
					{
						PathValues.Add(MakeShared<FJsonValueString>(Path));
					}
				}
				ScanJson->SetArrayField(TEXT("paths"), PathValues);
			}
			Payload->SetObjectField(TEXT("compatible_animation_scan"), ScanJson);
		}
		return Payload;
	}

	FString NotifyClassPath(const FAnimNotifyEvent& Event){
		if (Event.Notify)
		{
			return Event.Notify->GetClass()->GetPathName();
		}
		if (Event.NotifyStateClass)
		{
			return Event.NotifyStateClass->GetClass()->GetPathName();
		}
		return FString();
	}

	FString NotifyTrackName(const UAnimSequenceBase* Sequence, int32 TrackIndex){
		if (Sequence && Sequence->AnimNotifyTracks.IsValidIndex(TrackIndex))
		{
			return Sequence->AnimNotifyTracks[TrackIndex].TrackName.ToString();
		}
		return FString();
	}

	TSharedPtr<FJsonObject> NotifyToJson(const UAnimSequenceBase* Sequence, int32 Index){
		const FAnimNotifyEvent& Event = Sequence->Notifies[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("name"), Event.NotifyName.ToString());
		Json->SetNumberField(TEXT("time"), Event.GetTime());
		Json->SetNumberField(TEXT("duration"), Event.GetDuration());
		Json->SetNumberField(TEXT("track_index"), Event.TrackIndex);
		Json->SetStringField(TEXT("track"), NotifyTrackName(Sequence, Event.TrackIndex));
		Json->SetStringField(TEXT("class"), NotifyClassPath(Event));
		Json->SetBoolField(TEXT("is_state"), Event.NotifyStateClass != nullptr || Event.GetDuration() > KINDA_SMALL_NUMBER);
		return Json;
	}

	TSharedPtr<FJsonObject> NotifiesToJson(const UAnimSequenceBase* Sequence){
		TArray<TSharedPtr<FJsonValue>> Notifies;
		for (int32 Index = 0; Index < Sequence->Notifies.Num(); ++Index)
		{
			Notifies.Add(MakeShared<FJsonValueObject>(NotifyToJson(Sequence, Index)));
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetArrayField(TEXT("notifies"), Notifies);
		Payload->SetNumberField(TEXT("count"), Notifies.Num());
		return Payload;
	}

	int32 EnsureNotifyTrack(UAnimSequenceBase* Sequence, const FString& TrackName){
		if (TrackName.IsEmpty())
		{
			if (Sequence->AnimNotifyTracks.Num() == 0)
			{
				Sequence->AnimNotifyTracks.Add(FAnimNotifyTrack(FName(TEXT("1")), FLinearColor::White));
			}
			return 0;
		}

		const FName Name(*TrackName);
		for (int32 Index = 0; Index < Sequence->AnimNotifyTracks.Num(); ++Index)
		{
			if (Sequence->AnimNotifyTracks[Index].TrackName == Name)
			{
				return Index;
			}
		}
		Sequence->AnimNotifyTracks.Add(FAnimNotifyTrack(Name, FLinearColor::White));
		return Sequence->AnimNotifyTracks.Num() - 1;
	}

	int32 FindNotifyByGuid(const UAnimSequenceBase* Sequence, const FGuid& Guid){
		for (int32 Index = 0; Index < Sequence->Notifies.Num(); ++Index)
		{
			if (Sequence->Notifies[Index].Guid == Guid)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	void ReleaseNotifyObjects(FAnimNotifyEvent& Event){
		if (Event.Notify)
		{
			Event.Notify->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			Event.Notify = nullptr;
		}
		if (Event.NotifyStateClass)
		{
			Event.NotifyStateClass->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			Event.NotifyStateClass = nullptr;
		}
	}

	bool IsNotifyTimeValid(const UAnimSequenceBase* Sequence, float Time, float Duration, FString& OutError){
		const float Length = const_cast<UAnimSequenceBase*>(Sequence)->GetPlayLength();
		if (Time < -KINDA_SMALL_NUMBER || Time > Length + KINDA_SMALL_NUMBER)
		{
			OutError = FString::Printf(TEXT("time %.4f is outside the animation length %.4f"), Time, Length);
			return false;
		}
		if (Duration < -KINDA_SMALL_NUMBER)
		{
			OutError = TEXT("duration must be >= 0");
			return false;
		}
		if (Time + Duration > Length + KINDA_SMALL_NUMBER)
		{
			OutError = FString::Printf(TEXT("notify end %.4f is outside the animation length %.4f"), Time + Duration, Length);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> SequenceToJson(UAnimSequence* Sequence){
		TArray<FName> CurveNames;
		UAnimationBlueprintLibrary::GetAnimationCurveNames(Sequence, ERawCurveTrackTypes::RCT_Float, CurveNames);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("name"), Sequence->GetName());
		Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(Sequence->GetSkeleton()));
		Payload->SetNumberField(TEXT("length"), Sequence->GetPlayLength());
		Payload->SetNumberField(TEXT("frame_rate"), Sequence->GetFrameRate());
		Payload->SetNumberField(TEXT("frame_count"), Sequence->GetNumberOfFrames());
		Payload->SetStringField(TEXT("additive_type"), AdditiveTypeToString(Sequence->AdditiveAnimType));
		Payload->SetNumberField(TEXT("rate_scale"), Sequence->RateScale);
		Payload->SetBoolField(TEXT("enable_root_motion"), Sequence->bEnableRootMotion);
		Payload->SetStringField(TEXT("root_motion_lock"), RootLockToString(Sequence->RootMotionRootLock));
		Payload->SetNumberField(TEXT("notify_count"), Sequence->Notifies.Num());
		Payload->SetNumberField(TEXT("curve_count"), CurveNames.Num());
		return Payload;
	}

	TSharedPtr<FJsonObject> BlendToJson(const FAlphaBlend& Blend){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("time"), Blend.GetBlendTime());
		Json->SetStringField(TEXT("option"), FUnrealMCPUtils::BlendOptionToString(Blend.GetBlendOption()));
		Json->SetStringField(TEXT("curve"), FUnrealMCPUtils::AssetPathOrEmpty(Blend.GetCustomCurve()));
		return Json;
	}

	FString SlotNameForIndex(const UAnimMontage* Montage, int32 SlotIndex){
		if (Montage->SlotAnimTracks.IsValidIndex(SlotIndex))
		{
			return Montage->SlotAnimTracks[SlotIndex].SlotName.ToString();
		}
		return FString();
	}

	int32 FindSlotIndex(const UAnimMontage* Montage, const FString& SlotName){
		const FName Name(*SlotName);
		for (int32 Index = 0; Index < Montage->SlotAnimTracks.Num(); ++Index)
		{
			if (Montage->SlotAnimTracks[Index].SlotName == Name)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	void CollectSlotNames(const UAnimMontage* Montage, TArray<FString>& Out){
		if (!Montage)
		{
			return;
		}
		for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
		{
			Out.AddUnique(Track.SlotName.ToString());
		}
	}

	void CollectSectionNames(const UAnimMontage* Montage, TArray<FString>& Out){
		if (!Montage)
		{
			return;
		}
		for (const FCompositeSection& Section : Montage->CompositeSections)
		{
			Out.AddUnique(Section.SectionName.ToString());
		}
	}

	TSharedPtr<FJsonObject> SectionToJson(const UAnimMontage* Montage, int32 Index){
		const FCompositeSection& Section = Montage->CompositeSections[Index];
		float StartTime = 0.f;
		float EndTime = 0.f;
		Montage->GetSectionStartAndEndTime(Index, StartTime, EndTime);

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("name"), Section.SectionName.ToString());
		Json->SetNumberField(TEXT("start_time"), StartTime);
		Json->SetNumberField(TEXT("end_time"), EndTime);
		Json->SetStringField(TEXT("next_section"), Section.NextSectionName.IsNone() ? FString() : Section.NextSectionName.ToString());
		Json->SetNumberField(TEXT("slot_index"), Section.GetSlotIndex());
		Json->SetStringField(TEXT("slot"), SlotNameForIndex(Montage, Section.GetSlotIndex()));
		return Json;
	}

	TSharedPtr<FJsonObject> MontageToJson(UAnimMontage* Montage){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Montage->GetPathName());
		Payload->SetStringField(TEXT("name"), Montage->GetName());
		Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(Montage->GetSkeleton()));
		Payload->SetNumberField(TEXT("length"), Montage->GetPlayLength());
		Payload->SetNumberField(TEXT("rate_scale"), Montage->RateScale);
		Payload->SetObjectField(TEXT("blend_in"), BlendToJson(Montage->BlendIn));
		Payload->SetObjectField(TEXT("blend_out"), BlendToJson(Montage->BlendOut));
		Payload->SetNumberField(TEXT("blend_out_trigger_time"), Montage->BlendOutTriggerTime);
		Payload->SetBoolField(TEXT("auto_blend_out"), Montage->bEnableAutoBlendOut);
		Payload->SetStringField(TEXT("sync_group"), Montage->SyncGroup.IsNone() ? FString() : Montage->SyncGroup.ToString());
		Payload->SetStringField(TEXT("preview_base_pose"), FUnrealMCPUtils::AssetPathOrEmpty(Montage->PreviewBasePose));
		Payload->SetNumberField(TEXT("section_count"), Montage->CompositeSections.Num());
		Payload->SetNumberField(TEXT("slot_count"), Montage->SlotAnimTracks.Num());
		Payload->SetNumberField(TEXT("notify_count"), Montage->Notifies.Num());
		return Payload;
	}

	int32 BlendAxisCount(const UBlendSpaceBase* BlendSpace){
		if (BlendSpace->IsA<UBlendSpace1D>())
		{
			return 1;
		}
		return 2;
	}

	FBlendParameter* GetBlendAxis(UBlendSpaceBase* BlendSpace, int32 Index){
		FStructProperty* Property = CastField<FStructProperty>(BlendSpace->GetClass()->FindPropertyByName(TEXT("BlendParameters")));
		if (!Property || Index < 0 || Index >= Property->ArrayDim)
		{
			return nullptr;
		}
		return Property->ContainerPtrToValuePtr<FBlendParameter>(BlendSpace, Index);
	}

	bool SetSampleRate(UBlendSpaceBase* BlendSpace, int32 Index, float Rate){
		FArrayProperty* Property = CastField<FArrayProperty>(BlendSpace->GetClass()->FindPropertyByName(TEXT("SampleData")));
		if (!Property)
		{
			return false;
		}
		FScriptArrayHelper Helper(Property, Property->ContainerPtrToValuePtr<void>(BlendSpace));
		if (!Helper.IsValidIndex(Index))
		{
			return false;
		}
		FStructProperty* Inner = CastField<FStructProperty>(Property->Inner);
		FFloatProperty* RateProperty = Inner ? CastField<FFloatProperty>(Inner->Struct->FindPropertyByName(TEXT("RateScale"))) : nullptr;
		if (!RateProperty)
		{
			return false;
		}
		*RateProperty->ContainerPtrToValuePtr<float>(Helper.GetRawPtr(Index)) = Rate;
		return true;
	}

	TSharedPtr<FJsonObject> BlendSpaceToJson(UBlendSpaceBase* BlendSpace){
		const int32 AxisCount = BlendAxisCount(BlendSpace);
		TArray<TSharedPtr<FJsonValue>> Axes;
		for (int32 Index = 0; Index < AxisCount; ++Index)
		{
			const FBlendParameter* Axis = GetBlendAxis(BlendSpace, Index);
			if (!Axis)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("index"), Index);
			Json->SetStringField(TEXT("name"), Axis->DisplayName);
			Json->SetNumberField(TEXT("min"), Axis->Min);
			Json->SetNumberField(TEXT("max"), Axis->Max);
			Json->SetNumberField(TEXT("grid_num"), Axis->GridNum);
			Axes.Add(MakeShared<FJsonValueObject>(Json));
		}

		TArray<TSharedPtr<FJsonValue>> Samples;
		const TArray<FBlendSample>& SampleData = BlendSpace->GetBlendSamples();
		for (int32 Index = 0; Index < SampleData.Num(); ++Index)
		{
			const FBlendSample& Sample = SampleData[Index];
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("index"), Index);
			Json->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Sample.Animation));
			Json->SetNumberField(TEXT("x"), Sample.SampleValue.X);
			Json->SetNumberField(TEXT("y"), Sample.SampleValue.Y);
			Json->SetNumberField(TEXT("z"), Sample.SampleValue.Z);
			Json->SetNumberField(TEXT("rate_scale"), Sample.RateScale);
			Samples.Add(MakeShared<FJsonValueObject>(Json));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), BlendSpace->GetPathName());
		Payload->SetStringField(TEXT("name"), BlendSpace->GetName());
		Payload->SetStringField(TEXT("class"), BlendSpace->GetClass()->GetName());
		Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(BlendSpace->GetSkeleton()));
		Payload->SetNumberField(TEXT("axis_count"), AxisCount);
		Payload->SetArrayField(TEXT("axes"), Axes);
		Payload->SetArrayField(TEXT("samples"), Samples);
		Payload->SetNumberField(TEXT("sample_count"), Samples.Num());
		return Payload;
	}

	bool IsIdentityQuat(const FQuat& Rotation){
		return FMath::Abs(Rotation | FQuat::Identity) > 1.f - KINDA_SMALL_NUMBER;
	}

	FString AdditiveBasePoseToString(EAdditiveBasePoseType Type){
		switch (Type)
		{
		case ABPT_RefPose:
			return TEXT("ref_pose");
		case ABPT_AnimScaled:
			return TEXT("animation");
		case ABPT_AnimFrame:
			return TEXT("frame");
		case ABPT_None:
		default:
			return TEXT("none");
		}
	}

	bool ParseAdditiveType(const FString& Text, EAdditiveAnimationType& OutType, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("none"))
		{
			OutType = AAT_None;
		}
		else if (Key == TEXT("local_space"))
		{
			OutType = AAT_LocalSpaceBase;
		}
		else if (Key == TEXT("mesh_space"))
		{
			OutType = AAT_RotationOffsetMeshSpace;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown additive_type '%s'"), *Text);
			return false;
		}
		return true;
	}

	bool ParseAdditiveBasePose(const FString& Text, EAdditiveBasePoseType& OutType, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("ref_pose"))
		{
			OutType = ABPT_RefPose;
		}
		else if (Key == TEXT("animation"))
		{
			OutType = ABPT_AnimScaled;
		}
		else if (Key == TEXT("frame"))
		{
			OutType = ABPT_AnimFrame;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown base_pose '%s'"), *Text);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> AdditiveToJson(const UAnimSequence* Sequence){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("additive_type"), AdditiveTypeToString(Sequence->AdditiveAnimType));
		Payload->SetStringField(TEXT("base_pose"), AdditiveBasePoseToString(Sequence->RefPoseType));
		Payload->SetStringField(TEXT("base_animation"), FUnrealMCPUtils::AssetPathOrEmpty(Sequence->RefPoseSeq));
		Payload->SetNumberField(TEXT("frame_index"), Sequence->RefFrameIndex);
		return Payload;
	}

	TSharedPtr<FJsonObject> BoneOffsetPayload(
		const UAnimSequence* Sequence,
		const FString& Bone,
		int32 KeyCount,
		bool bTrackCreated,
		const TCHAR* OffsetField,
		const TSharedPtr<FJsonObject>& Offset){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("bone"), Bone);
		Payload->SetNumberField(TEXT("key_count"), KeyCount);
		Payload->SetBoolField(TEXT("track_created"), bTrackCreated);
		Payload->SetObjectField(OffsetField, Offset);
		return Payload;
	}

	bool ResolveSequenceBone(
		UAnimSequence* Sequence,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutBoneIndex,
		FString& OutBoneName,
		FString& OutCode,
		FString& OutError){
		OutBoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
		if (OutBoneName.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("bone is required");
			return false;
		}
		USkeleton* Skeleton = Sequence->GetSkeleton();
		if (!Skeleton)
		{
			OutCode = TEXT("NoSkeleton");
			OutError = TEXT("AnimSequence has no Skeleton");
			return false;
		}
		OutBoneIndex = FindBoneIndex(Skeleton, OutBoneName);
		if (OutBoneIndex == INDEX_NONE)
		{
			OutCode = TEXT("BoneNotFound");
			OutError = FString::Printf(TEXT("Bone '%s' was not found"), *OutBoneName) + BoneSuggestion(Skeleton, OutBoneName);
			return false;
		}
		if (Sequence->DoesContainTransformCurves())
		{
			OutCode = TEXT("TransformCurvesPresent");
			OutError = TEXT("AnimSequence has transform curves, so raw bone tracks cannot be offset");
			return false;
		}
		return true;
	}

	void OffsetRotationKeys(TArray<FQuat>& Keys, const FQuat& Delta){
		FQuat Previous = FQuat::Identity;
		for (int32 Index = 0; Index < Keys.Num(); ++Index)
		{
			FQuat NewRotation = (Keys[Index] * Delta).GetNormalized();
			if (Index > 0 && (NewRotation | Previous) < 0.f)
			{
				NewRotation *= -1.f;
			}
			Keys[Index] = NewRotation;
			Previous = NewRotation;
		}
	}

	void WriteSegmentFields(const TSharedPtr<FJsonObject>& Json, const FAnimSegment& Segment, int32 Index){
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Segment.AnimReference));
		Json->SetNumberField(TEXT("start_pos"), Segment.StartPos);
		Json->SetNumberField(TEXT("anim_start"), Segment.AnimStartTime);
		Json->SetNumberField(TEXT("anim_end"), Segment.AnimEndTime);
		Json->SetNumberField(TEXT("play_rate"), Segment.AnimPlayRate);
		Json->SetNumberField(TEXT("loop_count"), Segment.LoopingCount);
	}

	TSharedPtr<FJsonObject> SegmentToJson(const FAnimSegment& Segment, int32 Index, const FString& SlotName){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("slot"), SlotName);
		WriteSegmentFields(Json, Segment, Index);
		return Json;
	}

	TSharedPtr<FJsonObject> CompositeSegmentToJson(const FAnimSegment& Segment, int32 Index){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		WriteSegmentFields(Json, Segment, Index);
		return Json;
	}

	FString SlotGroupName(const UAnimMontage* Montage, FName SlotName){
		const USkeleton* Skeleton = Montage ? Montage->GetSkeleton() : nullptr;
		if (!Skeleton || SlotName.IsNone())
		{
			return FString();
		}
		return Skeleton->GetSlotGroupName(SlotName).ToString();
	}

	bool ReadRequiredName(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FName& OutName, FString& OutError){
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, Key).TrimStartAndEnd();
		if (Text.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}
		OutName = FName(*Text);
		if (OutName.IsNone())
		{
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}
		return true;
	}

	bool SkeletonSlotNeedsWrite(const USkeleton* Skeleton, FName SlotName, bool bHasGroup, FName GroupName){
		if (!Skeleton || SlotName.IsNone())
		{
			return false;
		}
		if (!Skeleton->ContainsSlotName(SlotName))
		{
			return true;
		}
		return bHasGroup && Skeleton->GetSlotGroupName(SlotName) != GroupName;
	}

	void WriteSkeletonSlot(USkeleton* Skeleton, FName SlotName, bool bHasGroup, FName GroupName){
		if (bHasGroup)
		{
			Skeleton->SetSlotGroupName(SlotName, GroupName);
		}
		else
		{
			Skeleton->RegisterSlotNode(SlotName);
		}
	}

	void RefreshMontageStructure(UAnimMontage* Montage){
		float Length = 0.f;
		for (const FSlotAnimationTrack& SlotTrack : Montage->SlotAnimTracks)
		{
			Length = FMath::Max(Length, SlotTrack.AnimTrack.GetLength());
		}
		Montage->SetSequenceLength(Length);
		Montage->RefreshCacheData();
		Montage->UpdateLinkableElements();
	}

	void RelinkAfterSlotRemoved(UAnimMontage* Montage, int32 RemovedIndex){
		auto Retarget = [RemovedIndex](FAnimLinkableElement& Element)
		{
			const int32 SlotIndex = Element.GetSlotIndex();
			if (SlotIndex == RemovedIndex)
			{
				Element.ChangeSlotIndex(0);
			}
			else if (SlotIndex > RemovedIndex)
			{
				Element.ChangeSlotIndex(SlotIndex - 1);
			}
			Element.ConditionalRelink();
		};

		for (FAnimNotifyEvent& Event : Montage->Notifies)
		{
			Retarget(Event);
			Retarget(Event.EndLink);
		}
		for (FCompositeSection& Section : Montage->CompositeSections)
		{
			Retarget(Section);
		}
		if (Montage->SyncSlotIndex == RemovedIndex)
		{
			Montage->SyncSlotIndex = 0;
		}
		else if (Montage->SyncSlotIndex > RemovedIndex)
		{
			--Montage->SyncSlotIndex;
		}
	}

	bool ValidatePlayRate(float PlayRate, FString& OutError){
		if (!FMath::IsFinite(PlayRate) || FMath::IsNearlyZero(PlayRate))
		{
			OutError = TEXT("play_rate must be a non-zero finite number");
			return false;
		}
		return true;
	}

	bool ValidateLoopCount(int32 LoopCount, FString& OutError){
		if (LoopCount < 1)
		{
			OutError = TEXT("loop_count must be >= 1");
			return false;
		}
		return true;
	}

	bool ValidateSegmentRange(UAnimSequenceBase* Source, float AnimStart, float AnimEnd, FString& OutError){
		if (!Source)
		{
			OutError = TEXT("The segment has no animation");
			return false;
		}
		const float SourceLength = Source->GetPlayLength();
		if (AnimStart < -KINDA_SMALL_NUMBER || AnimEnd > SourceLength + KINDA_SMALL_NUMBER || AnimEnd <= AnimStart)
		{
			OutError = FString::Printf(
				TEXT("anim_start %.4f and anim_end %.4f must satisfy 0 <= start < end <= %.4f"),
				AnimStart,
				AnimEnd,
				SourceLength);
			return false;
		}
		return true;
	}

	UAnimSequence* LoadCompatibleSequence(
		const FString& Path,
		const USkeleton* Skeleton,
		FString& OutCode,
		FString& OutError){
		UAnimSequence* Animation = FUnrealMCPUtils::LoadAssetOfClass<UAnimSequence>(Path, OutError);
		if (!Animation)
		{
			OutCode = TEXT("AnimSequenceNotFound");
			return nullptr;
		}
		if (!Skeleton || !Animation->GetSkeleton() || !Animation->GetSkeleton()->IsCompatible(Skeleton))
		{
			OutCode = TEXT("IncompatibleSkeleton");
			OutError = FString::Printf(TEXT("Animation '%s' is not compatible with this Skeleton"), *Path);
			return nullptr;
		}
		return Animation;
	}

	UAnimSequenceBase* LoadComposableAnimation(
		const FString& Path,
		const USkeleton* Skeleton,
		FString& OutCode,
		FString& OutError){
		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = TEXT("AnimSequenceNotFound");
			return nullptr;
		}
		UAnimSequence* Sequence = Cast<UAnimSequence>(Object);
		UAnimComposite* Composite = Cast<UAnimComposite>(Object);
		if (!Sequence && !Composite)
		{
			OutCode = TEXT("AnimSequenceNotFound");
			OutError = FString::Printf(TEXT("Asset '%s' is not an AnimSequence or AnimComposite"), *Path);
			return nullptr;
		}
		UAnimSequenceBase* Animation = Sequence ? static_cast<UAnimSequenceBase*>(Sequence) : static_cast<UAnimSequenceBase*>(Composite);
		if (Skeleton && (!Animation->GetSkeleton() || !Animation->GetSkeleton()->IsCompatible(Skeleton)))
		{
			OutCode = TEXT("IncompatibleSkeleton");
			OutError = FString::Printf(TEXT("Animation '%s' is not compatible with this Skeleton"), *Path);
			return nullptr;
		}
		return Animation;
	}

	bool ReferencesOwner(const UAnimCompositeBase* Owner, const UAnimSequenceBase* Source){
		if (!Owner || !Source)
		{
			return false;
		}
		if (Source == Owner)
		{
			return true;
		}
		UAnimCompositeBase* Nested = Cast<UAnimCompositeBase>(const_cast<UAnimSequenceBase*>(Source));
		if (!Nested)
		{
			return false;
		}
		TArray<UAnimCompositeBase*> Accumulated;
		Accumulated.Add(const_cast<UAnimCompositeBase*>(Owner));
		return Nested->ContainRecursive(Accumulated);
	}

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
		FString& OutError){
		const float Start = bAnimStart ? AnimStart : 0.f;
		const float End = bAnimEnd ? AnimEnd : Animation->GetPlayLength();
		if (!ValidateSegmentRange(Animation, Start, End, OutError))
		{
			return false;
		}
		if (StartPos < -KINDA_SMALL_NUMBER)
		{
			OutError = TEXT("start_pos must be >= 0");
			return false;
		}
		const float Rate = bRate ? PlayRate : 1.f;
		if (!ValidatePlayRate(Rate, OutError))
		{
			return false;
		}
		const int32 Loop = bLoop ? LoopCount : 1;
		if (!ValidateLoopCount(Loop, OutError))
		{
			return false;
		}
		OutSegment = FAnimSegment();
		OutSegment.AnimReference = Animation;
		OutSegment.AnimStartTime = Start;
		OutSegment.AnimEndTime = End;
		OutSegment.AnimPlayRate = Rate;
		OutSegment.LoopingCount = Loop;
		OutSegment.StartPos = StartPos;
		return true;
	}

	void StableSortSegments(TArray<FAnimSegment>& Segments){
		for (int32 Index = 1; Index < Segments.Num(); ++Index)
		{
			const FAnimSegment Current = Segments[Index];
			int32 InsertAt = Index;
			while (InsertAt > 0 && Segments[InsertAt - 1].StartPos > Current.StartPos + KINDA_SMALL_NUMBER)
			{
				Segments[InsertAt] = Segments[InsertAt - 1];
				--InsertAt;
			}
			Segments[InsertAt] = Current;
		}
	}

	int32 PackedSegmentIndex(const TArray<FAnimSegment>& Segments, int32 TargetIndex){
		if (!Segments.IsValidIndex(TargetIndex))
		{
			return INDEX_NONE;
		}
		const float TargetPos = Segments[TargetIndex].StartPos;
		int32 PackedIndex = 0;
		for (int32 Index = 0; Index < Segments.Num(); ++Index)
		{
			if (Index == TargetIndex)
			{
				continue;
			}
			const float Pos = Segments[Index].StartPos;
			if (Pos < TargetPos - KINDA_SMALL_NUMBER || (FMath::IsNearlyEqual(Pos, TargetPos) && Index < TargetIndex))
			{
				++PackedIndex;
			}
		}
		return PackedIndex;
	}

	void ClampNotifiesToLength(UAnimSequenceBase* Sequence){
		const float NotifyClampTime = Sequence->SequenceLength - 0.01f;
		for (FAnimNotifyEvent& Event : Sequence->Notifies)
		{
			if (Event.GetTime() >= Sequence->SequenceLength)
			{
				Event.SetTime(NotifyClampTime);
				Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(EAnimEventTriggerOffsets::OffsetBefore);
			}
		}
	}

	int32 RefreshComposite(UAnimComposite* Composite, int32 TargetIndex){
		TArray<FAnimSegment>& Segments = Composite->AnimationTrack.AnimSegments;
		const int32 PackedIndex = PackedSegmentIndex(Segments, TargetIndex);
		StableSortSegments(Segments);
		for (int32 Index = 0; Index < Segments.Num(); ++Index)
		{
			Segments[Index].StartPos = static_cast<float>(Index);
		}
		Composite->AnimationTrack.SortAnimSegments();
		Composite->InvalidateRecursiveAsset();
		Composite->SetSequenceLength(Composite->AnimationTrack.GetLength());
		ClampNotifiesToLength(Composite);
		Composite->RefreshCacheData();
		return PackedIndex;
	}

	TSharedPtr<FJsonObject> CompositeToJson(UAnimComposite* Composite){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Composite->GetPathName());
		Payload->SetStringField(TEXT("name"), Composite->GetName());
		Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(Composite->GetSkeleton()));
		Payload->SetNumberField(TEXT("length"), Composite->GetPlayLength());
		Payload->SetNumberField(TEXT("rate_scale"), Composite->RateScale);
		Payload->SetStringField(TEXT("additive_type"), AdditiveTypeToString(Composite->GetAdditiveAnimType()));
		Payload->SetStringField(TEXT("preview_base_pose"), FUnrealMCPUtils::AssetPathOrEmpty(Composite->PreviewBasePose));
		Payload->SetNumberField(TEXT("segment_count"), Composite->AnimationTrack.AnimSegments.Num());
		Payload->SetNumberField(TEXT("notify_count"), Composite->Notifies.Num());
		return Payload;
	}

	TArray<TSharedPtr<FJsonValue>> CompositeSegmentsToJson(const UAnimComposite* Composite){
		TArray<TSharedPtr<FJsonValue>> Segments;
		for (int32 Index = 0; Index < Composite->AnimationTrack.AnimSegments.Num(); ++Index)
		{
			Segments.Add(MakeShared<FJsonValueObject>(
				CompositeSegmentToJson(Composite->AnimationTrack.AnimSegments[Index], Index)));
		}
		return Segments;
	}

	TSharedPtr<FJsonObject> MontageSlotToJson(const UAnimMontage* Montage, int32 SlotIndex, bool bSkeletonModified){
		const FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[SlotIndex];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("path"), Montage->GetPathName());
		Json->SetNumberField(TEXT("index"), SlotIndex);
		Json->SetStringField(TEXT("slot"), Slot.SlotName.ToString());
		Json->SetStringField(TEXT("group"), SlotGroupName(Montage, Slot.SlotName));
		Json->SetNumberField(TEXT("segment_count"), Slot.AnimTrack.AnimSegments.Num());
		Json->SetBoolField(TEXT("skeleton_modified"), bSkeletonModified);
		return Json;
	}

	bool PrepareSkeletonSlot(
		UAnimMontage* Montage,
		FName SlotName,
		bool bHasGroup,
		FName GroupName,
		bool& bSkeletonModified,
		FString& OutCode,
		FString& OutError){
		bSkeletonModified = false;
		USkeleton* Skeleton = Montage->GetSkeleton();
		if (!Skeleton)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Montage has no Skeleton");
			return false;
		}
		if (!SkeletonSlotNeedsWrite(Skeleton, SlotName, bHasGroup, GroupName))
		{
			return true;
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, OutError))
		{
			OutCode = TEXT("CheckoutFailed");
			return false;
		}
		bSkeletonModified = true;
		return true;
	}

	FUnrealMCPResult FinishMontageAndSkeleton(
		UAnimMontage* Montage,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload,
		bool bSkeletonModified){
		if (bSkeletonModified)
		{
			FString Error;
			USkeleton* Skeleton = Montage->GetSkeleton();
			const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
			if (!Skeleton || !FUnrealMCPUtils::CheckoutAndSave(Skeleton, bSave, Error))
			{
				return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
			}
		}
		return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
	}

	FUnrealMCPResult AssetNotFoundResult(
		const TCHAR* Code, const FString& Path, const FString& Message){
		FString LookupError;
		TArray<FString> Suggestions;
		FUnrealMCPUtils::FindAssetData(Path, LookupError, Suggestions);
		return FUnrealMCPResult::Error(
			Code, Message, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	FUnrealMCPResult NotifyIndexNotFound(const UAnimSequenceBase* Sequence, int32 Index){
		TArray<FString> Candidates;
		Candidates.Reserve(Sequence->Notifies.Num());
		for (int32 NotifyIndex = 0; NotifyIndex < Sequence->Notifies.Num() && Candidates.Num() < 5; ++NotifyIndex)
		{
			Candidates.Add(FString::FromInt(NotifyIndex));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("notify"), FString::FromInt(Index), Candidates);
		Details->SetNumberField(TEXT("notify_count"), Sequence->Notifies.Num());
		Details->SetStringField(
			TEXT("hint"),
			TEXT("index must be less than notify_count; call anim_sequence_list_notifies to inspect rows"));
		return FUnrealMCPResult::Error(
			TEXT("NotifyNotFound"),
			FString::Printf(TEXT("Notify index %d was not found"), Index),
			Details);
	}
}

FUnrealMCPResult FUnrealMCPAnimHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("skeleton_get_info")) return HandleSkeletonGetInfo(Params);
	if (Method == TEXT("skeleton_get_ref_pose")) return HandleSkeletonGetRefPose(Params);
	if (Method == TEXT("skeleton_list_sockets")) return HandleSkeletonListSockets(Params);
	if (Method == TEXT("skeleton_add_socket")) return HandleSkeletonAddSocket(Params);
	if (Method == TEXT("skeleton_remove_socket")) return HandleSkeletonRemoveSocket(Params);
	if (Method == TEXT("skeleton_set_socket")) return HandleSkeletonSetSocket(Params);
	if (Method == TEXT("skeleton_set_retarget_mode")) return HandleSkeletonSetRetargetMode(Params);
	if (Method == TEXT("skeleton_list_slots")) return HandleSkeletonListSlots(Params);
	if (Method == TEXT("skeleton_set_preview_mesh")) return HandleSkeletonSetPreviewMesh(Params);
	if (Method == TEXT("skeleton_add_slot")) return HandleSkeletonAddSlot(Params);
	if (Method == TEXT("skeleton_remove_slot")) return HandleSkeletonRemoveSlot(Params);
	if (Method == TEXT("skeleton_rename_slot")) return HandleSkeletonRenameSlot(Params);
	if (Method == TEXT("skeleton_set_slot_group")) return HandleSkeletonSetSlotGroup(Params);
	if (Method == TEXT("skeleton_add_slot_group")) return HandleSkeletonAddSlotGroup(Params);
	if (Method == TEXT("skeleton_remove_slot_group")) return HandleSkeletonRemoveSlotGroup(Params);
	if (Method == TEXT("skeleton_list_virtual_bones")) return HandleSkeletonListVirtualBones(Params);
	if (Method == TEXT("skeleton_add_virtual_bone")) return HandleSkeletonAddVirtualBone(Params);
	if (Method == TEXT("skeleton_remove_virtual_bone")) return HandleSkeletonRemoveVirtualBone(Params);
	if (Method == TEXT("skeleton_rename_virtual_bone")) return HandleSkeletonRenameVirtualBone(Params);
	if (Method == TEXT("skeleton_list_curves")) return HandleSkeletonListCurves(Params);
	if (Method == TEXT("skeleton_add_curve")) return HandleSkeletonAddCurve(Params);
	if (Method == TEXT("skeleton_remove_curve")) return HandleSkeletonRemoveCurve(Params);
	if (Method == TEXT("skeleton_list_notifies")) return HandleSkeletonListNotifies(Params);
	if (Method == TEXT("skeleton_add_notify")) return HandleSkeletonAddNotify(Params);
	if (Method == TEXT("skeleton_remove_notify")) return HandleSkeletonRemoveNotify(Params);
	if (Method == TEXT("skeleton_list_sync_markers")) return HandleSkeletonListSyncMarkers(Params);
	if (Method == TEXT("skeleton_add_sync_marker")) return HandleSkeletonAddSyncMarker(Params);
	if (Method == TEXT("skeleton_remove_sync_marker")) return HandleSkeletonRemoveSyncMarker(Params);
	if (Method == TEXT("skeleton_list_blend_profiles")) return HandleSkeletonListBlendProfiles(Params);
	if (Method == TEXT("skeleton_list_retarget_sources")) return HandleSkeletonListRetargetSources(Params);
	if (Method == TEXT("mesh_get_info")) return HandleMeshGetInfo(Params);
	if (Method == TEXT("mesh_list_sockets")) return HandleMeshListSockets(Params);
	if (Method == TEXT("sequence_get_info")) return HandleSequenceGetInfo(Params);
	if (Method == TEXT("sequence_list_notifies")) return HandleSequenceListNotifies(Params);
	if (Method == TEXT("sequence_add_notify")) return HandleSequenceAddNotify(Params);
	if (Method == TEXT("sequence_remove_notify")) return HandleSequenceRemoveNotify(Params);
	if (Method == TEXT("sequence_set_notify")) return HandleSequenceSetNotify(Params);
	if (Method == TEXT("sequence_list_curves")) return HandleSequenceListCurves(Params);
	if (Method == TEXT("sequence_get_curve")) return HandleSequenceGetCurve(Params);
	if (Method == TEXT("sequence_set_curve")) return HandleSequenceSetCurve(Params);
	if (Method == TEXT("sequence_set_settings")) return HandleSequenceSetSettings(Params);
	if (Method == TEXT("sequence_list_bone_tracks")) return HandleSequenceListBoneTracks(Params);
	if (Method == TEXT("sequence_get_bone_pose")) return HandleSequenceGetBonePose(Params);
	if (Method == TEXT("sequence_capture")) return HandleSequenceCapture(Params);
	if (Method == TEXT("sequence_offset_bone_rotation")) return HandleSequenceOffsetBoneRotation(Params);
	if (Method == TEXT("sequence_offset_bone_translation")) return HandleSequenceOffsetBoneTranslation(Params);
	if (Method == TEXT("sequence_list_sync_markers")) return HandleSequenceListSyncMarkers(Params);
	if (Method == TEXT("sequence_add_sync_marker")) return HandleSequenceAddSyncMarker(Params);
	if (Method == TEXT("sequence_remove_sync_marker")) return HandleSequenceRemoveSyncMarker(Params);
	if (Method == TEXT("sequence_set_additive")) return HandleSequenceSetAdditive(Params);
	if (Method == TEXT("montage_get_info")) return HandleMontageGetInfo(Params);
	if (Method == TEXT("montage_list_sections")) return HandleMontageListSections(Params);
	if (Method == TEXT("montage_set_section")) return HandleMontageSetSection(Params);
	if (Method == TEXT("montage_list_segments")) return HandleMontageListSegments(Params);
	if (Method == TEXT("montage_set_segment")) return HandleMontageSetSegment(Params);
	if (Method == TEXT("montage_set_blend")) return HandleMontageSetBlend(Params);
	if (Method == TEXT("montage_create")) return HandleMontageCreate(Params);
	if (Method == TEXT("montage_add_slot")) return HandleMontageAddSlot(Params);
	if (Method == TEXT("montage_remove_slot")) return HandleMontageRemoveSlot(Params);
	if (Method == TEXT("montage_set_slot")) return HandleMontageSetSlot(Params);
	if (Method == TEXT("montage_add_segment")) return HandleMontageAddSegment(Params);
	if (Method == TEXT("montage_remove_segment")) return HandleMontageRemoveSegment(Params);
	if (Method == TEXT("montage_remove_section")) return HandleMontageRemoveSection(Params);
	if (Method == TEXT("montage_set_settings")) return HandleMontageSetSettings(Params);
	if (Method == TEXT("composite_get_info")) return HandleCompositeGetInfo(Params);
	if (Method == TEXT("composite_create")) return HandleCompositeCreate(Params);
	if (Method == TEXT("composite_list_segments")) return HandleCompositeListSegments(Params);
	if (Method == TEXT("composite_add_segment")) return HandleCompositeAddSegment(Params);
	if (Method == TEXT("composite_set_segment")) return HandleCompositeSetSegment(Params);
	if (Method == TEXT("composite_remove_segment")) return HandleCompositeRemoveSegment(Params);
	if (Method == TEXT("composite_set_settings")) return HandleCompositeSetSettings(Params);
	if (Method == TEXT("blendspace_get_info")) return HandleBlendSpaceGetInfo(Params);
	if (Method == TEXT("blendspace_set_samples")) return HandleBlendSpaceSetSamples(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}





