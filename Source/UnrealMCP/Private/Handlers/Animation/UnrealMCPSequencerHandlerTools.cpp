// Methods split out of UnrealMCPSequencerHandler.cpp as an independent translation unit.
#include "Handlers/Animation/UnrealMCPSequencerHandler.h"

#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "MovieSceneObjectBindingID.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneColorSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneLevelVisibilitySection.h"
#include "Sections/MovieSceneParameterSection.h"
#include "Sections/MovieSceneSlomoSection.h"
#include "Sections/MovieSceneVectorSection.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneColorTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneLevelVisibilityTrack.h"
#include "Tracks/MovieSceneMaterialParameterCollectionTrack.h"
#include "Tracks/MovieSceneMaterialTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Tracks/MovieSceneSlomoTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "Components/ActorComponent.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ILevelSequenceModule.h"
#include "IMovieSceneObjectSpawner.h"
#include "ISequencer.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelEditorSequencerIntegration.h"
#include "LevelSequence.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneEventUtils.h"
#include "MovieSceneSequenceEditor.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Sections/MovieSceneFadeSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "Sound/SoundBase.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Tracks/MovieSceneFadeTrack.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Tracks/MovieSceneVisibilityTrack.h"
#include "UObject/Package.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Animation/UnrealMCPSequencerHandlerShared.h"

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	ULevelSequence* Sequence = NewObject<ULevelSequence>(Package, *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Level Sequence"));
	}
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		FUnrealMCPUtils::DiscardNewAsset(Sequence);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to initialize MovieScene"));
	}
	FUnrealMCPUtils::SetInclusivePlaybackRange(MovieScene, 0.0, 5.0);
	FUnrealMCPUtils::RegisterCreatedAsset(Sequence);
	return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, _SequencerHandler::InfoJson(Sequence), true);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_SequencerHandler::InfoJson(Sequence));
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetPlayback(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FFrameRate Rate;
	bool bHasRate = false;
	const FUnrealMCPStatus RateStatus = _SequencerHandler::ParseDisplayRate(Params, Rate, bHasRate);
	if (!RateStatus.bOk)
	{
		return _SequencerHandler::FromStatus(RateStatus);
	}
	double Start = 0.0;
	double End = 0.0;
	bool bHasStart = false;
	bool bHasEnd = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("start"), bHasStart, Start, Error) || !_SequencerHandler::ReadOptionalNumber(Params, TEXT("end"), bHasEnd, End, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasRate && !bHasStart && !bHasEnd)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("display_rate, start, or end is required"));
	}
	double CurrentStart = 0.0;
	double CurrentEnd = 0.0;
	FUnrealMCPUtils::ReadPlaybackRange(MovieScene, CurrentStart, CurrentEnd);
	if (!bHasStart)
	{
		Start = CurrentStart;
	}
	if (!bHasEnd)
	{
		End = CurrentEnd;
	}
	if (bHasStart || bHasEnd)
	{
		const FUnrealMCPStatus RangeStatus = FUnrealMCPUtils::ValidateInclusiveRange(MovieScene, Start, End);
		if (!RangeStatus.bOk)
		{
			return _SequencerHandler::FromStatus(RangeStatus);
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Sequence);
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	if (bHasRate)
	{
		MovieScene->SetDisplayRate(Rate);
	}
	if (bHasStart || bHasEnd)
	{
		FUnrealMCPUtils::SetInclusivePlaybackRange(MovieScene, Start, End);
	}
	return _SequencerHandler::FinishWrite(Sequence, Params, _SequencerHandler::InfoJson(Sequence));
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListBindings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("binding_fields"), _SequencerHandler::BindingFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	const int32 PossessableCount = MovieScene->GetPossessableCount();
	const int32 Total = PossessableCount + MovieScene->GetSpawnableCount();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	const bool bNeedChildren = Fields.Matches(TEXT("children"));
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = Started + MaxSeconds;
	_SequencerHandler::ChildMap ChildMap;
	if (bNeedChildren)
	{
		ChildMap = _SequencerHandler::BuildChildMap(MovieScene);
	}
	const _SequencerHandler::ChildMap* ChildMapPtr = bNeedChildren ? &ChildMap : nullptr;
	TArray<TSharedPtr<FJsonValue>> Bindings;
	bool bScanStopped = false;
	bool bCancelled = false;
	for (int32 Index = Start; Index < End; ++Index)
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			bScanStopped = true;
			break;
		}
		if (FUnrealMCPUtils::ConsumeCancelRequest())
		{
			bScanStopped = true;
			bCancelled = true;
			break;
		}
		if (Index < PossessableCount)
		{
			Bindings.Add(MakeShared<FJsonValueObject>(
				_SequencerHandler::PossessableJson(MovieScene, MovieScene->GetPossessable(Index), &Fields, ChildMapPtr)));
		}
		else
		{
			Bindings.Add(MakeShared<FJsonValueObject>(
				_SequencerHandler::SpawnableJson(MovieScene, MovieScene->GetSpawnable(Index - PossessableCount), &Fields, ChildMapPtr)));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("bindings"), Bindings);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Bindings.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Bindings.Num() < Total || bScanStopped);
	Payload->SetBoolField(TEXT("total_exact"), true);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanStopped);
	Payload->SetStringField(TEXT("stopped_reason"), bCancelled ? TEXT("cancelled") : (bScanStopped ? TEXT("time") : FString()));
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddPossessable(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UWorld* World = FUnrealMCPUtils::GetEditorWorld(Error);
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), Error);
	}
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (_SequencerHandler::ActorAlreadyBound(Sequence, World, Actor))
	{
		return FUnrealMCPResult::Error(TEXT("BindingExists"), FString::Printf(TEXT("Actor '%s' is already bound"), *Actor->GetName()));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Sequence);
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	const FGuid Guid = MovieScene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
	if (!Guid.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Actor '%s' cannot be possessed"), *Actor->GetName()));
	}
	Sequence->BindPossessableObject(Guid, *Actor, World);
	FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Guid);
	TSharedPtr<FJsonObject> Payload = Possessable ? _SequencerHandler::PossessableJson(MovieScene, *Possessable) : MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetBoolField(TEXT("binding_created"), Possessable != nullptr);
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddSpawnable(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name"));
	const FString AssetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("asset"));
	if (ClassName.IsEmpty() == AssetPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("pass class_name or asset, not both"));
	}
	if (!_SequencerHandler::EnsureLevelSequenceEditor(Error))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}

	UObject* Source = nullptr;
	if (!ClassName.IsEmpty())
	{
		UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, Error);
		if (!Class)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error);
		}
		if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated) || !Class->IsChildOf(AActor::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidClass"), FString::Printf(TEXT("Class '%s' is not a spawnable actor"), *Class->GetPathName()));
		}
		Source = Class;
	}
	else
	{
		if (AssetPath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Exact asset path is required"));
		}
		Source = FUnrealMCPUtils::LoadAsset(AssetPath, Error);
		if (!Source)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Sequence);
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	const FGuid Guid = _SequencerHandler::CreateSpawnableObject(Sequence, Source, Error);
	FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(Guid);
	if (!Guid.IsValid() || !Spawnable)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error.IsEmpty() ? TEXT("Failed to create spawnable") : Error);
	}
	TSharedPtr<FJsonObject> Payload = _SequencerHandler::SpawnableJson(MovieScene, *Spawnable);
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleRemoveBinding(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	FMovieScenePossessable* Possessable = nullptr;
	FMovieSceneSpawnable* Spawnable = nullptr;
	if (!_SequencerHandler::FindBindingRecord(MovieScene, Guid, Possessable, Spawnable))
	{
		return FUnrealMCPResult::Error(
			TEXT("BindingNotFound"),
			FString::Printf(TEXT("Binding '%s' was not found"), *_SequencerHandler::GuidString(Guid)),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("binding"),
				_SequencerHandler::GuidString(Guid),
				FUnrealMCPUtils::SuggestNameMatches(
					_SequencerHandler::BindingCandidates(MovieScene),
					_SequencerHandler::GuidString(Guid),
					5)));
	}
	if (_SequencerHandler::ChildBindings(MovieScene, Guid).Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("ChildrenRemain"), TEXT("Remove child bindings first"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Sequence);
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UObject* Template = Spawnable ? Spawnable->GetObjectTemplate() : nullptr;
	const bool bRemoved = Possessable ? MovieScene->RemovePossessable(Guid) : MovieScene->RemoveSpawnable(Guid);
	if (!bRemoved)
	{
		return FUnrealMCPResult::Error(
			TEXT("BindingNotFound"),
			FString::Printf(TEXT("Binding '%s' was not found"), *_SequencerHandler::GuidString(Guid)),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("binding"),
				_SequencerHandler::GuidString(Guid),
				FUnrealMCPUtils::SuggestNameMatches(
					_SequencerHandler::BindingCandidates(MovieScene),
					_SequencerHandler::GuidString(Guid),
					5)));
	}
	if (Possessable)
	{
		Sequence->UnbindPossessableObjects(Guid);
	}
	FUnrealMCPUtils::ReleaseToTransient(Template);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleRenameBinding(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}
	FMovieScenePossessable* Possessable = nullptr;
	FMovieSceneSpawnable* Spawnable = nullptr;
	if (!_SequencerHandler::FindBindingRecord(MovieScene, Guid, Possessable, Spawnable))
	{
		return FUnrealMCPResult::Error(
			TEXT("BindingNotFound"),
			FString::Printf(TEXT("Binding '%s' was not found"), *_SequencerHandler::GuidString(Guid)),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("binding"),
				_SequencerHandler::GuidString(Guid),
				FUnrealMCPUtils::SuggestNameMatches(
					_SequencerHandler::BindingCandidates(MovieScene),
					_SequencerHandler::GuidString(Guid),
					5)));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	if (Possessable)
	{
		Possessable->SetName(NewName);
	}
	if (Spawnable)
	{
		Spawnable->SetName(NewName);
	}
	if (FMovieSceneBinding* Binding = MovieScene->FindBinding(Guid))
	{
		Binding->SetName(NewName);
	}
	TSharedPtr<FJsonObject> Payload = Possessable ? _SequencerHandler::PossessableJson(MovieScene, *Possessable) : _SequencerHandler::SpawnableJson(MovieScene, *Spawnable);
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListTracks(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bBindingSpecified = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), false, Guid, bBindingSpecified);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	if (bBindingSpecified)
	{
		const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
		if (!Found.bOk)
		{
			return _SequencerHandler::FromStatus(Found);
		}
	}

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("track_fields"), _SequencerHandler::TrackFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	_SequencerHandler::TrackPage Page;
	int32 PageOffset = 0;
	int32 PageLimit = 0;
	FUnrealMCPResult PageError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, PageOffset, PageLimit, PageError))
	{
		return PageError;
	}
	Page.Offset = PageOffset;
	Page.Limit = PageLimit;
	Page.Fields = &Fields;

	if (!bBindingSpecified)
	{
		TArray<UMovieSceneTrack*> MasterTracks;
		MasterTracks.Append(MovieScene->GetMasterTracks());
		_SequencerHandler::AppendTracks(MasterTracks, FGuid(), true, Page);
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			TArray<UMovieSceneTrack*> BindingTracks;
			BindingTracks.Append(Binding.GetTracks());
			_SequencerHandler::AppendTracks(BindingTracks, Binding.GetObjectGuid(), false, Page);
		}
	}
	else
	{
		TArray<UMovieSceneTrack*> BindingTracks;
		_SequencerHandler::CollectOwnerTracks(MovieScene, Guid, false, BindingTracks);
		_SequencerHandler::AppendTracks(BindingTracks, Guid, false, Page);
	}
	const int32 EffectiveOffset = FMath::Min(Page.Offset, Page.Seen);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("tracks"), Page.Rows);
	Payload->SetNumberField(TEXT("total"), Page.Seen);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Page.Limit);
	Payload->SetNumberField(TEXT("count"), Page.Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Rows.Num() < Page.Seen);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetTransformKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex0 = 0;
	FUnrealMCPResult TrackIndex0Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex0, TrackIndex0Error))
	{
		return TrackIndex0Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("transform"), Guid, true, TrackIndex0, TrackRefValue);
	if (!TrackStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	const UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(_SequencerHandler::FirstSection(TrackRefValue.Track));
	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 200, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Keys = _SequencerHandler::TransformKeysJson(MovieScene, Section, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetNumberField(TEXT("index"), TrackRefValue.Index);
	Payload->SetArrayField(TEXT("keys"), Keys);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Keys.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetTransformKeys(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
	const FUnrealMCPStatus InterpStatus = FUnrealMCPUtils::ParseInterp(Params, Interp);
	if (!InterpStatus.bOk)
	{
		return _SequencerHandler::FromStatus(InterpStatus);
	}
	TArray<FUnrealMCPTimedKey> Keys;
	const FUnrealMCPStatus KeyStatus = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Params, Keys);
	if (!KeyStatus.bOk)
	{
		return _SequencerHandler::FromStatus(KeyStatus);
	}
	int32 Index = 0;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	_SequencerHandler::TrackRef TrackRefValue;
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("transform"), Guid, true, Index, TrackRefValue);
	const bool bMissing = !TrackStatus.bOk && TrackStatus.Code == TEXT("TrackNotFound") && Index == 0;
	if (!TrackStatus.bOk && !bMissing)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	if (bMissing && Keys.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieScene3DTransformTrack* Track = bMissing ? MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid) : Cast<UMovieScene3DTransformTrack>(TrackRefValue.Track);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create transform track"));
	}
	if (bMissing)
	{
		Track->SetPropertyNameAndPath(TEXT("Transform"), TEXT("Transform"));
	}
	UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create transform section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Written = _SequencerHandler::WriteTransformKeys(MovieScene, Section, Keys, Interp);
	if (!Written.bOk)
	{
		return _SequencerHandler::FromStatus(Written);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetNumberField(TEXT("index"), bMissing ? 0 : TrackRefValue.Index);
	Payload->SetArrayField(TEXT("keys"), _SequencerHandler::TransformKeysJson(MovieScene, Section));
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetVisibilityKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex1 = 0;
	FUnrealMCPResult TrackIndex1Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex1, TrackIndex1Error))
	{
		return TrackIndex1Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("visibility"), Guid, true, TrackIndex1, TrackRefValue);
	if (!TrackStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	const UMovieSceneBoolSection* Section = Cast<UMovieSceneBoolSection>(_SequencerHandler::FirstSection(TrackRefValue.Track));
	TArray<TSharedPtr<FJsonValue>> Keys;
	if (Section)
	{
		Keys = _SequencerHandler::BoolKeysJson(MovieScene, Section->GetChannel());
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
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Keys, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetNumberField(TEXT("index"), TrackRefValue.Index);
	Payload->SetArrayField(TEXT("keys"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetVisibilityKeys(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	TArray<FUnrealMCPTimedKey> Keys;
	const FUnrealMCPStatus KeyStatus = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Params, Keys);
	if (!KeyStatus.bOk)
	{
		return _SequencerHandler::FromStatus(KeyStatus);
	}
	int32 Index = 0;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	_SequencerHandler::TrackRef TrackRefValue;
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("visibility"), Guid, true, Index, TrackRefValue);
	const bool bMissing = !TrackStatus.bOk && TrackStatus.Code == TEXT("TrackNotFound") && Index == 0;
	if (!TrackStatus.bOk && !bMissing)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	if (bMissing && Keys.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneVisibilityTrack* Track = bMissing ? MovieScene->AddTrack<UMovieSceneVisibilityTrack>(Guid) : Cast<UMovieSceneVisibilityTrack>(TrackRefValue.Track);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create visibility track"));
	}
	if (bMissing)
	{
		const UClass* Class = _SequencerHandler::BindingClass(MovieScene, Guid);
		const FName PropertyName = (Class && Class->IsChildOf(UActorComponent::StaticClass())) ? TEXT("bHiddenInGame") : TEXT("bHidden");
		Track->SetPropertyNameAndPath(PropertyName, PropertyName.ToString());
	}
	UMovieSceneBoolSection* Section = Cast<UMovieSceneBoolSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create visibility section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Written = _SequencerHandler::WriteBoolKeys(MovieScene, Section, Keys);
	if (!Written.bOk)
	{
		return _SequencerHandler::FromStatus(Written);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetNumberField(TEXT("index"), bMissing ? 0 : TrackRefValue.Index);
	Payload->SetArrayField(TEXT("keys"), _SequencerHandler::BoolKeysJson(MovieScene, Section->GetChannel()));
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListAnimations(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex2 = 0;
	FUnrealMCPResult TrackIndex2Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex2, TrackIndex2Error))
	{
		return TrackIndex2Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("animation"), Guid, true, TrackIndex2, TrackRefValue);
	TArray<TSharedPtr<FJsonValue>> Sections;
	if (TrackStatus.bOk)
	{
		const TArray<UMovieSceneSection*>& TrackSections = TrackRefValue.Track->GetAllSections();
		for (int32 Index = 0; Index < TrackSections.Num(); ++Index)
		{
			if (const UMovieSceneSkeletalAnimationSection* Section = Cast<UMovieSceneSkeletalAnimationSection>(TrackSections[Index]))
			{
				Sections.Add(MakeShared<FJsonValueObject>(_SequencerHandler::AnimationJson(MovieScene, Section, Index)));
			}
		}
	}
	else if (TrackStatus.Code != TEXT("TrackNotFound"))
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	const int32 Total = Sections.Num();
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Start = 0;
	int32 End = 0;
	_SequencerHandler::ApplyPage(Total, Offset, Limit, Start, End);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Page.Add(Sections[Index]);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetArrayField(TEXT("sections"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	UAnimSequenceBase* Animation = _SequencerHandler::LoadAnimation(FUnrealMCPUtils::GetStringParam(Params, TEXT("animation")), Code, Error);
	if (!Animation)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	double Start = 0.0;
	bool bHasStart = false;
	double Duration = 0.0;
	bool bHasDuration = false;
	double PlayRate = 1.0;
	bool bHasPlayRate = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("start"), bHasStart, Start, Error)
		|| !_SequencerHandler::ReadOptionalNumber(Params, TEXT("duration"), bHasDuration, Duration, Error)
		|| !_SequencerHandler::ReadOptionalNumber(Params, TEXT("play_rate"), bHasPlayRate, PlayRate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasStart)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start is required"));
	}
	if (!bHasPlayRate)
	{
		PlayRate = 1.0;
	}
	if (!(PlayRate > 0.0))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("play_rate must be greater than 0"));
	}
	if (!bHasDuration)
	{
		Duration = Animation->GetPlayLength() / PlayRate;
	}
	if (!(Duration > 0.0) || FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value <= 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration must be greater than 0 after tick snapping"));
	}
	bool bReverse = false;
	bool bHasReverse = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("reverse"), bHasReverse, bReverse, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString Slot = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneSkeletalAnimationTrack* Track = _SequencerHandler::FindOrAddBindingTrack<UMovieSceneSkeletalAnimationTrack>(MovieScene, Guid);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create animation track"));
	}
	UMovieSceneSkeletalAnimationSection* Section = Cast<UMovieSceneSkeletalAnimationSection>(Track->AddNewAnimation(FUnrealMCPUtils::SecondsToFrame(MovieScene, Start), Animation));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add animation section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
	const int32 Length = FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value;
	Section->SetRange(TRange<FFrameNumber>(StartFrame, StartFrame + Length));
	Section->Params.PlayRate = static_cast<float>(PlayRate);
	Section->Params.bReverse = bReverse;
	if (!Slot.IsEmpty())
	{
		Section->Params.SlotName = FName(*Slot);
	}
	const int32 SectionIndex = Track->GetAllSections().IndexOfByKey(Section);
	TSharedPtr<FJsonObject> Payload = _SequencerHandler::AnimationJson(MovieScene, Section, SectionIndex);
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	bool bPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex3 = 0;
	FUnrealMCPResult TrackIndex3Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex3, TrackIndex3Error))
	{
		return TrackIndex3Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("animation"), Guid, true, TrackIndex3, TrackRefValue);
	if (!TrackStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	const int32 SectionIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("section"), 0);
	const TArray<UMovieSceneSection*>& Sections = TrackRefValue.Track->GetAllSections();
	UMovieSceneSkeletalAnimationSection* Section = Sections.IsValidIndex(SectionIndex) ? Cast<UMovieSceneSkeletalAnimationSection>(Sections[SectionIndex]) : nullptr;
	if (!Section)
	{
		return _SequencerHandler::SectionNotFoundError(SectionIndex, Sections.Num());
	}

	const bool bHasAnimation = Params->HasField(TEXT("animation"));
	double Start = 0.0;
	bool bHasStart = false;
	double Duration = 0.0;
	bool bHasDuration = false;
	double PlayRate = 0.0;
	bool bHasPlayRate = false;
	bool bReverse = false;
	bool bHasReverse = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("start"), bHasStart, Start, Error)
		|| !_SequencerHandler::ReadOptionalNumber(Params, TEXT("duration"), bHasDuration, Duration, Error)
		|| !_SequencerHandler::ReadOptionalNumber(Params, TEXT("play_rate"), bHasPlayRate, PlayRate, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("reverse"), bHasReverse, bReverse, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bHasSlot = Params->HasField(TEXT("slot"));
	if (!bHasAnimation && !bHasStart && !bHasDuration && !bHasPlayRate && !bHasReverse && !bHasSlot)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation, start, duration, play_rate, slot, or reverse is required"));
	}
	UAnimSequenceBase* Animation = nullptr;
	if (bHasAnimation)
	{
		Animation = _SequencerHandler::LoadAnimation(FUnrealMCPUtils::GetStringParam(Params, TEXT("animation")), Code, Error);
		if (!Animation)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (bHasPlayRate && !(PlayRate > 0.0))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("play_rate must be greater than 0"));
	}
	double CurrentStart = 0.0;
	double CurrentEnd = 0.0;
	_SequencerHandler::ReadSectionInclusive(MovieScene, Section, CurrentStart, CurrentEnd);
	if (!bHasStart)
	{
		Start = CurrentStart;
	}
	if (!bHasDuration)
	{
		Duration = CurrentEnd - CurrentStart;
	}
	if ((bHasStart || bHasDuration) && (!(Duration > 0.0) || FUnrealMCPUtils::SecondsToFrame(MovieScene, Start + Duration) <= FUnrealMCPUtils::SecondsToFrame(MovieScene, Start)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration must be greater than 0 after tick snapping"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Section);
	if (Animation)
	{
		Section->Params.Animation = Animation;
	}
	if (bHasPlayRate)
	{
		Section->Params.PlayRate = static_cast<float>(PlayRate);
	}
	if (bHasReverse)
	{
		Section->Params.bReverse = bReverse;
	}
	if (bHasSlot)
	{
		Section->Params.SlotName = FName(*FUnrealMCPUtils::GetStringParam(Params, TEXT("slot")));
	}
	if (bHasStart || bHasDuration)
	{
		const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
		const int32 Length = FMath::Max(1, FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value);
		Section->SetRange(TRange<FFrameNumber>(StartFrame, StartFrame + Length));
	}
	TSharedPtr<FJsonObject> Payload = _SequencerHandler::AnimationJson(MovieScene, Section, SectionIndex);
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListCameraCuts(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Cuts;
	if (UMovieSceneCameraCutTrack* Track = MovieScene->FindMasterTrack<UMovieSceneCameraCutTrack>())
	{
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			const UMovieSceneCameraCutSection* Section = Cast<UMovieSceneCameraCutSection>(Sections[Index]);
			if (!Section)
			{
				continue;
			}
			double Start = 0.0;
			double End = 0.0;
			_SequencerHandler::ReadSectionInclusive(MovieScene, Section, Start, End);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("section"), Index);
			Json->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Section->GetCameraBindingID().GetGuid()));
			Json->SetNumberField(TEXT("start"), Start);
			Json->SetNumberField(TEXT("end"), End);
			Cuts.Add(MakeShared<FJsonValueObject>(Json));
		}
	}
	const int32 Total = Cuts.Num();
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Start = 0;
	int32 End = 0;
	_SequencerHandler::ApplyPage(Total, Offset, Limit, Start, End);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Page.Add(Cuts[Index]);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("cuts"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetCameraCuts(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params->TryGetArrayField(TEXT("cuts"), Values) || !Values)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("cuts is required"));
	}

	struct FCut
	{
		FGuid Binding;
		double Start = 0.0;
		double End = 0.0;
		FFrameNumber StartFrame;
		FFrameNumber EndFrame;
	};
	TArray<FCut> Cuts;
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each cut must be an object"));
		}
		FCut Cut;
		if (!_SequencerHandler::ParseGuid(FUnrealMCPUtils::GetStringParam(*Object, TEXT("binding")), Cut.Binding))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each cut requires a binding guid"));
		}
		const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Cut.Binding);
		if (!Found.bOk)
		{
			return _SequencerHandler::FromStatus(Found);
		}
		if (!_SequencerHandler::IsCameraClass(_SequencerHandler::BindingClass(MovieScene, Cut.Binding)))
		{
			return FUnrealMCPResult::Error(TEXT("NotCamera"), FString::Printf(TEXT("Binding '%s' is not a camera"), *_SequencerHandler::GuidString(Cut.Binding)));
		}
		if (!(*Object)->TryGetNumberField(TEXT("start"), Cut.Start) || !(*Object)->TryGetNumberField(TEXT("end"), Cut.End))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each cut requires start and end"));
		}
		const FUnrealMCPStatus RangeStatus = FUnrealMCPUtils::ValidateInclusiveRange(MovieScene, Cut.Start, Cut.End);
		if (!RangeStatus.bOk)
		{
			return _SequencerHandler::FromStatus(RangeStatus);
		}
		Cut.StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Cut.Start);
		Cut.EndFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Cut.End);
		Cuts.Add(Cut);
	}
	Cuts.Sort([](const FCut& A, const FCut& B)
	{
		return A.StartFrame < B.StartFrame;
	});
	for (int32 Index = 1; Index < Cuts.Num(); ++Index)
	{
		if (Cuts[Index].StartFrame < Cuts[Index - 1].EndFrame)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("camera cuts overlap after tick snapping"));
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneCameraCutTrack* Track = _SequencerHandler::FindOrAddMasterTrack<UMovieSceneCameraCutTrack>(MovieScene);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create camera cut track"));
	}
	TArray<UMovieSceneSection*> Existing = Track->GetAllSections();
	for (UMovieSceneSection* Section : Existing)
	{
		if (Section)
		{
			Track->RemoveSection(*Section);
			FUnrealMCPUtils::ReleaseToTransient(Section);
		}
	}
	for (const FCut& Cut : Cuts)
	{
		UMovieSceneCameraCutSection* Section = Track->AddNewCameraCut(FMovieSceneObjectBindingID(UE::MovieScene::FRelativeObjectBindingID(Cut.Binding)), Cut.StartFrame);
		if (!Section)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add camera cut"));
		}
		Section->SetRange(TRange<FFrameNumber>(Cut.StartFrame, Cut.EndFrame + 1));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetNumberField(TEXT("count"), Cuts.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListAudio(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Sounds;
	if (UMovieSceneAudioTrack* Track = MovieScene->FindMasterTrack<UMovieSceneAudioTrack>())
	{
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			const UMovieSceneAudioSection* Section = Cast<UMovieSceneAudioSection>(Sections[Index]);
			if (!Section)
			{
				continue;
			}
			double Start = 0.0;
			double End = 0.0;
			_SequencerHandler::ReadSectionInclusive(MovieScene, Section, Start, End);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("section"), Index);
			Json->SetStringField(TEXT("sound"), Section->GetSound() ? Section->GetSound()->GetPathName() : FString());
			Json->SetNumberField(TEXT("start"), Start);
			Json->SetNumberField(TEXT("end"), End);
			Json->SetNumberField(TEXT("duration"), End - Start);
			Sounds.Add(MakeShared<FJsonValueObject>(Json));
		}
	}
	Sounds.Sort([](const TSharedPtr<FJsonValue>& Left, const TSharedPtr<FJsonValue>& Right)
	{
		const TSharedPtr<FJsonObject> LeftObject = Left.IsValid() ? Left->AsObject() : nullptr;
		const TSharedPtr<FJsonObject> RightObject = Right.IsValid() ? Right->AsObject() : nullptr;
		const double LeftStart = LeftObject.IsValid() ? LeftObject->GetNumberField(TEXT("start")) : 0.0;
		const double RightStart = RightObject.IsValid() ? RightObject->GetNumberField(TEXT("start")) : 0.0;
		if (LeftStart != RightStart)
		{
			return LeftStart < RightStart;
		}
		const double LeftSection = LeftObject.IsValid() ? LeftObject->GetNumberField(TEXT("section")) : 0.0;
		const double RightSection = RightObject.IsValid() ? RightObject->GetNumberField(TEXT("section")) : 0.0;
		return LeftSection < RightSection;
	});
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 Limit = 100;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, 1000, Limit, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Page =
		FUnrealMCPUtils::PageJsonValues(Sounds, Offset, Limit, &Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("sounds"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddAudio(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString SoundPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("sound"));
	if (SoundPath.IsEmpty() || SoundPath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("sound must be an exact asset path"));
	}
	UObject* SoundAsset = FUnrealMCPUtils::LoadAsset(SoundPath, Error);
	USoundBase* Sound = Cast<USoundBase>(SoundAsset);
	if (!Sound)
	{
		return FUnrealMCPResult::Error(SoundAsset ? TEXT("NotSound") : TEXT("AssetNotFound"), SoundAsset ? FString::Printf(TEXT("Asset '%s' is not a sound"), *SoundAsset->GetPathName()) : Error);
	}
	double Start = 0.0;
	bool bHasStart = false;
	double Duration = 0.0;
	bool bHasDuration = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("start"), bHasStart, Start, Error) || !_SequencerHandler::ReadOptionalNumber(Params, TEXT("duration"), bHasDuration, Duration, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasStart)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start is required"));
	}
	if (bHasDuration && (!(Duration > 0.0) || FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value <= 0))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration must be greater than 0 after tick snapping"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneAudioTrack* Track = _SequencerHandler::FindOrAddMasterTrack<UMovieSceneAudioTrack>(MovieScene);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create audio track"));
	}
	UMovieSceneAudioSection* Section = Cast<UMovieSceneAudioSection>(Track->AddNewSound(Sound, FUnrealMCPUtils::SecondsToFrame(MovieScene, Start)));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add audio section"));
	}
	if (bHasDuration)
	{
		const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
		Section->SetRange(TRange<FFrameNumber>(StartFrame, StartFrame + FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value));
	}
	double SectionStart = 0.0;
	double SectionEnd = 0.0;
	_SequencerHandler::ReadSectionInclusive(MovieScene, Section, SectionStart, SectionEnd);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetNumberField(TEXT("section"), Track->GetAllSections().IndexOfByKey(Section));
	Payload->SetStringField(TEXT("sound"), Sound->GetPathName());
	Payload->SetNumberField(TEXT("start"), SectionStart);
	Payload->SetNumberField(TEXT("end"), SectionEnd);
	Payload->SetNumberField(TEXT("duration"), SectionEnd - SectionStart);
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetFadeKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Keys;
	if (UMovieSceneFadeTrack* Track = MovieScene->FindMasterTrack<UMovieSceneFadeTrack>())
	{
		if (const UMovieSceneFadeSection* Section = Cast<UMovieSceneFadeSection>(_SequencerHandler::FirstSection(Track)))
		{
			Keys = FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(MovieScene, Section->FloatCurve);
		}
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
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Keys, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("keys"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetFadeKeys(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
	const FUnrealMCPStatus InterpStatus = FUnrealMCPUtils::ParseInterp(Params, Interp);
	if (!InterpStatus.bOk)
	{
		return _SequencerHandler::FromStatus(InterpStatus);
	}
	TArray<FUnrealMCPTimedKey> Keys;
	const FUnrealMCPStatus KeyStatus = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Params, Keys);
	if (!KeyStatus.bOk)
	{
		return _SequencerHandler::FromStatus(KeyStatus);
	}
	UMovieSceneFadeTrack* Existing = MovieScene->FindMasterTrack<UMovieSceneFadeTrack>();
	if (!Existing && Keys.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneFadeTrack* Track = Existing ? Existing : MovieScene->AddMasterTrack<UMovieSceneFadeTrack>();
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create fade track"));
	}
	UMovieSceneFadeSection* Section = Cast<UMovieSceneFadeSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create fade section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Written = _SequencerHandler::WriteFadeKeys(MovieScene, Section, Keys, Interp);
	if (!Written.bOk)
	{
		return _SequencerHandler::FromStatus(Written);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("keys"), FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(MovieScene, Section->FloatCurve));
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListSubsequences(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Items;
	for (UMovieSceneTrack* Track : MovieScene->GetMasterTracks())
	{
		const bool bShot = Track && Track->GetClass() == UMovieSceneCinematicShotTrack::StaticClass();
		const bool bSubsequence = Track && Track->GetClass() == UMovieSceneSubTrack::StaticClass();
		if (!bShot && !bSubsequence)
		{
			continue;
		}
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			const UMovieSceneSubSection* Section = Cast<UMovieSceneSubSection>(Sections[Index]);
			if (!Section)
			{
				continue;
			}
			double Start = 0.0;
			double End = 0.0;
			_SequencerHandler::ReadSectionInclusive(MovieScene, Section, Start, End);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("kind"), bShot ? TEXT("shot") : TEXT("subsequence"));
			Json->SetNumberField(TEXT("section"), Index);
			Json->SetStringField(TEXT("sequence"), Section->GetSequence() ? Section->GetSequence()->GetPathName() : FString());
			Json->SetNumberField(TEXT("start"), Start);
			Json->SetNumberField(TEXT("end"), End);
			Json->SetNumberField(TEXT("duration"), End - Start);
			Items.Add(MakeShared<FJsonValueObject>(Json));
		}
	}
	const int32 Total = Items.Num();
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Start = 0;
	int32 End = 0;
	_SequencerHandler::ApplyPage(Total, Offset, Limit, Start, End);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Page.Add(Items[Index]);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("sections"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddSubsequence(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"), TEXT("subsequence"));
	if (Kind != TEXT("subsequence") && Kind != TEXT("shot"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("kind must be subsequence or shot"));
	}
	const FString SequencePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("sequence"));
	if (SequencePath.IsEmpty() || SequencePath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("sequence must be an exact asset path"));
	}
	UObject* SequenceAsset = FUnrealMCPUtils::LoadAsset(SequencePath, Error);
	ULevelSequence* Target = Cast<ULevelSequence>(SequenceAsset);
	if (!Target)
	{
		return FUnrealMCPResult::Error(SequenceAsset ? TEXT("NotLevelSequence") : TEXT("AssetNotFound"), SequenceAsset ? FString::Printf(TEXT("Asset '%s' is not a Level Sequence"), *SequenceAsset->GetPathName()) : Error);
	}
	double Start = 0.0;
	bool bHasStart = false;
	double Duration = 0.0;
	bool bHasDuration = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("start"), bHasStart, Start, Error) || !_SequencerHandler::ReadOptionalNumber(Params, TEXT("duration"), bHasDuration, Duration, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasStart || !bHasDuration)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and duration are required"));
	}
	const int32 Length = FUnrealMCPUtils::SecondsToFrame(MovieScene, Duration).Value;
	if (!(Duration > 0.0) || Length <= 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration must be greater than 0 after tick snapping"));
	}
	TSet<const UMovieSceneSequence*> Visited;
	if (Target == Sequence || _SequencerHandler::SequenceReferences(Target, Sequence, Visited))
	{
		return FUnrealMCPResult::Error(TEXT("CircularSequence"), TEXT("Subsequence would cycle back to this Level Sequence"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneSubTrack* Track = Kind == TEXT("shot")
		? static_cast<UMovieSceneSubTrack*>(_SequencerHandler::FindOrAddMasterTrack<UMovieSceneCinematicShotTrack>(MovieScene))
		: _SequencerHandler::FindOrAddMasterTrack<UMovieSceneSubTrack>(MovieScene);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create subsequence track"));
	}
	const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
	UMovieSceneSubSection* Section = Track->AddSequence(Target, StartFrame, Length);
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add subsequence section"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("kind"), Kind);
	Payload->SetNumberField(TEXT("section"), Track->GetAllSections().IndexOfByKey(Section));
	Payload->SetStringField(TEXT("sequence"), Target->GetPathName());
	Payload->SetNumberField(TEXT("start"), Start);
	Payload->SetNumberField(TEXT("duration"), FUnrealMCPUtils::FrameToSeconds(MovieScene, FFrameNumber(Length)));
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListEvents(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBlueprint* Director = Sequence->GetDirectorBlueprint();
	TArray<TSharedPtr<FJsonValue>> Events;
	auto AppendTrack = [&](UMovieSceneEventTrack* Track, const FGuid& Binding)
	{
		if (!Track)
		{
			return;
		}
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
		{
			UMovieSceneEventTriggerSection* Section = Cast<UMovieSceneEventTriggerSection>(Sections[SectionIndex]);
			if (!Section)
			{
				continue;
			}
			TMovieSceneChannelData<FMovieSceneEvent> Data = Section->EventChannel.GetData();
			const TArrayView<const FFrameNumber> Times = Data.GetTimes();
			TArrayView<FMovieSceneEvent> Values = Data.GetValues();
			for (int32 KeyIndex = 0; KeyIndex < Times.Num() && KeyIndex < Values.Num(); ++KeyIndex)
			{
				TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[KeyIndex]);
				Json->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Binding));
				Json->SetNumberField(TEXT("section"), SectionIndex);
				Json->SetNumberField(TEXT("key"), KeyIndex);
				Json->SetStringField(TEXT("name"), _SequencerHandler::EventName(Section, Values[KeyIndex], Director));
				Events.Add(MakeShared<FJsonValueObject>(Json));
			}
		}
	};
	AppendTrack(MovieScene->FindMasterTrack<UMovieSceneEventTrack>(), FGuid());
	for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
	{
		for (UMovieSceneTrack* Track : Binding.GetTracks())
		{
			AppendTrack(Cast<UMovieSceneEventTrack>(Track), Binding.GetObjectGuid());
		}
	}
	const int32 Total = Events.Num();
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Start = 0;
	int32 End = 0;
	_SequencerHandler::ApplyPage(Total, Offset, Limit, Start, End);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Page.Add(Events[Index]);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("director"), Director ? Director->GetPathName() : FString());
	Payload->SetArrayField(TEXT("events"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	double Time = 0.0;
	bool bHasTime = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("time"), bHasTime, Time, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasTime)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time is required"));
	}
	FGuid Guid;
	bool bBindingSpecified = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), false, Guid, bBindingSpecified);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	if (bBindingSpecified)
	{
		const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
		if (!Found.bOk)
		{
			return _SequencerHandler::FromStatus(Found);
		}
	}
	const FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (!RequestedName.IsEmpty())
	{
		if (!FChar::IsAlpha(RequestedName[0]) && RequestedName[0] != TEXT('_'))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name must start with a letter or underscore"));
		}
		for (const TCHAR Character : RequestedName)
		{
			if (!FChar::IsAlnum(Character) && Character != TEXT('_'))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name must contain only letters, digits, and underscores"));
			}
		}
	}
	if (!_SequencerHandler::EnsureLevelSequenceEditor(Error))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
	if (!SequenceEditor)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Level Sequence editor support is not available"));
	}
	if (!RequestedName.IsEmpty())
	{
		if (UBlueprint* ExistingDirector = Sequence->GetDirectorBlueprint())
		{
			TArray<UK2Node_CustomEvent*> ExistingEvents;
			FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_CustomEvent>(ExistingDirector, ExistingEvents);
			for (const UK2Node_CustomEvent* Existing : ExistingEvents)
			{
				if (Existing && Existing->CustomFunctionName.ToString().Equals(RequestedName, ESearchCase::IgnoreCase))
				{
					return FUnrealMCPResult::Error(TEXT("NameConflict"), FString::Printf(TEXT("Event '%s' already exists"), *RequestedName));
				}
			}
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Sequence);
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UBlueprint* Director = SequenceEditor->GetOrCreateDirectorBlueprint(Sequence);
	if (!Director)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create the director blueprint"));
	}

	UMovieSceneEventTrack* Track = bBindingSpecified ? _SequencerHandler::FindOrAddBindingTrack<UMovieSceneEventTrack>(MovieScene, Guid) : _SequencerHandler::FindOrAddMasterTrack<UMovieSceneEventTrack>(MovieScene);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create event track"));
	}
	UMovieSceneEventTriggerSection* Section = Cast<UMovieSceneEventTriggerSection>(_SequencerHandler::FirstSection(Track));
	if (!Section)
	{
		Section = Cast<UMovieSceneEventTriggerSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	}
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create event section"));
	}
	const FFrameNumber Frame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Time);
	TMovieSceneChannelData<FMovieSceneEvent> Data = Section->EventChannel.GetData();
	const TArrayView<const FFrameNumber> ExistingTimes = Data.GetTimes();
	for (FFrameNumber Existing : ExistingTimes)
	{
		if (Existing == Frame)
		{
			return FUnrealMCPResult::Error(TEXT("DuplicateTime"), TEXT("an event already exists at that time"));
		}
	}

	FUnrealMCPUtils::PrepareTransactional(Director);
	FUnrealMCPUtils::PrepareTransactional(Section);
	FMovieSceneEvent NewEvent;
	Data.AddKey(Frame, NewEvent);
	TArrayView<const FFrameNumber> Times = Data.GetTimes();
	TArrayView<FMovieSceneEvent> Values = Data.GetValues();
	int32 KeyIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		if (Times[Index] == Frame)
		{
			KeyIndex = Index;
			break;
		}
	}
	if (!Values.IsValidIndex(KeyIndex))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add event key"));
	}

	FMovieSceneEventEndpointParameters Parameters = FMovieSceneEventEndpointParameters::Generate(MovieScene, Guid);
	if (!RequestedName.IsEmpty())
	{
		Parameters.SanitizedEventName = RequestedName;
	}
	Director->Modify();
	UK2Node_CustomEvent* Endpoint = FMovieSceneEventUtils::CreateUserFacingEvent(Director, Parameters);
	if (!Endpoint)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create the sequencer event"));
	}
	FMovieSceneEventUtils::BindEventSectionToBlueprint(Section, Director);
	UEdGraphPin* BoundPin = Parameters.BoundObjectPinClass ? FMovieSceneEventUtils::FindBoundObjectPin(Endpoint, Parameters.BoundObjectPinClass) : nullptr;
	FMovieSceneEventUtils::SetEndpoint(&Values[KeyIndex], Section, Endpoint, BoundPin);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Director);
	FKismetEditorUtilities::CompileBlueprint(Director);
	if (Director->Status == BS_Error)
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), TEXT("Director blueprint failed to compile"));
	}
	FUnrealMCPUtils::ExpandSection(Section, MovieScene, { Frame });

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("director"), Director->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetNumberField(TEXT("time"), FUnrealMCPUtils::FrameToSeconds(MovieScene, Frame));
	Payload->SetNumberField(TEXT("key"), KeyIndex);
	Payload->SetStringField(TEXT("name"), Endpoint->CustomFunctionName.ToString());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleRemoveTrack(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Type = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (!_SequencerHandler::IsKnownTrackType(Type))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type is not a sequencer track type"));
	}
	FGuid Guid;
	bool bBindingSpecified = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), false, Guid, bBindingSpecified);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex4 = 0;
	FUnrealMCPResult TrackIndex4Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex4, TrackIndex4Error))
	{
		return TrackIndex4Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, Type, Guid, bBindingSpecified, TrackIndex4, TrackRefValue);
	if (!TrackStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneTrack* Track = TrackRefValue.Track;
	const bool bRemoved = TrackRefValue.bMaster ? MovieScene->RemoveMasterTrack(*Track) : MovieScene->RemoveTrack(*Track);
	if (!bRemoved)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("type"), Type);
		Details->SetNumberField(TEXT("index"), TrackRefValue.Index);
		Details->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(TrackRefValue.Binding));
		Details->SetStringField(TEXT("hint"), TEXT("the track exists but the engine refused to remove it; reload the sequence and retry"));
		return FUnrealMCPResult::Error(TEXT("TrackNotFound"), TEXT("Track could not be removed"), Details);
	}
	FUnrealMCPUtils::ReleaseToTransient(Track);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("type"), Type);
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(TrackRefValue.Binding));
	Payload->SetNumberField(TEXT("index"), TrackRefValue.Index);
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleRemoveSection(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Type = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (!_SequencerHandler::IsKnownTrackType(Type))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type is not a sequencer track type"));
	}
	if (!Params->HasField(TEXT("section")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("section is required"));
	}
	const int32 SectionIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("section"), INDEX_NONE);
	if (SectionIndex < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("section must be >= 0"));
	}
	FGuid Guid;
	bool bBindingSpecified = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), false, Guid, bBindingSpecified);
	if (!GuidStatus.bOk)
	{
		return _SequencerHandler::FromStatus(GuidStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	int32 TrackIndex5 = 0;
	FUnrealMCPResult TrackIndex5Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex5, TrackIndex5Error))
	{
		return TrackIndex5Error;
	}
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, Type, Guid, bBindingSpecified, TrackIndex5, TrackRefValue);
	if (!TrackStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TrackStatus);
	}
	UMovieSceneSection* Section = TrackRefValue.Track->GetAllSections().IsValidIndex(SectionIndex) ? TrackRefValue.Track->GetAllSections()[SectionIndex] : nullptr;
	if (!Section)
	{
		return _SequencerHandler::SectionNotFoundError(SectionIndex, TrackRefValue.Track->GetAllSections().Num());
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(TrackRefValue.Track);
	TrackRefValue.Track->RemoveSection(*Section);
	FUnrealMCPUtils::ReleaseToTransient(Section);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("type"), Type);
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(TrackRefValue.Binding));
	Payload->SetNumberField(TEXT("index"), TrackRefValue.Index);
	Payload->SetNumberField(TEXT("section"), SectionIndex);
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleClose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("SequencerNotOpen"),
			TEXT("Sequencer is not open for this Level Sequence"));
	}

	double PreviousTime = 0.0;
	bool bWasPlaying = false;
	const TSharedPtr<FJsonObject> TimeJson = _SequencerHandler::TimeJson(Sequence, Sequencer);
	if (TimeJson.IsValid())
	{
		PreviousTime = TimeJson->GetNumberField(TEXT("time"));
		bWasPlaying = TimeJson->GetBoolField(TEXT("playing"));
	}
	double RestoreTime = 0.0;
	bool bHasRestore = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("restore_time"), bHasRestore, RestoreTime, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bHasRestore && !Sequence->GetMovieScene())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Level Sequence has no MovieScene"));
	}
	if (bWasPlaying)
	{
		Sequencer->Pause();
	}

	bool bRestored = false;
	if (bHasRestore)
	{
		const FFrameTime Frame = RestoreTime * Sequence->GetMovieScene()->GetTickResolution();
		Sequencer->SetGlobalTime(Frame);
		bRestored = true;
	}

	UAssetEditorSubsystem* AssetEditor =
		GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	const int32 ClosedCount = AssetEditor ? AssetEditor->CloseAllEditorsForAsset(Sequence) : 0;
	if (ClosedCount == 0)
	{
		if (bWasPlaying)
		{
			Sequencer->OnPlay(false);
		}
		return FUnrealMCPResult::Error(
			TEXT("CloseFailed"), TEXT("The Level Sequence editor did not close"));
	}
	if (_SequencerHandler::CurrentSequence.Get() == Sequence)
	{
		_SequencerHandler::CurrentSequence.Reset();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetBoolField(TEXT("closed"), ClosedCount > 0);
	Payload->SetNumberField(TEXT("closed_editors"), ClosedCount);
	Payload->SetBoolField(TEXT("was_open"), true);
	Payload->SetBoolField(TEXT("was_playing"), bWasPlaying);
	Payload->SetNumberField(TEXT("previous_time"), PreviousTime);
	Payload->SetBoolField(TEXT("restored"), bRestored);
	Payload->SetNumberField(TEXT("restored_time"), bHasRestore ? RestoreTime : PreviousTime);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleOpen(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FString PreviousSequence;
	double PreviousTime = 0.0;
	bool bPreviousPlaying = false;
	if (_SequencerHandler::CurrentSequence.IsValid()
		&& _SequencerHandler::CurrentSequence.Get() != Sequence)
	{
		ULevelSequence* Previous = _SequencerHandler::CurrentSequence.Get();
		const TSharedPtr<ISequencer> PreviousSequencer = _SequencerHandler::FindSequencer(Previous);
		if (PreviousSequencer.IsValid())
		{
			const TSharedPtr<FJsonObject> PreviousJson =
				_SequencerHandler::TimeJson(Previous, PreviousSequencer);
			if (PreviousJson.IsValid())
			{
				PreviousTime = PreviousJson->GetNumberField(TEXT("time"));
				bPreviousPlaying = PreviousJson->GetBoolField(TEXT("playing"));
			}
		}
		PreviousSequence = Previous->GetPathName();
	}

	if (!_SequencerHandler::EnsureLevelSequenceEditor(Error))
	{
		return FUnrealMCPResult::Error(TEXT("OpenFailed"), Error);
	}
	UAssetEditorSubsystem* AssetEditor = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditor)
	{
		return FUnrealMCPResult::Error(TEXT("OpenFailed"), TEXT("Failed to open the Level Sequence"));
	}
	const bool bWasOpen = AssetEditor->FindEditorsForAsset(Sequence).Num() > 0;
	if (!AssetEditor->OpenEditorForAsset(Sequence))
	{
		return FUnrealMCPResult::Error(TEXT("OpenFailed"), TEXT("Failed to open the Level Sequence"));
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		if (!bWasOpen)
		{
			AssetEditor->CloseAllEditorsForAsset(Sequence);
		}
		return FUnrealMCPResult::Error(TEXT("SequencerNotOpen"), TEXT("Sequencer did not open for this Level Sequence"));
	}
	_SequencerHandler::CurrentSequence = Sequence;
	TSharedPtr<FJsonObject> Payload = _SequencerHandler::TimeJson(Sequence, Sequencer);
	Payload->SetStringField(TEXT("current_sequence"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("previous_sequence"), PreviousSequence);
	Payload->SetNumberField(TEXT("previous_time"), PreviousTime);
	Payload->SetBoolField(TEXT("previous_playing"), bPreviousPlaying);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetTime(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("SequencerNotOpen"), TEXT("Open this Level Sequence before reading the playhead"));
	}
	return FUnrealMCPResult::Ok(_SequencerHandler::TimeJson(Sequence, Sequencer));
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetTime(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	double Time = 0.0;
	bool bHasTime = false;
	if (!_SequencerHandler::ReadOptionalNumber(Params, TEXT("time"), bHasTime, Time, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasTime)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time is required"));
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("SequencerNotOpen"), TEXT("Open this Level Sequence before setting the playhead"));
	}
	const FFrameTime Frame = Time * Sequence->GetMovieScene()->GetTickResolution();
	Sequencer->SetGlobalTime(Frame);
	return FUnrealMCPResult::Ok(_SequencerHandler::TimeJson(Sequence, Sequencer));
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandlePlay(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("SequencerNotOpen"), TEXT("Open this Level Sequence before playback"));
	}
	Sequencer->OnPlay(false);
	return FUnrealMCPResult::Ok(_SequencerHandler::TimeJson(Sequence, Sequencer));
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandlePause(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Playing = _SequencerHandler::RejectIfPlaying();
	if (!Playing.bOk)
	{
		return Playing;
	}
	FString Code;
	FString Error;
	ULevelSequence* Sequence = LoadSequence(Params, Code, Error);
	if (!Sequence)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TSharedPtr<ISequencer> Sequencer = _SequencerHandler::FindSequencer(Sequence);
	if (!Sequencer.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("SequencerNotOpen"), TEXT("Open this Level Sequence before playback"));
	}
	Sequencer->Pause();
	return FUnrealMCPResult::Ok(_SequencerHandler::TimeJson(Sequence, Sequencer));
}
