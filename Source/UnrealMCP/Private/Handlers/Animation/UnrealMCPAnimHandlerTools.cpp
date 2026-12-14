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

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const bool bIncludeCompatibleAnimations = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_compatible_animations"), false);
	TArray<FString> CompatiblePaths;
	const TArray<TSharedPtr<FJsonValue>>* CompatiblePathValues = nullptr;
	if (bIncludeCompatibleAnimations && Params.IsValid()
		&& Params->TryGetArrayField(TEXT("compatible_paths"), CompatiblePathValues)
		&& CompatiblePathValues)
	{
		for (const TSharedPtr<FJsonValue>& Value : *CompatiblePathValues)
		{
			if (Value.IsValid() && Value->Type == EJson::String)
			{
				CompatiblePaths.Add(Value->AsString());
			}
		}
	}
	int32 MaxCompatibleAssets = 5000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_compatible_assets"), 5000, 1, 100000, MaxCompatibleAssets, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxCompatibleSeconds = 2.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 2.0, 0.0, 60.0, MaxCompatibleSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	static const TArray<FString> BoneFieldsAllowed = {
		TEXT("index"),
		TEXT("name"),
		TEXT("parent"),
		TEXT("retarget_mode"),
		TEXT("virtual"),
	};
	FUnrealMCPJsonFieldSet BoneFields;
	FString BoneFieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("bone_fields"), BoneFieldsAllowed, BoneFields, BoneFieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoneFieldsError);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	return FUnrealMCPResult::Ok(
		_AnimHandler::SkeletonToJson(
			Skeleton,
			bIncludeCompatibleAnimations,
			&BoneFields,
			Offset,
			Limit,
			CompatiblePaths,
			MaxCompatibleAssets,
			MaxCompatibleSeconds));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetArrayField(TEXT("sockets"), _AnimHandler::SocketsToJson(Skeleton->Sockets));
	Payload->SetNumberField(TEXT("count"), Skeleton->Sockets.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("sockets"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (Skeleton->FindSocket(*Name))
	{
		return FUnrealMCPResult::Error(TEXT("SocketExists"), FString::Printf(TEXT("Socket '%s' already exists"), *Name));
	}

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	USkeletalMeshSocket* Socket = NewObject<USkeletalMeshSocket>(Skeleton, NAME_None, RF_Transactional);
	Socket->SocketName = *Name;
	Socket->RelativeScale = FVector::OneVector;
	FString SocketCode;
	if (!FUnrealMCPUtils::ApplySkeletalSocketFields(Socket, Skeleton, &RefSkeleton, Params, true, Error, &SocketCode))
	{
		Socket->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		return FUnrealMCPResult::Error(SocketCode.IsEmpty() ? TEXT("InvalidRequest") : SocketCode, Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		Socket->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Skeleton->Sockets.Add(Socket);
	Skeleton->PostEditChange();
	TSharedPtr<FJsonObject> Payload = _AnimHandler::SocketToJson(Socket);
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetNumberField(TEXT("index"), Skeleton->Sockets.Num() - 1);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	int32 Index = INDEX_NONE;
	USkeletalMeshSocket* Socket = Name.IsEmpty() ? nullptr : Skeleton->FindSocketAndIndex(*Name, Index);
	if (!Socket)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("SocketNotFound"),
			TEXT("socket"),
			Name,
			FString::Printf(TEXT("Socket '%s' was not found"), *Name),
			_AnimHandler::SocketNames(Skeleton));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Skeleton->Sockets.RemoveAt(Index);
	Socket->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonSetSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	int32 Index = INDEX_NONE;
	USkeletalMeshSocket* Socket = Name.IsEmpty() ? nullptr : Skeleton->FindSocketAndIndex(*Name, Index);
	if (!Socket)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("SocketNotFound"),
			TEXT("socket"),
			Name,
			FString::Printf(TEXT("Socket '%s' was not found"), *Name),
			_AnimHandler::SocketNames(Skeleton));
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	if (!NewName.IsEmpty() && FName(*NewName) != Socket->SocketName && Skeleton->FindSocket(*NewName))
	{
		return FUnrealMCPResult::Error(TEXT("SocketExists"), FString::Printf(TEXT("Socket '%s' already exists"), *NewName));
	}

	const bool bHasChange = !NewName.IsEmpty() || Params->HasField(TEXT("bone")) || Params->HasField(TEXT("location")) || Params->HasField(TEXT("rotation")) || Params->HasField(TEXT("scale"));
	if (!bHasChange)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name, bone, location, rotation, or scale is required"));
	}

	if (Params->HasField(TEXT("bone")))
	{
		const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
		if (_AnimHandler::FindBoneIndex(Skeleton, BoneName) == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *BoneName)
				+ _AnimHandler::BoneSuggestion(Skeleton, BoneName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				BoneName,
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::SkeletonBoneNames(Skeleton),
					BoneName,
					5)));
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	FString SocketCode;
	if (!FUnrealMCPUtils::ApplySkeletalSocketFields(Socket, Skeleton, &RefSkeleton, Params, false, Error, &SocketCode))
	{
		return FUnrealMCPResult::Error(SocketCode.IsEmpty() ? TEXT("InvalidRequest") : SocketCode, Error);
	}

	if (!NewName.IsEmpty())
	{
		Socket->SocketName = *NewName;
	}
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = _AnimHandler::SocketToJson(Socket);
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetNumberField(TEXT("index"), Index);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonSetRetargetMode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
	const int32 BoneIndex = _AnimHandler::FindBoneIndex(Skeleton, BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *BoneName)
				+ _AnimHandler::BoneSuggestion(Skeleton, BoneName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				BoneName,
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::SkeletonBoneNames(Skeleton),
					BoneName,
					5)));
	}

	EBoneTranslationRetargetingMode::Type Mode = EBoneTranslationRetargetingMode::Animation;
	if (!_AnimHandler::ParseRetargetMode(FUnrealMCPUtils::GetStringParam(Params, TEXT("mode")), Mode, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bChildren = FUnrealMCPUtils::GetBoolParam(Params, TEXT("children"), false);
	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Skeleton->SetBoneTranslationRetargetingMode(BoneIndex, Mode, bChildren);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("bone"), Skeleton->GetReferenceSkeleton().GetBoneName(BoneIndex).ToString());
	Payload->SetStringField(TEXT("retarget_mode"), _AnimHandler::RetargetModeToString(Skeleton->GetBoneTranslationRetargetingMode(BoneIndex)));
	Payload->SetBoolField(TEXT("children"), bChildren);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMeshGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Materials;
	for (const FSkeletalMaterial& Material : Mesh->GetMaterials())
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("slot"), Material.MaterialSlotName.ToString());
		Json->SetStringField(TEXT("material"), FUnrealMCPUtils::AssetPathOrEmpty(Material.MaterialInterface));
		Materials.Add(MakeShared<FJsonValueObject>(Json));
	}

	TArray<TSharedPtr<FJsonValue>> MorphTargets;
	for (const FString& MorphName : Mesh->K2_GetAllMorphTargetNames())
	{
		MorphTargets.Add(MakeShared<FJsonValueString>(MorphName));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("name"), Mesh->GetName());
	Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetSkeleton()));
	Payload->SetStringField(TEXT("physics_asset"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetPhysicsAsset()));
	Payload->SetNumberField(TEXT("lod_count"), Mesh->GetLODNum());
	Payload->SetNumberField(TEXT("bone_count"), Mesh->GetRefSkeleton().GetNum());
	Payload->SetNumberField(TEXT("socket_count"), Mesh->GetMeshOnlySocketList().Num());
	Payload->SetArrayField(TEXT("materials"), Materials);
	Payload->SetArrayField(TEXT("morph_targets"), MorphTargets);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMeshListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<USkeletalMeshSocket*> Sockets = Mesh->GetMeshOnlySocketList();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetArrayField(TEXT("sockets"), _AnimHandler::SocketsToJson(Sockets));
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("sockets"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::SequenceToJson(Sequence));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceListNotifies(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequenceBase* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequenceBase>(Params, TEXT("NotAnimation"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = _AnimHandler::NotifiesToJson(Sequence);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("notifies"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceAddNotify(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequenceBase* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequenceBase>(Params, TEXT("NotAnimation"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	if (!Params->HasField(TEXT("time")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time is required"));
	}
	const float Time = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("time"), 0.0));
	const float Duration = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("duration"), 0.0));
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString Track = FUnrealMCPUtils::GetStringParam(Params, TEXT("track"));
	const bool bState = Duration > KINDA_SMALL_NUMBER;

	UClass* NotifyClass = nullptr;
	if (!ClassPath.IsEmpty())
	{
		NotifyClass = FUnrealMCPUtils::ResolveClass(ClassPath, Error);
		if (!NotifyClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(ClassPath, Error);
		}
		if (NotifyClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Notify class '%s' cannot be constructed"), *ClassPath));
		}
		const bool bNotify = NotifyClass->IsChildOf(UAnimNotify::StaticClass());
		const bool bNotifyState = NotifyClass->IsChildOf(UAnimNotifyState::StaticClass());
		if (!bNotify && !bNotifyState)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class must be an AnimNotify or AnimNotifyState"));
		}
		if (bNotify && bState)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration is only valid for an AnimNotifyState"));
		}
		if (bNotifyState && !bState)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration must be > 0 for an AnimNotifyState"));
		}
	}
	else if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name or class is required"));
	}

	if (!_AnimHandler::IsNotifyTimeValid(Sequence, Time, bState ? Duration : 0.f, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const int32 TrackIndex = _AnimHandler::EnsureNotifyTrack(Sequence, Track);
	FAnimNotifyEvent& NewEvent = Sequence->Notifies.AddDefaulted_GetRef();
	NewEvent.Guid = FGuid::NewGuid();
	NewEvent.NotifyName = NAME_None;
	NewEvent.Link(Sequence, Time);
	NewEvent.TriggerTimeOffset = GetTriggerTimeOffsetForType(Sequence->CalculateOffsetForNotify(Time));
	NewEvent.TrackIndex = TrackIndex;
	NewEvent.Notify = nullptr;
	NewEvent.NotifyStateClass = nullptr;

	if (NotifyClass && NotifyClass->IsChildOf(UAnimNotifyState::StaticClass()))
	{
		NewEvent.NotifyStateClass = NewObject<UAnimNotifyState>(Sequence, NotifyClass, NAME_None, RF_Transactional);
		NewEvent.NotifyName = Name.IsEmpty() ? FName(*NewEvent.NotifyStateClass->GetNotifyName()) : FName(*Name);
		NewEvent.SetDuration(Duration);
		NewEvent.EndLink.Link(Sequence, NewEvent.EndLink.GetTime());
	}
	else if (NotifyClass)
	{
		NewEvent.Notify = NewObject<UAnimNotify>(Sequence, NotifyClass, NAME_None, RF_Transactional);
		NewEvent.NotifyName = Name.IsEmpty() ? FName(*NewEvent.Notify->GetNotifyName()) : FName(*Name);
	}
	else
	{
		NewEvent.NotifyName = *Name;
		if (bState)
		{
			NewEvent.SetDuration(Duration);
			NewEvent.EndLink.Link(Sequence, NewEvent.EndLink.GetTime());
		}
	}

	const FGuid Guid = NewEvent.Guid;
	Sequence->RefreshCacheData();
	const int32 Index = _AnimHandler::FindNotifyByGuid(Sequence, Guid);
	if (Index == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(TEXT("NotifyCreateFailed"), TEXT("Failed to add notify"));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::NotifyToJson(Sequence, Index));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceRemoveNotify(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequenceBase* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequenceBase>(Params, TEXT("NotAnimation"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<int32> Indices;
	if (Params->HasField(TEXT("index")))
	{
		int32 Index = INDEX_NONE;
		FUnrealMCPResult IndexReadError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, Index, IndexReadError))
		{
			return IndexReadError;
		}
		if (!Sequence->Notifies.IsValidIndex(Index))
		{
			return _AnimHandler::NotifyIndexNotFound(Sequence, Index);
		}
		Indices.Add(Index);
	}
	else
	{
		const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index or name is required"));
		}
		const FName NotifyName(*Name);
		for (int32 Index = 0; Index < Sequence->Notifies.Num(); ++Index)
		{
			if (Sequence->Notifies[Index].NotifyName == NotifyName)
			{
				Indices.Add(Index);
			}
		}
		if (Indices.Num() == 0)
		{
			TArray<FString> NotifyNames;
			for (const FAnimNotifyEvent& Notify : Sequence->Notifies)
			{
				if (Notify.NotifyName != NAME_None)
				{
					NotifyNames.AddUnique(Notify.NotifyName.ToString());
				}
			}
			return FUnrealMCPUtils::NotFoundError(
				TEXT("NotifyNotFound"),
				TEXT("notify"),
				Name,
				FString::Printf(TEXT("Notify '%s' was not found"), *Name),
				NotifyNames);
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	for (int32 RemoveAt = Indices.Num() - 1; RemoveAt >= 0; --RemoveAt)
	{
		_AnimHandler::ReleaseNotifyObjects(Sequence->Notifies[Indices[RemoveAt]]);
		Sequence->Notifies.RemoveAt(Indices[RemoveAt]);
	}
	Sequence->RefreshCacheData();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetNumberField(TEXT("removed"), Indices.Num());
	Payload->SetNumberField(TEXT("count"), Sequence->Notifies.Num());
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceSetNotify(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequenceBase* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequenceBase>(Params, TEXT("NotAnimation"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 Index = INDEX_NONE;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	if (!Sequence->Notifies.IsValidIndex(Index))
	{
		return _AnimHandler::NotifyIndexNotFound(Sequence, Index);
	}

	const bool bTime = Params->HasField(TEXT("time"));
	const bool bDuration = Params->HasField(TEXT("duration"));
	const bool bName = Params->HasField(TEXT("name"));
	const bool bTrack = Params->HasField(TEXT("track"));
	if (!bTime && !bDuration && !bName && !bTrack)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time, duration, name, or track is required"));
	}

	FAnimNotifyEvent& Event = Sequence->Notifies[Index];
	const float Time = bTime ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("time"), Event.GetTime())) : Event.GetTime();
	const float Duration = bDuration ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("duration"), Event.GetDuration())) : Event.GetDuration();
	if (bDuration && Event.Notify && Duration > KINDA_SMALL_NUMBER)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration is only valid for an AnimNotifyState"));
	}
	if (!_AnimHandler::IsNotifyTimeValid(Sequence, Time, (Event.Notify && !bDuration) ? 0.f : Duration, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bName && FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name must be non-empty"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (!Event.Guid.IsValid())
	{
		Event.Guid = FGuid::NewGuid();
	}
	const FGuid Guid = Event.Guid;
	if (bTime)
	{
		Event.Link(Sequence, Time);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Sequence->CalculateOffsetForNotify(Time));
	}
	if (bDuration && !Event.Notify)
	{
		Event.SetDuration(Duration);
		Event.EndLink.Link(Sequence, Event.EndLink.GetTime());
	}
	if (bName)
	{
		Event.NotifyName = *FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	}
	if (bTrack)
	{
		Event.TrackIndex = _AnimHandler::EnsureNotifyTrack(Sequence, FUnrealMCPUtils::GetStringParam(Params, TEXT("track")));
	}

	Sequence->RefreshCacheData();
	const int32 NewIndex = _AnimHandler::FindNotifyByGuid(Sequence, Guid);
	if (NewIndex == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(TEXT("NotifyNotFound"), TEXT("Notify was lost while refreshing"));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::NotifyToJson(Sequence, NewIndex));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceListCurves(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<FName> CurveNames;
	UAnimationBlueprintLibrary::GetAnimationCurveNames(Sequence, ERawCurveTrackTypes::RCT_Float, CurveNames);
	TArray<TSharedPtr<FJsonValue>> AllCurves;
	for (const FName& CurveName : CurveNames)
	{
		AllCurves.Add(MakeShared<FJsonValueString>(CurveName.ToString()));
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Curves = FUnrealMCPUtils::PageJsonValues(AllCurves, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("curves"), Curves);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Curves.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Curves.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceGetCurve(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty() || !UAnimationBlueprintLibrary::DoesCurveExist(Sequence, *Name, ERawCurveTrackTypes::RCT_Float))
	{
		TArray<FName> CurveNames;
		UAnimationBlueprintLibrary::GetAnimationCurveNames(Sequence, ERawCurveTrackTypes::RCT_Float, CurveNames);
		TArray<FString> Names;
		for (const FName& CurveName : CurveNames)
		{
			Names.Add(CurveName.ToString());
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("CurveNotFound"),
			TEXT("float curve"),
			Name,
			FString::Printf(TEXT("Float curve '%s' was not found"), *Name),
			Names);
	}

	TArray<float> Times;
	TArray<float> Values;
	UAnimationBlueprintLibrary::GetFloatKeys(Sequence, *Name, Times, Values);
	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 200, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 Total = FMath::Min(Times.Num(), Values.Num());
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	TArray<TSharedPtr<FJsonValue>> TimeJson;
	TArray<TSharedPtr<FJsonValue>> ValueJson;
	for (int32 Index = Start; Index < End; ++Index)
	{
		TimeJson.Add(MakeShared<FJsonValueNumber>(Times[Index]));
		ValueJson.Add(MakeShared<FJsonValueNumber>(Values[Index]));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetArrayField(TEXT("times"), TimeJson);
	Payload->SetArrayField(TEXT("values"), ValueJson);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), TimeJson.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + TimeJson.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceSetCurve(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	USkeleton* Skeleton = Sequence->GetSkeleton();
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(TEXT("NoSkeleton"), TEXT("AnimSequence has no Skeleton"));
	}

	TArray<float> Times;
	TArray<float> Values;
	if (!_AnimHandler::ReadNumberArray(Params, TEXT("times"), Times, Error) || !_AnimHandler::ReadNumberArray(Params, TEXT("values"), Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Times.Num() != Values.Num())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("times and values must have the same length"));
	}

	struct FCurveKey
	{
		float Time = 0.f;
		float Value = 0.f;
		FCurveKey(float InTime, float InValue)
			: Time(InTime)
			, Value(InValue)
		{
		}
	};
	TArray<FCurveKey> Keys;
	Keys.Reserve(Times.Num());
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		if (!FMath::IsFinite(Times[Index]) || !FMath::IsFinite(Values[Index]))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve keys must be finite numbers"));
		}
		Keys.Add(FCurveKey(Times[Index], Values[Index]));
	}
	Keys.Sort([](const FCurveKey& A, const FCurveKey& B) { return A.Time < B.Time; });
	for (int32 Index = 1; Index < Keys.Num(); ++Index)
	{
		if (FMath::IsNearlyEqual(Keys[Index].Time, Keys[Index - 1].Time))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Duplicate curve time %.4f"), Keys[Index].Time));
		}
	}
	Times.Reset();
	Values.Reset();
	for (const FCurveKey& Key : Keys)
	{
		Times.Add(Key.Time);
		Values.Add(Key.Value);
	}

	const FName CurveName(*Name);
	const bool bNewCurveName = Skeleton->GetUIDByName(USkeleton::AnimCurveMappingName, CurveName) == SmartName::MaxUID;
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bNewCurveName && !FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (UAnimationBlueprintLibrary::DoesCurveExist(Sequence, CurveName, ERawCurveTrackTypes::RCT_Float))
	{
		UAnimationBlueprintLibrary::RemoveCurve(Sequence, CurveName, false);
	}
	UAnimationBlueprintLibrary::AddCurve(Sequence, CurveName, ERawCurveTrackTypes::RCT_Float, false);
	if (!UAnimationBlueprintLibrary::DoesCurveExist(Sequence, CurveName, ERawCurveTrackTypes::RCT_Float))
	{
		return FUnrealMCPResult::Error(TEXT("CurveFailed"), FString::Printf(TEXT("Failed to create float curve '%s'"), *Name));
	}
	if (Times.Num() > 0)
	{
		UAnimationBlueprintLibrary::AddFloatCurveKeys(Sequence, CurveName, Times, Values);
	}

	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	if (bNewCurveName && !FUnrealMCPUtils::CheckoutAndSave(Skeleton, bSave, Error))
	{
		return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
	}

	TArray<float> OutTimes;
	TArray<float> OutValues;
	UAnimationBlueprintLibrary::GetFloatKeys(Sequence, CurveName, OutTimes, OutValues);
	TArray<TSharedPtr<FJsonValue>> TimeJson;
	TArray<TSharedPtr<FJsonValue>> ValueJson;
	for (float Time : OutTimes)
	{
		TimeJson.Add(MakeShared<FJsonValueNumber>(Time));
	}
	for (float Value : OutValues)
	{
		ValueJson.Add(MakeShared<FJsonValueNumber>(Value));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("skeleton"), Skeleton->GetPathName());
	Payload->SetBoolField(TEXT("skeleton_updated"), bNewCurveName);
	Payload->SetArrayField(TEXT("times"), TimeJson);
	Payload->SetArrayField(TEXT("values"), ValueJson);
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bRate = Params->HasField(TEXT("rate_scale"));
	const bool bRootMotion = Params->HasField(TEXT("enable_root_motion"));
	const bool bLock = Params->HasField(TEXT("root_motion_lock"));
	if (!bRate && !bRootMotion && !bLock)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale, enable_root_motion, or root_motion_lock is required"));
	}

	const float RateScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("rate_scale"), Sequence->RateScale));
	if (bRate && (!FMath::IsFinite(RateScale) || FMath::IsNearlyZero(RateScale)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rate_scale must be a non-zero finite number"));
	}
	ERootMotionRootLock::Type Lock = Sequence->RootMotionRootLock;
	if (bLock && !_AnimHandler::ParseRootLock(FUnrealMCPUtils::GetStringParam(Params, TEXT("root_motion_lock")), Lock, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bRate)
	{
		UAnimationBlueprintLibrary::SetRateScale(Sequence, RateScale);
	}
	if (bRootMotion)
	{
		UAnimationBlueprintLibrary::SetRootMotionEnabled(Sequence, FUnrealMCPUtils::GetBoolParam(Params, TEXT("enable_root_motion"), false));
	}
	if (bLock)
	{
		UAnimationBlueprintLibrary::SetRootMotionLockType(Sequence, Lock);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::SequenceToJson(Sequence));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceListBoneTracks(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> AllTracks;
	for (const FName& TrackName : Sequence->GetAnimationTrackNames())
	{
		AllTracks.Add(MakeShared<FJsonValueString>(TrackName.ToString()));
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Tracks = FUnrealMCPUtils::PageJsonValues(AllTracks, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("tracks"), Tracks);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Tracks.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Tracks.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceGetBonePose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
	USkeleton* Skeleton = Sequence->GetSkeleton();
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(TEXT("NoSkeleton"), TEXT("AnimSequence has no Skeleton"));
	}
	if (_AnimHandler::FindBoneIndex(Skeleton, BoneName) == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *BoneName)
				+ _AnimHandler::BoneSuggestion(Skeleton, BoneName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				BoneName,
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::SkeletonBoneNames(Skeleton),
					BoneName,
					5)));
	}
	if (!Params->HasField(TEXT("time")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time is required"));
	}
	const float Time = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("time"), 0.0));
	const float Length = Sequence->GetPlayLength();
	if (Time < -KINDA_SMALL_NUMBER || Time > Length + KINDA_SMALL_NUMBER)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("time %.4f is outside the animation length %.4f"), Time, Length));
	}

	const bool bExtractRootMotion = FUnrealMCPUtils::GetBoolParam(Params, TEXT("extract_root_motion"), false);
	FTransform Pose = FTransform::Identity;
	UAnimationBlueprintLibrary::GetBonePoseForTime(Sequence, *BoneName, Time, bExtractRootMotion, Pose);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("bone"), BoneName);
	Payload->SetNumberField(TEXT("time"), Time);
	Payload->SetBoolField(TEXT("extract_root_motion"), bExtractRootMotion);
	Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Pose.GetLocation()));
	Payload->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Pose.Rotator()));
	Payload->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(Pose.GetScale3D()));
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_ref"), false))
	{
		const int32 BoneIndex = _AnimHandler::FindBoneIndex(Skeleton, BoneName);
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		if (BoneIndex != INDEX_NONE && RefSkeleton.GetRefBonePose().IsValidIndex(BoneIndex))
		{
			const FTransform& RefPose = RefSkeleton.GetRefBonePose()[BoneIndex];
			const FQuat DeltaRotation = Pose.GetRotation() * RefPose.GetRotation().Inverse();
			Payload->SetObjectField(TEXT("ref_location"), FUnrealMCPUtils::VectorToJson(RefPose.GetLocation()));
			Payload->SetObjectField(TEXT("ref_rotation"), FUnrealMCPUtils::RotatorToJson(RefPose.Rotator()));
			Payload->SetObjectField(TEXT("ref_scale"), FUnrealMCPUtils::VectorToJson(RefPose.GetScale3D()));
			Payload->SetObjectField(TEXT("delta_rotation"), FUnrealMCPUtils::RotatorToJson(DeltaRotation.Rotator()));
			Payload->SetNumberField(TEXT("delta_angle_deg"), FMath::RadiansToDegrees(DeltaRotation.GetAngle()));
		}
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceOffsetBoneRotation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 BoneIndex = INDEX_NONE;
	FString BoneName;
	if (!_AnimHandler::ResolveSequenceBone(Sequence, Params, BoneIndex, BoneName, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FRotator Rotation = FRotator::ZeroRotator;
	bool bPresent = false;
	if (!FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bPresent, Error) || !bPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), bPresent ? Error : TEXT("rotation is required"));
	}
	if (!FMath::IsFinite(Rotation.Pitch) || !FMath::IsFinite(Rotation.Yaw) || !FMath::IsFinite(Rotation.Roll))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rotation components must be finite numbers"));
	}

	const FQuat Delta = Rotation.Quaternion();
	const TArray<FName>& TrackNames = Sequence->GetAnimationTrackNames();
	const int32 ExistingIndex = TrackNames.IndexOfByKey(FName(*BoneName));
	int32 KeyCount = 0;
	if (ExistingIndex != INDEX_NONE)
	{
		KeyCount = Sequence->GetRawAnimationTrack(ExistingIndex).RotKeys.Num();
	}
	TSharedPtr<FJsonObject> RotationJson = FUnrealMCPUtils::RotatorToJson(Rotation);
	if (_AnimHandler::IsIdentityQuat(Delta))
	{
		return FUnrealMCPResult::Ok(_AnimHandler::BoneOffsetPayload(Sequence, BoneName, KeyCount, false, TEXT("rotation"), RotationJson));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FTransform RefPose = Sequence->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose()[BoneIndex];
	bool bTrackCreated = false;
	if (ExistingIndex == INDEX_NONE)
	{
		FRawAnimSequenceTrack Track;
		Track.PosKeys.Add(RefPose.GetTranslation());
		FQuat NewRotation = (RefPose.GetRotation() * Delta).GetNormalized();
		Track.RotKeys.Add(NewRotation);
		Track.ScaleKeys.Add(RefPose.GetScale3D());
		if (Sequence->AddNewRawTrack(*BoneName, &Track) == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(TEXT("BoneTrackFailed"), FString::Printf(TEXT("Failed to add a track for bone '%s'"), *BoneName));
		}
		bTrackCreated = true;
		KeyCount = 1;
	}
	else
	{
		FRawAnimSequenceTrack& Track = Sequence->GetRawAnimationTrack(ExistingIndex);
		if (Track.RotKeys.Num() == 0)
		{
			Track.RotKeys.Add(RefPose.GetRotation());
		}
		_AnimHandler::OffsetRotationKeys(Track.RotKeys, Delta);
		KeyCount = Track.RotKeys.Num();
	}

	Sequence->PostProcessSequence();
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::BoneOffsetPayload(Sequence, BoneName, KeyCount, bTrackCreated, TEXT("rotation"), RotationJson));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceOffsetBoneTranslation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 BoneIndex = INDEX_NONE;
	FString BoneName;
	if (!_AnimHandler::ResolveSequenceBone(Sequence, Params, BoneIndex, BoneName, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FVector Translation = FVector::ZeroVector;
	bool bPresent = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("translation"), Translation, bPresent, Error) || !bPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), bPresent ? Error : TEXT("translation is required"));
	}
	if (!FMath::IsFinite(Translation.X) || !FMath::IsFinite(Translation.Y) || !FMath::IsFinite(Translation.Z))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("translation components must be finite numbers"));
	}

	const TArray<FName>& TrackNames = Sequence->GetAnimationTrackNames();
	const int32 ExistingIndex = TrackNames.IndexOfByKey(FName(*BoneName));
	int32 KeyCount = 0;
	if (ExistingIndex != INDEX_NONE)
	{
		KeyCount = Sequence->GetRawAnimationTrack(ExistingIndex).PosKeys.Num();
	}
	TSharedPtr<FJsonObject> TranslationJson = FUnrealMCPUtils::VectorToJson(Translation);
	if (Translation.IsNearlyZero())
	{
		return FUnrealMCPResult::Ok(_AnimHandler::BoneOffsetPayload(Sequence, BoneName, KeyCount, false, TEXT("translation"), TranslationJson));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FTransform RefPose = Sequence->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose()[BoneIndex];
	bool bTrackCreated = false;
	if (ExistingIndex == INDEX_NONE)
	{
		FRawAnimSequenceTrack Track;
		Track.PosKeys.Add(RefPose.GetTranslation() + Translation);
		Track.RotKeys.Add(RefPose.GetRotation());
		Track.ScaleKeys.Add(RefPose.GetScale3D());
		if (Sequence->AddNewRawTrack(*BoneName, &Track) == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(TEXT("BoneTrackFailed"), FString::Printf(TEXT("Failed to add a track for bone '%s'"), *BoneName));
		}
		bTrackCreated = true;
		KeyCount = 1;
	}
	else
	{
		FRawAnimSequenceTrack& Track = Sequence->GetRawAnimationTrack(ExistingIndex);
		if (Track.PosKeys.Num() == 0)
		{
			Track.PosKeys.Add(RefPose.GetTranslation());
		}
		for (FVector& Key : Track.PosKeys)
		{
			Key += Translation;
		}
		KeyCount = Track.PosKeys.Num();
	}

	Sequence->PostProcessSequence();
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::BoneOffsetPayload(Sequence, BoneName, KeyCount, bTrackCreated, TEXT("translation"), TranslationJson));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceListSyncMarkers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Markers;
	for (int32 Index = 0; Index < Sequence->AuthoredSyncMarkers.Num(); ++Index)
	{
		const FAnimSyncMarker& Marker = Sequence->AuthoredSyncMarkers[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("name"), Marker.MarkerName.ToString());
		Json->SetNumberField(TEXT("time"), Marker.Time);
		Json->SetNumberField(TEXT("track_index"), Marker.TrackIndex);
		Json->SetStringField(TEXT("track"), _AnimHandler::NotifyTrackName(Sequence, Marker.TrackIndex));
		Markers.Add(MakeShared<FJsonValueObject>(Json));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("markers"), Markers);
	Payload->SetNumberField(TEXT("count"), Markers.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("markers"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceAddSyncMarker(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (!Params->HasField(TEXT("time")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time is required"));
	}
	const float Time = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("time"), 0.0));
	const float Length = Sequence->GetPlayLength();
	if (Time < -KINDA_SMALL_NUMBER || Time > Length + KINDA_SMALL_NUMBER)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("time %.4f is outside the animation length %.4f"), Time, Length));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const int32 CountBefore = Sequence->AuthoredSyncMarkers.Num();
	const int32 TrackIndex = _AnimHandler::EnsureNotifyTrack(Sequence, FUnrealMCPUtils::GetStringParam(Params, TEXT("track")));
	const FName TrackName = Sequence->AnimNotifyTracks[TrackIndex].TrackName;
	UAnimationBlueprintLibrary::AddAnimationSyncMarker(Sequence, *Name, Time, TrackName);
	if (Sequence->AuthoredSyncMarkers.Num() <= CountBefore)
	{
		return FUnrealMCPResult::Error(TEXT("MarkerCreateFailed"), FString::Printf(TEXT("Failed to add sync marker '%s'"), *Name));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetNumberField(TEXT("time"), Time);
	Payload->SetStringField(TEXT("track"), TrackName.ToString());
	Payload->SetNumberField(TEXT("count"), Sequence->AuthoredSyncMarkers.Num());
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceRemoveSyncMarker(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	const FName MarkerName(*Name);
	const int32 MatchCount = Sequence->AuthoredSyncMarkers.FilterByPredicate([&](const FAnimSyncMarker& Marker)
	{
		return Marker.MarkerName == MarkerName;
	}).Num();
	if (MatchCount == 0)
	{
		TArray<FString> MarkerNames;
		for (const FAnimSyncMarker& Marker : Sequence->AuthoredSyncMarkers)
		{
			MarkerNames.AddUnique(Marker.MarkerName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("MarkerNotFound"),
			FString::Printf(TEXT("Sync marker '%s' was not found"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("marker"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(MarkerNames, Name, 5)));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const int32 Removed = UAnimationBlueprintLibrary::RemoveAnimationSyncMarkersByName(Sequence, MarkerName);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetNumberField(TEXT("removed"), Removed);
	Payload->SetNumberField(TEXT("count"), Sequence->AuthoredSyncMarkers.Num());
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSequenceSetAdditive(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimSequence* Sequence = FUnrealMCPUtils::LoadExactAsset<UAnimSequence>(Params, TEXT("NotAnimSequence"), Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bType = Params->HasField(TEXT("additive_type"));
	const bool bBase = Params->HasField(TEXT("base_pose"));
	if (!bType && !bBase)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("additive_type or base_pose is required"));
	}

	EAdditiveAnimationType AdditiveType = Sequence->AdditiveAnimType;
	if (bType && !_AnimHandler::ParseAdditiveType(FUnrealMCPUtils::GetStringParam(Params, TEXT("additive_type")), AdditiveType, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	EAdditiveBasePoseType BasePose = Sequence->RefPoseType;
	if (bBase && !_AnimHandler::ParseAdditiveBasePose(FUnrealMCPUtils::GetStringParam(Params, TEXT("base_pose")), BasePose, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UAnimSequence* BaseAnimation = Sequence->RefPoseSeq;
	int32 FrameIndex = Sequence->RefFrameIndex;
	if (bBase && (BasePose == ABPT_AnimScaled || BasePose == ABPT_AnimFrame))
	{
		const FString BasePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("base_animation"));
		if (BasePath.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("base_animation is required"));
		}
		FString LoadError;
		BaseAnimation = FUnrealMCPUtils::LoadAssetOfClass<UAnimSequence>(BasePath, LoadError);
		if (!BaseAnimation)
		{
			return FUnrealMCPResult::Error(TEXT("AnimSequenceNotFound"), LoadError);
		}
		USkeleton* Skeleton = Sequence->GetSkeleton();
		if (!Skeleton || !BaseAnimation->GetSkeleton() || !BaseAnimation->GetSkeleton()->IsCompatible(Skeleton))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleSkeleton"), FString::Printf(TEXT("Animation '%s' is not compatible with this Skeleton"), *BasePath));
		}
		if (BasePose == ABPT_AnimFrame)
		{
			if (!Params->HasField(TEXT("frame_index")))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("frame_index is required"));
			}
			const int32 FrameCount = FMath::Max(BaseAnimation->GetNumberOfFrames(), 1);
			FUnrealMCPResult FrameError;
			if (!FUnrealMCPUtils::ReadIntRange(
					Params, TEXT("frame_index"), 0, 0, FrameCount - 1, FrameIndex, FrameError))
			{
				return FrameError;
			}
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bType)
	{
		UAnimationBlueprintLibrary::SetAdditiveAnimationType(Sequence, AdditiveType);
	}
	if (bBase)
	{
		UAnimationBlueprintLibrary::SetAdditiveBasePoseType(Sequence, BasePose);
		if (BasePose == ABPT_AnimScaled || BasePose == ABPT_AnimFrame)
		{
			Sequence->RefPoseSeq = BaseAnimation;
			if (BasePose == ABPT_AnimFrame)
			{
				Sequence->RefFrameIndex = FrameIndex;
			}
		}
	}
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _AnimHandler::AdditiveToJson(Sequence));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::MontageToJson(Montage));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageListSections(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Sections;
	for (int32 Index = 0; Index < Montage->CompositeSections.Num(); ++Index)
	{
		Sections.Add(MakeShared<FJsonValueObject>(_AnimHandler::SectionToJson(Montage, Index)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	Payload->SetArrayField(TEXT("sections"), Sections);
	Payload->SetNumberField(TEXT("count"), Sections.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("sections"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageSetSection(const TSharedPtr<FJsonObject>& Params) const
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

	const bool bStart = Params->HasField(TEXT("start_time"));
	const bool bNext = Params->HasField(TEXT("next_section"));
	const bool bSlot = Params->HasField(TEXT("slot"));
	int32 Index = Montage->GetSectionIndex(*Name);
	if (Index == INDEX_NONE && !bStart)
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
	if (Index != INDEX_NONE && !bStart && !bNext && !bSlot)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start_time, next_section, or slot is required"));
	}

	const float Length = Montage->GetPlayLength();
	const float StartTime = bStart ? static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("start_time"), 0.0)) : 0.f;
	if (bStart && (StartTime < -KINDA_SMALL_NUMBER || StartTime > Length + KINDA_SMALL_NUMBER))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("start_time %.4f is outside the montage length %.4f"), StartTime, Length));
	}

	const FString NextName = FUnrealMCPUtils::GetStringParam(Params, TEXT("next_section"));
	if (bNext && !NextName.IsEmpty() && Montage->GetSectionIndex(*NextName) == INDEX_NONE && !NextName.Equals(Name, ESearchCase::IgnoreCase))
	{
		TArray<FString> SectionNames;
		_AnimHandler::CollectSectionNames(Montage, SectionNames);
		return FUnrealMCPResult::Error(
			TEXT("SectionNotFound"),
			FString::Printf(TEXT("Next section '%s' was not found"), *NextName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("section"),
				NextName,
				FUnrealMCPUtils::SuggestNameMatches(SectionNames, NextName, 5)));
	}

	int32 SlotIndex = INDEX_NONE;
	if (bSlot)
	{
		const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
		SlotIndex = _AnimHandler::FindSlotIndex(Montage, SlotName);
		if (SlotIndex == INDEX_NONE)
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
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (Index == INDEX_NONE)
	{
		Index = Montage->AddAnimCompositeSection(*Name, StartTime);
		if (Index == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(TEXT("SectionExists"), FString::Printf(TEXT("Failed to add section '%s'"), *Name));
		}
	}
	else if (bStart)
	{
		Montage->CompositeSections[Index].SetTime(StartTime);
	}
	if (bNext)
	{
		Montage->CompositeSections[Index].NextSectionName = NextName.IsEmpty() ? NAME_None : FName(*NextName);
	}
	if (bSlot)
	{
		Montage->CompositeSections[Index].ChangeSlotIndex(SlotIndex);
	}
	Montage->RefreshCacheData();
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, _AnimHandler::SectionToJson(Montage, Index));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageListSegments(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 MaxSegments = 2000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_segments"), 2000, 1, 100000, MaxSegments, ParamReadError0))
	{
		return ParamReadError0;
	}
	TArray<TSharedPtr<FJsonValue>> Slots;
	int32 SegmentsTotal = 0;
	int32 SegmentsReturned = 0;
	int32 Budget = MaxSegments;
	bool bSegmentsTruncated = false;
	for (const FSlotAnimationTrack& Slot : Montage->SlotAnimTracks)
	{
		const int32 SlotTotal = Slot.AnimTrack.AnimSegments.Num();
		const int32 Take = FMath::Min(SlotTotal, Budget);
		SegmentsTotal += SlotTotal;
		SegmentsReturned += Take;
		Budget -= Take;
		const bool bSlotTruncated = Take < SlotTotal;
		bSegmentsTruncated |= bSlotTruncated;

		TArray<TSharedPtr<FJsonValue>> Segments;
		for (int32 Index = 0; Index < Take; ++Index)
		{
			const FAnimSegment& Segment = Slot.AnimTrack.AnimSegments[Index];
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("index"), Index);
			Json->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Segment.AnimReference));
			Json->SetNumberField(TEXT("start_pos"), Segment.StartPos);
			Json->SetNumberField(TEXT("anim_start"), Segment.AnimStartTime);
			Json->SetNumberField(TEXT("anim_end"), Segment.AnimEndTime);
			Json->SetNumberField(TEXT("play_rate"), Segment.AnimPlayRate);
			Json->SetNumberField(TEXT("loop_count"), Segment.LoopingCount);
			Segments.Add(MakeShared<FJsonValueObject>(Json));
		}

		TSharedPtr<FJsonObject> SlotJson = MakeShared<FJsonObject>();
		SlotJson->SetStringField(TEXT("slot"), Slot.SlotName.ToString());
		SlotJson->SetStringField(TEXT("group"), _AnimHandler::SlotGroupName(Montage, Slot.SlotName));
		SlotJson->SetArrayField(TEXT("segments"), Segments);
		SlotJson->SetNumberField(TEXT("segments_total"), SlotTotal);
		SlotJson->SetNumberField(TEXT("segments_returned"), Take);
		SlotJson->SetBoolField(TEXT("segments_truncated"), bSlotTruncated);
		Slots.Add(MakeShared<FJsonValueObject>(SlotJson));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	Payload->SetArrayField(TEXT("slots"), Slots);
	Payload->SetNumberField(TEXT("slots_total"), Slots.Num());
	Payload->SetNumberField(TEXT("segments_total"), SegmentsTotal);
	Payload->SetNumberField(TEXT("segments_returned"), SegmentsReturned);
	Payload->SetBoolField(TEXT("segments_truncated"), bSegmentsTruncated);
	Payload->SetNumberField(TEXT("max_segments"), MaxSegments);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageSetSegment(const TSharedPtr<FJsonObject>& Params) const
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

	FAnimSegment& Segment = Slot.AnimTrack.AnimSegments[Index];
	UAnimSequenceBase* NewAnimation = nullptr;
	if (bAnimation)
	{
		const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
		NewAnimation = _AnimHandler::LoadComposableAnimation(AnimationPath, Montage->GetSkeleton(), Code, Error);
		if (!NewAnimation)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		FAnimTrack Trial = Slot.AnimTrack;
		Trial.AnimSegments[Index].AnimReference = NewAnimation;
		if (!Trial.IsValidToAdd(NewAnimation))
		{
			return FUnrealMCPResult::Error(TEXT("IncompatibleAnimation"), FString::Printf(TEXT("Animation '%s' cannot be added to slot '%s'"), *AnimationPath, *SlotName));
		}
		if (_AnimHandler::ReferencesOwner(Montage, NewAnimation))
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

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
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

	_AnimHandler::RefreshMontageStructure(Montage);

	TSharedPtr<FJsonObject> Payload = _AnimHandler::SegmentToJson(Montage->SlotAnimTracks[SlotIndex].AnimTrack.AnimSegments[Index], Index, SlotName);
	Payload->SetStringField(TEXT("path"), Montage->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleMontageSetBlend(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimMontage* Montage = FUnrealMCPUtils::LoadExactAsset<UAnimMontage>(Params, TEXT("NotAnimMontage"), Code, Error);
	if (!Montage)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bInTime = Params->HasField(TEXT("blend_in_time"));
	const bool bOutTime = Params->HasField(TEXT("blend_out_time"));
	const bool bInOption = Params->HasField(TEXT("blend_in_option"));
	const bool bOutOption = Params->HasField(TEXT("blend_out_option"));
	const bool bInCurve = Params->HasField(TEXT("blend_in_curve"));
	const bool bOutCurve = Params->HasField(TEXT("blend_out_curve"));
	const bool bTrigger = Params->HasField(TEXT("blend_out_trigger_time"));
	if (!bInTime && !bOutTime && !bInOption && !bOutOption && !bInCurve && !bOutCurve && !bTrigger)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("A blend field is required"));
	}

	const float InTime = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("blend_in_time"), Montage->BlendIn.GetBlendTime()));
	const float OutTime = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("blend_out_time"), Montage->BlendOut.GetBlendTime()));
	if ((bInTime && InTime < 0.f) || (bOutTime && OutTime < 0.f))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("blend times must be >= 0"));
	}

	EAlphaBlendOption InOption = Montage->BlendIn.GetBlendOption();
	EAlphaBlendOption OutOption = Montage->BlendOut.GetBlendOption();
	if ((bInOption && !FUnrealMCPUtils::ParseBlendOption(FUnrealMCPUtils::GetStringParam(Params, TEXT("blend_in_option")), InOption, Error))
		|| (bOutOption && !FUnrealMCPUtils::ParseBlendOption(FUnrealMCPUtils::GetStringParam(Params, TEXT("blend_out_option")), OutOption, Error)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UCurveFloat* InCurve = Montage->BlendIn.GetCustomCurve();
	UCurveFloat* OutCurve = Montage->BlendOut.GetCustomCurve();
	if (bInCurve)
	{
		const FString CurvePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("blend_in_curve"));
		if (CurvePath.IsEmpty())
		{
			InCurve = nullptr;
		}
		else
		{
			FString CurveError;
			InCurve = FUnrealMCPUtils::LoadAssetOfClass<UCurveFloat>(CurvePath, CurveError);
			if (!InCurve)
			{
				return FUnrealMCPResult::Error(TEXT("CurveNotFound"), CurveError);
			}
		}
	}
	if (bOutCurve)
	{
		const FString CurvePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("blend_out_curve"));
		if (CurvePath.IsEmpty())
		{
			OutCurve = nullptr;
		}
		else
		{
			FString CurveError;
			OutCurve = FUnrealMCPUtils::LoadAssetOfClass<UCurveFloat>(CurvePath, CurveError);
			if (!OutCurve)
			{
				return FUnrealMCPResult::Error(TEXT("CurveNotFound"), CurveError);
			}
		}
	}

	if (bInCurve && InOption != EAlphaBlendOption::Custom)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("blend_in_curve requires blend_in_option custom"));
	}
	if (bOutCurve && OutOption != EAlphaBlendOption::Custom)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("blend_out_curve requires blend_out_option custom"));
	}
	if (InOption == EAlphaBlendOption::Custom && !InCurve)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("custom blend in requires blend_in_curve"));
	}
	if (OutOption == EAlphaBlendOption::Custom && !OutCurve)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("custom blend out requires blend_out_curve"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Montage, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bInTime)
	{
		Montage->BlendIn.SetBlendTime(InTime);
	}
	if (bOutTime)
	{
		Montage->BlendOut.SetBlendTime(OutTime);
	}
	if (bInOption)
	{
		Montage->BlendIn.SetBlendOption(InOption);
	}
	if (bOutOption)
	{
		Montage->BlendOut.SetBlendOption(OutOption);
	}
	if (bInCurve)
	{
		Montage->BlendIn.SetCustomCurve(InCurve);
	}
	if (bOutCurve)
	{
		Montage->BlendOut.SetCustomCurve(OutCurve);
	}
	if (bTrigger)
	{
		Montage->BlendOutTriggerTime = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("blend_out_trigger_time"), Montage->BlendOutTriggerTime));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Montage, Params, _AnimHandler::MontageToJson(Montage));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListSlots(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Groups;
	int32 SlotsTotal = 0;
	for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
	{
		TArray<TSharedPtr<FJsonValue>> Slots;
		for (const FName& SlotName : Group.SlotNames)
		{
			Slots.Add(MakeShared<FJsonValueString>(SlotName.ToString()));
		}
		TSharedPtr<FJsonObject> GroupJson = MakeShared<FJsonObject>();
		GroupJson->SetNumberField(TEXT("index"), Groups.Num());
		GroupJson->SetStringField(TEXT("group"), Group.GroupName.ToString());
		GroupJson->SetArrayField(TEXT("slots"), Slots);
		GroupJson->SetNumberField(TEXT("slots_total"), Slots.Num());
		Groups.Add(MakeShared<FJsonValueObject>(GroupJson));
		SlotsTotal += Slots.Num();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetArrayField(TEXT("groups"), Groups);
	Payload->SetNumberField(TEXT("count"), Groups.Num());
	Payload->SetNumberField(TEXT("groups_total"), Groups.Num());
	Payload->SetNumberField(TEXT("slots_total"), SlotsTotal);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonSetPreviewMesh(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString MeshPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("mesh")).TrimStartAndEnd();
	USkeletalMesh* Mesh = nullptr;
	if (!MeshPath.IsEmpty())
	{
		UObject* MeshObject = FUnrealMCPUtils::LoadAsset(MeshPath, Error);
		Mesh = Cast<USkeletalMesh>(MeshObject);
		if (!MeshObject)
		{
			return _AnimHandler::AssetNotFoundResult(TEXT("MeshNotFound"), MeshPath, Error);
		}
		if (!Mesh)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), FString::Printf(TEXT("Asset '%s' is not a Skeletal Mesh"), *MeshPath));
		}
		if (!Skeleton->IsCompatibleMesh(Mesh))
		{
			return FUnrealMCPResult::Error(TEXT("MeshIncompatible"), TEXT("Preview mesh is not compatible with the target skeleton"));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("preview_mesh"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh));
	if (Skeleton->GetPreviewMesh() == Mesh)
	{
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->SetPreviewMesh(Mesh, true);
	Skeleton->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	FName GroupName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error) || !_AnimHandler::ReadSlotGroup(Params, false, GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Skeleton->ContainsSlotName(SlotName))
	{
		return FUnrealMCPResult::Error(TEXT("SlotExists"), FString::Printf(TEXT("Slot '%s' already exists"), *SlotName.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->SetSlotGroupName(SlotName, GroupName);
	Skeleton->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, _AnimHandler::SlotPayload(Skeleton, SlotName));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Skeleton->ContainsSlotName(SlotName))
	{
		TArray<FString> SlotCandidates;
		for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
		{
			for (const FName& Slot : Group.SlotNames)
			{
				SlotCandidates.AddUnique(Slot.ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Slot '%s' was not found"), *SlotName.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("slot"),
				SlotName.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					SlotCandidates,
					SlotName.ToString(),
					5)));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RemoveSlotName(SlotName);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("slot"), SlotName.ToString());
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRenameSlot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	FName NewName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error) || !_AnimHandler::ReadRequiredName(Params, TEXT("new_name"), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Skeleton->ContainsSlotName(SlotName))
	{
		TArray<FString> SlotCandidates;
		for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
		{
			for (const FName& Slot : Group.SlotNames)
			{
				SlotCandidates.AddUnique(Slot.ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Slot '%s' was not found"), *SlotName.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("slot"),
				SlotName.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					SlotCandidates,
					SlotName.ToString(),
					5)));
	}
	if (SlotName == NewName)
	{
		return FUnrealMCPResult::Ok(_AnimHandler::SlotPayload(Skeleton, SlotName));
	}
	if (Skeleton->ContainsSlotName(NewName))
	{
		return FUnrealMCPResult::Error(TEXT("SlotExists"), FString::Printf(TEXT("Slot '%s' already exists"), *NewName.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RenameSlotName(SlotName, NewName);
	Skeleton->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, _AnimHandler::SlotPayload(Skeleton, NewName));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonSetSlotGroup(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName SlotName;
	FName GroupName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("slot"), SlotName, Error) || !_AnimHandler::ReadSlotGroup(Params, true, GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Skeleton->ContainsSlotName(SlotName))
	{
		TArray<FString> SlotCandidates;
		for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
		{
			for (const FName& Slot : Group.SlotNames)
			{
				SlotCandidates.AddUnique(Slot.ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("SlotNotFound"),
			FString::Printf(TEXT("Slot '%s' was not found"), *SlotName.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("slot"),
				SlotName.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					SlotCandidates,
					SlotName.ToString(),
					5)));
	}
	if (Skeleton->GetSlotGroupName(SlotName) == GroupName)
	{
		return FUnrealMCPResult::Ok(_AnimHandler::SlotPayload(Skeleton, SlotName));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->SetSlotGroupName(SlotName, GroupName);
	Skeleton->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, _AnimHandler::SlotPayload(Skeleton, SlotName));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddSlotGroup(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName GroupName;
	if (!_AnimHandler::ReadSlotGroup(Params, true, GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Skeleton->FindAnimSlotGroup(GroupName))
	{
		return FUnrealMCPResult::Error(TEXT("GroupExists"), FString::Printf(TEXT("Slot group '%s' already exists"), *GroupName.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Skeleton->AddSlotGroupName(GroupName))
	{
		return FUnrealMCPResult::Error(TEXT("GroupExists"), FString::Printf(TEXT("Slot group '%s' already exists"), *GroupName.ToString()));
	}
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("group"), GroupName.ToString());
	Payload->SetArrayField(TEXT("slots"), TArray<TSharedPtr<FJsonValue>>());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveSlotGroup(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName GroupName;
	if (!_AnimHandler::ReadSlotGroup(Params, true, GroupName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (GroupName == FAnimSlotGroup::DefaultGroupName)
	{
		return FUnrealMCPResult::Error(TEXT("GroupRequired"), TEXT("DefaultGroup cannot be removed"));
	}
	const FAnimSlotGroup* Group = Skeleton->FindAnimSlotGroup(GroupName);
	if (!Group)
	{
		return FUnrealMCPResult::Error(TEXT("GroupNotFound"), FString::Printf(TEXT("Slot group '%s' was not found"), *GroupName.ToString()));
	}

	const TArray<FName> RemovedSlots = Group->SlotNames;
	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RemoveSlotGroup(GroupName);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("group"), GroupName.ToString());
	Payload->SetArrayField(TEXT("slots"), _AnimHandler::NameArrayToJson(RemovedSlots));
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListVirtualBones(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Bones;
	for (const FVirtualBone& Bone : Skeleton->GetVirtualBones())
	{
		Bones.Add(MakeShared<FJsonValueObject>(_AnimHandler::VirtualBoneToJson(Bone)));
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("virtual_bones"), Bones, Params));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddVirtualBone(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Source;
	FName Target;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("source"), Source, Error) || !_AnimHandler::ReadRequiredName(Params, TEXT("target"), Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Source == Target)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("source and target must be different bones"));
	}
	if (_AnimHandler::FindBoneIndex(Skeleton, Source.ToString()) == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *Source.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				Source.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::SkeletonBoneNames(Skeleton),
					Source.ToString(),
					5)));
	}
	if (_AnimHandler::FindBoneIndex(Skeleton, Target.ToString()) == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *Target.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				Target.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::SkeletonBoneNames(Skeleton),
					Target.ToString(),
					5)));
	}
	if (_AnimHandler::VirtualBonePairExists(Skeleton, Source, Target))
	{
		return FUnrealMCPResult::Error(TEXT("VirtualBoneExists"), FString::Printf(TEXT("Virtual bone from '%s' to '%s' already exists"), *Source.ToString(), *Target.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FName NewName;
	if (!Skeleton->AddNewVirtualBone(Source, Target, NewName))
	{
		return FUnrealMCPResult::Error(TEXT("VirtualBoneExists"), FString::Printf(TEXT("Virtual bone from '%s' to '%s' already exists"), *Source.ToString(), *Target.ToString()));
	}
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	if (const FVirtualBone* Bone = _AnimHandler::FindVirtualBone(Skeleton, NewName))
	{
		Payload = _AnimHandler::VirtualBoneToJson(*Bone);
	}
	else
	{
		Payload->SetStringField(TEXT("name"), NewName.ToString());
		Payload->SetStringField(TEXT("source"), Source.ToString());
		Payload->SetStringField(TEXT("target"), Target.ToString());
	}
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveVirtualBone(const TSharedPtr<FJsonObject>& Params) const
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
	if (!_AnimHandler::FindVirtualBone(Skeleton, Name))
	{
		return FUnrealMCPResult::Error(TEXT("VirtualBoneNotFound"), FString::Printf(TEXT("Virtual bone '%s' was not found"), *Name.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TArray<FName> Names;
	Names.Add(Name);
	Skeleton->RemoveVirtualBones(Names);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRenameVirtualBone(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	FName NewName;
	if (!_AnimHandler::ReadRequiredName(Params, TEXT("name"), Name, Error) || !_AnimHandler::ReadRequiredName(Params, TEXT("new_name"), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FVirtualBone* Bone = _AnimHandler::FindVirtualBone(Skeleton, Name);
	if (!Bone)
	{
		return FUnrealMCPResult::Error(TEXT("VirtualBoneNotFound"), FString::Printf(TEXT("Virtual bone '%s' was not found"), *Name.ToString()));
	}
	if (Name == NewName)
	{
		TSharedPtr<FJsonObject> Payload = _AnimHandler::VirtualBoneToJson(*Bone);
		Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}
	if (_AnimHandler::FindBoneIndex(Skeleton, NewName.ToString()) != INDEX_NONE || _AnimHandler::FindVirtualBone(Skeleton, NewName))
	{
		return FUnrealMCPResult::Error(TEXT("BoneExists"), FString::Printf(TEXT("Bone '%s' already exists"), *NewName.ToString()));
	}

	const FString SourceName = Bone->SourceBoneName.ToString();
	const FString TargetName = Bone->TargetBoneName.ToString();
	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Skeleton->RenameVirtualBone(Name, NewName);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	if (const FVirtualBone* Renamed = _AnimHandler::FindVirtualBone(Skeleton, NewName))
	{
		Payload = _AnimHandler::VirtualBoneToJson(*Renamed);
	}
	else
	{
		Payload->SetStringField(TEXT("name"), NewName.ToString());
		Payload->SetStringField(TEXT("source"), SourceName);
		Payload->SetStringField(TEXT("target"), TargetName);
	}
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListCurves(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<FName> Names;
	_AnimHandler::CollectCurveNames(Skeleton, Names);
	TArray<TSharedPtr<FJsonValue>> Curves;
	for (const FName& Name : Names)
	{
		Curves.Add(MakeShared<FJsonValueObject>(_AnimHandler::SkeletonCurveToJson(Skeleton, Name)));
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("curves"), Curves, Params));
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonAddCurve(const TSharedPtr<FJsonObject>& Params) const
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
	if (Skeleton->GetUIDByName(USkeleton::AnimCurveMappingName, Name) != SmartName::MaxUID)
	{
		return FUnrealMCPResult::Error(TEXT("CurveExists"), FString::Printf(TEXT("Curve '%s' already exists"), *Name.ToString()));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FSmartName AddedName;
	if (!Skeleton->AddSmartNameAndModify(USkeleton::AnimCurveMappingName, Name, AddedName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Failed to add curve '%s'"), *Name.ToString()));
	}
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = _AnimHandler::SkeletonCurveToJson(Skeleton, Name);
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonRemoveCurve(const TSharedPtr<FJsonObject>& Params) const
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
	if (Skeleton->GetUIDByName(USkeleton::AnimCurveMappingName, Name) == SmartName::MaxUID)
	{
		TArray<FName> CurveNames;
		_AnimHandler::CollectCurveNames(Skeleton, CurveNames);
		TArray<FString> Names;
		for (const FName& CurveName : CurveNames)
		{
			Names.Add(CurveName.ToString());
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("CurveNotFound"),
			TEXT("curve"),
			Name.ToString(),
			FString::Printf(TEXT("Curve '%s' was not found"), *Name.ToString()),
			Names);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Skeleton, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TArray<FName> Names;
	Names.Add(Name);
	Skeleton->RemoveSmartnamesAndModify(USkeleton::AnimCurveMappingName, Names);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Skeleton, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimHandler::HandleSkeletonListNotifies(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeleton* Skeleton = FUnrealMCPUtils::LoadExactAsset<USkeleton>(Params, TEXT("NotSkeleton"), Code, Error);
	if (!Skeleton)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimHandler::NamedListPayload(Skeleton, TEXT("notifies"), _AnimHandler::NameArrayToJson(Skeleton->AnimationNotifies), Params));
}
