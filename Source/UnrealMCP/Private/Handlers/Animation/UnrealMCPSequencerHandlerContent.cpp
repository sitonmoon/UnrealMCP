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

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetSpawnKeys(const TSharedPtr<FJsonObject>& Params) const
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
	if (!MovieScene->FindSpawnable(Guid))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("spawn keys require a spawnable binding"));
	}
	TArray<TSharedPtr<FJsonValue>> Keys;
	_SequencerHandler::TrackRef TrackRefValue;
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("spawn"), Guid, true, 0, TrackRefValue);
	if (TrackStatus.bOk)
	{
		if (const UMovieSceneBoolSection* Section = Cast<UMovieSceneBoolSection>(_SequencerHandler::FirstSection(TrackRefValue.Track)))
		{
			Keys = _SequencerHandler::BoolKeysJson(MovieScene, Section->GetChannel());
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
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetArrayField(TEXT("keys"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetSpawnKeys(const TSharedPtr<FJsonObject>& Params) const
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
	if (!MovieScene->FindSpawnable(Guid))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("spawn keys require a spawnable binding"));
	}
	TArray<FUnrealMCPTimedKey> Keys;
	const FUnrealMCPStatus KeyStatus = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Params, Keys);
	if (!KeyStatus.bOk)
	{
		return _SequencerHandler::FromStatus(KeyStatus);
	}
	_SequencerHandler::TrackRef TrackRefValue;
	const FUnrealMCPStatus TrackStatus = _SequencerHandler::FindTypedTrack(MovieScene, TEXT("spawn"), Guid, true, 0, TrackRefValue);
	if (!TrackStatus.bOk && Keys.Num() == 0)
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
	UMovieSceneSpawnTrack* Track = TrackStatus.bOk ? Cast<UMovieSceneSpawnTrack>(TrackRefValue.Track) : MovieScene->AddTrack<UMovieSceneSpawnTrack>(Guid);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create spawn track"));
	}
	if (!TrackStatus.bOk)
	{
		Track->SetObjectId(Guid);
	}
	UMovieSceneBoolSection* Section = Cast<UMovieSceneBoolSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create spawn section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Written = _SequencerHandler::WriteBoolKeys(MovieScene, Section, Keys, TEXT("spawn key value must be a bool"));
	if (!Written.bOk)
	{
		return _SequencerHandler::FromStatus(Written);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetArrayField(TEXT("keys"), _SequencerHandler::BoolKeysJson(MovieScene, Section->GetChannel()));
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListAttachments(const TSharedPtr<FJsonObject>& Params) const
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
	TArray<TSharedPtr<FJsonValue>> Items;
	auto AppendBinding = [&](const FGuid& BindingGuid)
	{
		TArray<UMovieSceneTrack*> Tracks;
		_SequencerHandler::CollectOwnerTracks(MovieScene, BindingGuid, false, Tracks);
		int32 TrackIndex = 0;
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (!Track || !Track->IsA<UMovieScene3DAttachTrack>())
			{
				continue;
			}
			const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
			for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
			{
				Items.Add(MakeShared<FJsonValueObject>(_SequencerHandler::AttachmentJson(MovieScene, BindingGuid, TrackIndex, SectionIndex, Cast<UMovieScene3DAttachSection>(Sections[SectionIndex]))));
			}
			++TrackIndex;
		}
	};
	if (bBindingSpecified)
	{
		AppendBinding(Guid);
	}
	else
	{
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			AppendBinding(MovieScene->GetPossessable(Index).GetGuid());
		}
		for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
		{
			AppendBinding(MovieScene->GetSpawnable(Index).GetGuid());
		}
	}
	const int32 Total = Items.Num();
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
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
	Payload->SetArrayField(TEXT("attachments"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddAttachment(const TSharedPtr<FJsonObject>& Params) const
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
	FGuid Target;
	bool bTargetPresent = false;
	const FUnrealMCPStatus GuidStatus = _SequencerHandler::ParseBindingGuid(Params, TEXT("binding"), true, Guid, bPresent);
	const FUnrealMCPStatus TargetStatus = GuidStatus.bOk ? _SequencerHandler::ParseBindingGuid(Params, TEXT("target"), true, Target, bTargetPresent) : GuidStatus;
	if (!TargetStatus.bOk)
	{
		return _SequencerHandler::FromStatus(TargetStatus);
	}
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	const FUnrealMCPStatus TargetFound = _SequencerHandler::RequireBinding(MovieScene, Target);
	if (!TargetFound.bOk)
	{
		return _SequencerHandler::FromStatus(TargetFound);
	}
	if (Guid == Target)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target must be a different binding"));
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
	EAttachmentRule LocationRule = EAttachmentRule::KeepRelative;
	EAttachmentRule RotationRule = EAttachmentRule::KeepRelative;
	EAttachmentRule ScaleRule = EAttachmentRule::KeepRelative;
	const FUnrealMCPStatus LocationStatus = _SequencerHandler::ParseAttachmentRule(Params, TEXT("location_rule"), LocationRule);
	const FUnrealMCPStatus RotationStatus = LocationStatus.bOk ? _SequencerHandler::ParseAttachmentRule(Params, TEXT("rotation_rule"), RotationRule) : LocationStatus;
	const FUnrealMCPStatus ScaleStatus = RotationStatus.bOk ? _SequencerHandler::ParseAttachmentRule(Params, TEXT("scale_rule"), ScaleRule) : RotationStatus;
	if (!ScaleStatus.bOk)
	{
		return _SequencerHandler::FromStatus(ScaleStatus);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieScene3DAttachTrack* Track = _SequencerHandler::FindOrAddBindingTrack<UMovieScene3DAttachTrack>(MovieScene, Guid);
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create attach track"));
	}
	const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
	UMovieScene3DAttachSection* Section = Cast<UMovieScene3DAttachSection>(Track->AddConstraint(StartFrame, Length, FName(*FUnrealMCPUtils::GetStringParam(Params, TEXT("socket"))), FName(*FUnrealMCPUtils::GetStringParam(Params, TEXT("component"))), UE::MovieScene::FRelativeObjectBindingID(Target)));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add attach section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	Section->AttachmentLocationRule = LocationRule;
	Section->AttachmentRotationRule = RotationRule;
	Section->AttachmentScaleRule = ScaleRule;
	int32 TrackIndex = 0;
	TArray<UMovieSceneTrack*> Tracks;
	_SequencerHandler::CollectOwnerTracks(MovieScene, Guid, false, Tracks);
	for (UMovieSceneTrack* OwnerTrack : Tracks)
	{
		if (OwnerTrack == Track)
		{
			break;
		}
		if (OwnerTrack && OwnerTrack->IsA<UMovieScene3DAttachTrack>())
		{
			++TrackIndex;
		}
	}
	TSharedPtr<FJsonObject> Payload = _SequencerHandler::AttachmentJson(MovieScene, Guid, TrackIndex, Track->GetAllSections().IndexOfByKey(Section), Section);
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListMaterialParameters(const TSharedPtr<FJsonObject>& Params) const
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
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	if (!Params->HasField(TEXT("material_index")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("material_index is required"));
	}
	const int32 MaterialIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("material_index"), -1);
	if (MaterialIndex < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("material_index must be >= 0"));
	}
	FGuid MaterialBinding;
	const FUnrealMCPStatus BindingStatus = _SequencerHandler::ResolveMaterialBinding(Sequence, MovieScene, Guid, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), false, MaterialBinding);
	if (!BindingStatus.bOk)
	{
		return _SequencerHandler::FromStatus(BindingStatus);
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("parameter_fields"), _SequencerHandler::ParameterFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	TArray<TSharedPtr<FJsonValue>> Parameters;
	int32 Total = 0;
	if (MaterialBinding.IsValid())
	{
		if (UMovieSceneComponentMaterialTrack* Track = _SequencerHandler::FindMaterialTrack(MovieScene, MaterialBinding, MaterialIndex))
		{
			Parameters = _SequencerHandler::ListSectionParameters(
				MovieScene,
				Cast<UMovieSceneParameterSection>(_SequencerHandler::FirstSection(Track)),
				Offset,
				Limit,
				&Fields,
				&Total);
		}
	}
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(MaterialBinding));
	Payload->SetNumberField(TEXT("material_index"), MaterialIndex);
	Payload->SetArrayField(TEXT("parameters"), Parameters);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Parameters.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Parameters.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetMaterialParameters(const TSharedPtr<FJsonObject>& Params) const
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
	if (!Params->HasField(TEXT("material_index")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("material_index is required"));
	}
	const int32 MaterialIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("material_index"), -1);
	if (MaterialIndex < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("material_index must be >= 0"));
	}
	TArray<_SequencerHandler::ParameterEdit> Edits;
	const FUnrealMCPStatus EditStatus = _SequencerHandler::ParseParameterEdits(MovieScene, Params, false, nullptr, Edits);
	if (!EditStatus.bOk)
	{
		return _SequencerHandler::FromStatus(EditStatus);
	}
	bool bNeedsKeys = false;
	for (const _SequencerHandler::ParameterEdit& Edit : Edits)
	{
		bNeedsKeys |= !Edit.bClear;
	}
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	FGuid MaterialBinding;
	const FUnrealMCPStatus Preview = _SequencerHandler::ResolveMaterialBinding(Sequence, MovieScene, Guid, ComponentName, false, MaterialBinding);
	if (!Preview.bOk)
	{
		return _SequencerHandler::FromStatus(Preview);
	}
	UMovieSceneComponentMaterialTrack* Existing = MaterialBinding.IsValid() ? _SequencerHandler::FindMaterialTrack(MovieScene, MaterialBinding, MaterialIndex) : nullptr;
	if (!Existing && !bNeedsKeys)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetNumberField(TEXT("material_index"), MaterialIndex);
		Payload->SetArrayField(TEXT("parameters"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	const FUnrealMCPStatus BindingStatus = _SequencerHandler::ResolveMaterialBinding(Sequence, MovieScene, Guid, ComponentName, true, MaterialBinding);
	if (!BindingStatus.bOk)
	{
		return _SequencerHandler::FromStatus(BindingStatus);
	}
	UMovieSceneComponentMaterialTrack* Track = _SequencerHandler::FindMaterialTrack(MovieScene, MaterialBinding, MaterialIndex);
	if (!Track)
	{
		Track = MovieScene->AddTrack<UMovieSceneComponentMaterialTrack>(MaterialBinding);
		if (Track)
		{
			Track->SetMaterialIndex(MaterialIndex);
		}
	}
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material track"));
	}
	UMovieSceneParameterSection* Section = Cast<UMovieSceneParameterSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Applied = _SequencerHandler::ApplyParameterEdits(MovieScene, Section, Edits);
	if (!Applied.bOk)
	{
		return _SequencerHandler::FromStatus(Applied);
	}
	const TArray<TSharedPtr<FJsonValue>> Parameters = _SequencerHandler::ListSectionParameters(MovieScene, Section);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(MaterialBinding));
	Payload->SetNumberField(TEXT("material_index"), MaterialIndex);
	Payload->SetArrayField(TEXT("parameters"), Parameters);
	Payload->SetNumberField(TEXT("count"), Parameters.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListCollectionParameters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Index = 0;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	UMovieSceneMaterialParameterCollectionTrack* Track = nullptr;
	int32 Match = 0;
	for (UMovieSceneTrack* Master : MovieScene->GetMasterTracks())
	{
		UMovieSceneMaterialParameterCollectionTrack* CollectionTrack = Cast<UMovieSceneMaterialParameterCollectionTrack>(Master);
		if (!CollectionTrack)
		{
			continue;
		}
		if (Match == Index)
		{
			Track = CollectionTrack;
			break;
		}
		++Match;
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("parameter_fields"), _SequencerHandler::ParameterFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Parameters = Track
		? _SequencerHandler::ListSectionParameters(
			MovieScene,
			Cast<UMovieSceneParameterSection>(_SequencerHandler::FirstSection(Track)),
			Offset,
			Limit,
			&Fields,
			&Total)
		: TArray<TSharedPtr<FJsonValue>>();
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("collection"), Track && Track->MPC ? Track->MPC->GetPathName() : FString());
	Payload->SetArrayField(TEXT("parameters"), Parameters);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Parameters.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Parameters.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetCollectionParameters(const TSharedPtr<FJsonObject>& Params) const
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
	const FString CollectionPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("collection"));
	if (CollectionPath.IsEmpty() || CollectionPath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("collection must be an exact asset path"));
	}
	UObject* CollectionAsset = FUnrealMCPUtils::LoadAsset(CollectionPath, Error);
	UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(CollectionAsset);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(CollectionAsset ? TEXT("NotCollection") : TEXT("AssetNotFound"), CollectionAsset ? FString::Printf(TEXT("Asset '%s' is not a Material Parameter Collection"), *CollectionAsset->GetPathName()) : Error);
	}
	TArray<_SequencerHandler::ParameterEdit> Edits;
	const FUnrealMCPStatus EditStatus = _SequencerHandler::ParseParameterEdits(MovieScene, Params, true, Collection, Edits);
	if (!EditStatus.bOk)
	{
		return _SequencerHandler::FromStatus(EditStatus);
	}
	int32 Index = 0;
	FUnrealMCPResult IndexReadError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexReadError))
	{
		return IndexReadError;
	}
	if (Index < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index must be >= 0"));
	}
	TArray<UMovieSceneMaterialParameterCollectionTrack*> Tracks;
	for (UMovieSceneTrack* Master : MovieScene->GetMasterTracks())
	{
		if (UMovieSceneMaterialParameterCollectionTrack* CollectionTrack = Cast<UMovieSceneMaterialParameterCollectionTrack>(Master))
		{
			Tracks.Add(CollectionTrack);
		}
	}
	const bool bMissing = !Tracks.IsValidIndex(Index);
	bool bNeedsKeys = false;
	for (const _SequencerHandler::ParameterEdit& Edit : Edits)
	{
		bNeedsKeys |= !Edit.bClear;
	}
	if (bMissing && Index > 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("collection"), Collection->GetPathName());
		Details->SetNumberField(TEXT("index"), Index);
		Details->SetNumberField(TEXT("tracks_total"), Tracks.Num());
		Details->SetStringField(TEXT("hint"), TEXT("index must be less than tracks_total; use sequencer_list_collection_parameters or sequencer_list_tracks to inspect existing tracks"));
		return FUnrealMCPResult::Error(
			TEXT("TrackNotFound"),
			FString::Printf(TEXT("Material collection track index %d was not found"), Index),
			Details);
	}
	if (bMissing && !bNeedsKeys)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("collection"), Collection->GetPathName());
		Payload->SetArrayField(TEXT("parameters"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneMaterialParameterCollectionTrack* Track = bMissing ? MovieScene->AddMasterTrack<UMovieSceneMaterialParameterCollectionTrack>() : Tracks[Index];
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material collection track"));
	}
	Track->MPC = Collection;
	UMovieSceneParameterSection* Section = Cast<UMovieSceneParameterSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material collection section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Applied = _SequencerHandler::ApplyParameterEdits(MovieScene, Section, Edits);
	if (!Applied.bOk)
	{
		return _SequencerHandler::FromStatus(Applied);
	}
	const TArray<TSharedPtr<FJsonValue>> Parameters = _SequencerHandler::ListSectionParameters(MovieScene, Section);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetNumberField(TEXT("index"), bMissing ? 0 : Index);
	Payload->SetStringField(TEXT("collection"), Collection->GetPathName());
	Payload->SetArrayField(TEXT("parameters"), Parameters);
	Payload->SetNumberField(TEXT("count"), Parameters.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListLevelVisibility(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = LoadMovieScene(Params, Sequence, Code, Error);
	if (!MovieScene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Sections;
	if (UMovieSceneLevelVisibilityTrack* Track = MovieScene->FindMasterTrack<UMovieSceneLevelVisibilityTrack>())
	{
		const TArray<UMovieSceneSection*>& TrackSections = Track->GetAllSections();
		for (int32 Index = 0; Index < TrackSections.Num(); ++Index)
		{
			const UMovieSceneLevelVisibilitySection* Section = Cast<UMovieSceneLevelVisibilitySection>(TrackSections[Index]);
			if (!Section)
			{
				continue;
			}
			double Start = 0.0;
			double End = 0.0;
			_SequencerHandler::ReadSectionInclusive(MovieScene, Section, Start, End);
			TArray<TSharedPtr<FJsonValue>> Levels;
			for (const FName& LevelName : Section->GetLevelNames())
			{
				Levels.Add(MakeShared<FJsonValueString>(LevelName.ToString()));
			}
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("section"), Index);
			Json->SetStringField(TEXT("visibility"), Section->GetVisibility() == ELevelVisibility::Hidden ? TEXT("hidden") : TEXT("visible"));
			Json->SetArrayField(TEXT("levels"), Levels);
			Json->SetNumberField(TEXT("start"), Start);
			Json->SetNumberField(TEXT("end"), End);
			Sections.Add(MakeShared<FJsonValueObject>(Json));
		}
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
	Payload->SetArrayField(TEXT("sections"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetLevelVisibility(const TSharedPtr<FJsonObject>& Params) const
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
	if (!Params->TryGetArrayField(TEXT("sections"), Values) || !Values)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("sections is required"));
	}
	struct FVisibilityEdit
	{
		ELevelVisibility Visibility = ELevelVisibility::Visible;
		TArray<FName> Levels;
		double Start = 0.0;
		double End = 0.0;
	};
	TArray<FVisibilityEdit> Edits;
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each section must be an object"));
		}
		const FString Visibility = FUnrealMCPUtils::GetStringParam(*Object, TEXT("visibility"));
		FVisibilityEdit Edit;
		if (Visibility == TEXT("visible"))
		{
			Edit.Visibility = ELevelVisibility::Visible;
		}
		else if (Visibility == TEXT("hidden"))
		{
			Edit.Visibility = ELevelVisibility::Hidden;
		}
		else
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("visibility must be visible or hidden"));
		}
		const TArray<TSharedPtr<FJsonValue>>* LevelValues = nullptr;
		if (!(*Object)->TryGetArrayField(TEXT("levels"), LevelValues) || !LevelValues || LevelValues->Num() == 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("levels must be a non-empty array"));
		}
		TSet<FName> Seen;
		for (const TSharedPtr<FJsonValue>& LevelValue : *LevelValues)
		{
			FString LevelName;
			if (!LevelValue.IsValid() || !LevelValue->TryGetString(LevelName) || LevelName.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each level name must be a non-empty string"));
			}
			const FName Name(*LevelName);
			if (Seen.Contains(Name))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Level '%s' is repeated"), *LevelName));
			}
			Seen.Add(Name);
			Edit.Levels.Add(Name);
		}
		bool bHasStart = false;
		bool bHasEnd = false;
		if (!_SequencerHandler::ReadOptionalNumber(*Object, TEXT("start"), bHasStart, Edit.Start, Error) || !_SequencerHandler::ReadOptionalNumber(*Object, TEXT("end"), bHasEnd, Edit.End, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (!bHasStart || !bHasEnd)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and end are required"));
		}
		const FUnrealMCPStatus RangeStatus = FUnrealMCPUtils::ValidateInclusiveRange(MovieScene, Edit.Start, Edit.End);
		if (!RangeStatus.bOk)
		{
			return _SequencerHandler::FromStatus(RangeStatus);
		}
		Edits.Add(Edit);
	}
	UMovieSceneLevelVisibilityTrack* Existing = MovieScene->FindMasterTrack<UMovieSceneLevelVisibilityTrack>();
	if (!Existing && Edits.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetArrayField(TEXT("sections"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneLevelVisibilityTrack* Track = Existing ? Existing : MovieScene->AddMasterTrack<UMovieSceneLevelVisibilityTrack>();
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create level visibility track"));
	}
	TArray<UMovieSceneSection*> Previous = Track->GetAllSections();
	for (UMovieSceneSection* Section : Previous)
	{
		Track->RemoveSection(*Section);
		FUnrealMCPUtils::ReleaseToTransient(Section);
	}
	for (const FVisibilityEdit& Edit : Edits)
	{
		UMovieSceneLevelVisibilitySection* Section = NewObject<UMovieSceneLevelVisibilitySection>(Track, NAME_None, RF_Transactional);
		if (!Section)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create level visibility section"));
		}
		Section->SetVisibility(Edit.Visibility);
		Section->SetLevelNames(Edit.Levels);
		_SequencerHandler::WriteSectionInclusive(MovieScene, Section, Edit.Start, Edit.End);
		Track->AddSection(*Section);
	}
	TSharedPtr<FJsonObject> FullParams = MakeShared<FJsonObject>();
	FullParams->Values = Params->Values;
	FullParams->RemoveField(TEXT("offset"));
	FullParams->RemoveField(TEXT("limit"));
	const FUnrealMCPResult Listed = HandleListLevelVisibility(FullParams);
	if (!Listed.bOk)
	{
		return Listed;
	}
	return _SequencerHandler::FinishWrite(Sequence, Params, Listed.Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetSlomoKeys(const TSharedPtr<FJsonObject>& Params) const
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
	if (UMovieSceneSlomoTrack* Track = MovieScene->FindMasterTrack<UMovieSceneSlomoTrack>())
	{
		if (const UMovieSceneSlomoSection* Section = Cast<UMovieSceneSlomoSection>(_SequencerHandler::FirstSection(Track)))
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

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetSlomoKeys(const TSharedPtr<FJsonObject>& Params) const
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
	UMovieSceneSlomoTrack* Existing = MovieScene->FindMasterTrack<UMovieSceneSlomoTrack>();
	if (!Existing && Keys.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	TArray<FFrameNumber> Frames;
	TArray<float> Values;
	TArray<TSharedPtr<FJsonObject>> KeyObjects;
	for (const FUnrealMCPTimedKey& Key : Keys)
	{
		float Value = 0.f;
		if (!_SequencerHandler::ReadFinite(Key.Object, TEXT("value"), Value, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		Frames.Add(Key.Frame);
		Values.Add(Value);
		KeyObjects.Add(Key.Object);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::PrepareTransactional(MovieScene);
	UMovieSceneSlomoTrack* Track = Existing ? Existing : MovieScene->AddMasterTrack<UMovieSceneSlomoTrack>();
	if (!Track)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create slomo track"));
	}
	UMovieSceneSlomoSection* Section = Cast<UMovieSceneSlomoSection>(_SequencerHandler::EnsureSection(Track, MovieScene));
	if (!Section)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create slomo section"));
	}
	FUnrealMCPUtils::PrepareTransactional(Section);
	const FUnrealMCPStatus Written = FUnrealMCPUtils::ReplaceFloatChannelFromKeys(Section->FloatCurve, Frames, Values, KeyObjects, Interp);
	if (!Written.bOk)
	{
		return _SequencerHandler::FromStatus(Written);
	}
	FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetArrayField(TEXT("keys"), FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(MovieScene, Section->FloatCurve));
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleAddComponent(const TSharedPtr<FJsonObject>& Params) const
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
	const UClass* Class = _SequencerHandler::BindingClass(MovieScene, Guid);
	if (!Class || !Class->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("binding must be an actor"));
	}
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (ComponentName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	TSharedPtr<FJsonObject> BindingDetails;
	AActor* Actor = _SequencerHandler::ResolveBindingActor(
		Sequence, MovieScene, Guid, Code, Error, &BindingDetails);
	if (!Actor)
	{
		return FUnrealMCPResult::Error(Code, Error, BindingDetails);
	}
	UActorComponent* Component = _SequencerHandler::FindNamedComponent(Actor, ComponentName, Error);
	if (!Component)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
	}
	const FGuid Existing = _SequencerHandler::FindChildComponent(MovieScene, Guid, Component->GetName());
	if (Existing.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("BindingExists"), FString::Printf(TEXT("Component '%s' is already bound as %s"), *Component->GetName(), *_SequencerHandler::GuidString(Existing)));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FGuid ChildGuid;
	const FUnrealMCPStatus Created = _SequencerHandler::EnsureComponentBinding(Sequence, MovieScene, Guid, Component, Actor, true, ChildGuid);
	if (!Created.bOk)
	{
		return _SequencerHandler::FromStatus(Created);
	}
	const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(ChildGuid);
	TSharedPtr<FJsonObject> Payload = Possessable ? _SequencerHandler::PossessableJson(MovieScene, *Possessable) : MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	return _SequencerHandler::FinishWrite(Sequence, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleListProperties(const TSharedPtr<FJsonObject>& Params) const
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
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	TArray<UMovieSceneTrack*> Tracks;
	_SequencerHandler::CollectOwnerTracks(MovieScene, Guid, false, Tracks);
	struct FPropertyEntry
	{
		UMovieSceneTrack* Track = nullptr;
		FString Type;
		FString Path;
		int32 Index = 0;
	};
	TArray<FPropertyEntry> Listed;
	TMap<FString, int32> PathCounts;
	for (UMovieSceneTrack* Track : Tracks)
	{
		UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
		if (!PropertyTrack)
		{
			continue;
		}
		const FString Type = _SequencerHandler::TrackTypeName(Track);
		if (Type != TEXT("float") && Type != TEXT("bool") && Type != TEXT("vector") && Type != TEXT("color"))
		{
			continue;
		}
		const FString Path = PropertyTrack->GetPropertyPath().ToString();
		int32& Index = PathCounts.FindOrAdd(Path);
		Listed.Add({Track, Type, Path, Index});
		++Index;
	}

	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 End = Limit > 0 ? FMath::Min(Listed.Num(), Offset + Limit) : Listed.Num();

	TArray<TSharedPtr<FJsonValue>> Properties;
	for (int32 EntryIndex = Offset; EntryIndex < End; ++EntryIndex)
	{
		const FPropertyEntry& Entry = Listed[EntryIndex];
		const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Entry.Track);
		if (!PropertyTrack)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
		Json->SetStringField(TEXT("type"), Entry.Type);
		Json->SetStringField(TEXT("property"), PropertyTrack->GetPropertyName().ToString());
		Json->SetStringField(TEXT("property_path"), Entry.Path);
		Json->SetNumberField(TEXT("index"), Entry.Index);
		Json->SetNumberField(TEXT("key_count"), _SequencerHandler::CountTrackKeys(Entry.Track));
		Properties.Add(MakeShared<FJsonValueObject>(Json));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
	Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
	Payload->SetArrayField(TEXT("properties"), Properties);
	Payload->SetNumberField(TEXT("total"), Listed.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Properties.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Listed.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetPropertyKeys(const TSharedPtr<FJsonObject>& Params) const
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
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 TrackIndex0 = 0;
	FUnrealMCPResult TrackIndex0Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex0, TrackIndex0Error))
	{
		return TrackIndex0Error;
	}
	return _SequencerHandler::GetBindingPropertyKeys(Sequence, MovieScene, Guid, FUnrealMCPUtils::GetStringParam(Params, TEXT("property")), FUnrealMCPUtils::GetStringParam(Params, TEXT("property_path")), TrackIndex0, Offset, Limit);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetPropertyKeys(const TSharedPtr<FJsonObject>& Params) const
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
	int32 TrackIndex1 = 0;
	FUnrealMCPResult TrackIndex1Error;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), 0, 0, MAX_int32, TrackIndex1, TrackIndex1Error))
	{
		return TrackIndex1Error;
	}
	return _SequencerHandler::SetBindingPropertyKeys(Sequence, MovieScene, Params, Guid, FUnrealMCPUtils::GetStringParam(Params, TEXT("property")), FUnrealMCPUtils::GetStringParam(Params, TEXT("property_path")), TrackIndex1, Keys, Interp);
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleGetCameraKeys(const TSharedPtr<FJsonObject>& Params) const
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
	const FUnrealMCPStatus Found = _SequencerHandler::RequireBinding(MovieScene, Guid);
	if (!Found.bOk)
	{
		return _SequencerHandler::FromStatus(Found);
	}
	FString PropertyName;
	FString PropertyPath;
	if (!_SequencerHandler::CameraProperty(FUnrealMCPUtils::GetStringParam(Params, TEXT("property")), PropertyName, PropertyPath))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property must be focal_length, aperture, or focus_distance"));
	}
	FGuid CameraBinding;
	const FUnrealMCPStatus CameraStatus = _SequencerHandler::ResolveCameraBinding(Sequence, MovieScene, Guid, false, CameraBinding);
	if (!CameraStatus.bOk)
	{
		return _SequencerHandler::FromStatus(CameraStatus);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	if (!CameraBinding.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
		Payload->SetStringField(TEXT("property"), FUnrealMCPUtils::GetStringParam(Params, TEXT("property")));
		Payload->SetArrayField(TEXT("keys"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("total"), 0);
		Payload->SetNumberField(TEXT("offset"), 0);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), 0);
		Payload->SetBoolField(TEXT("truncated"), false);
		return FUnrealMCPResult::Ok(Payload);
	}
	FUnrealMCPResult Result = _SequencerHandler::GetBindingPropertyKeys(
		Sequence,
		MovieScene,
		CameraBinding,
		PropertyName,
		PropertyPath,
		0,
		Offset,
		Limit);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("property"), FUnrealMCPUtils::GetStringParam(Params, TEXT("property")));
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPSequencerHandler::HandleSetCameraKeys(const TSharedPtr<FJsonObject>& Params) const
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
	FString PropertyName;
	FString PropertyPath;
	const FString PropertyKey = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (!_SequencerHandler::CameraProperty(PropertyKey, PropertyName, PropertyPath))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property must be focal_length, aperture, or focus_distance"));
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
	FGuid CameraBinding;
	const FUnrealMCPStatus PreviewStatus = _SequencerHandler::ResolveCameraBinding(Sequence, MovieScene, Guid, false, CameraBinding);
	if (!PreviewStatus.bOk)
	{
		return _SequencerHandler::FromStatus(PreviewStatus);
	}
	if (!CameraBinding.IsValid() && Keys.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), _SequencerHandler::GuidString(Guid));
		Payload->SetStringField(TEXT("property"), PropertyKey);
		Payload->SetArrayField(TEXT("keys"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!CameraBinding.IsValid())
	{
		if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		const FUnrealMCPStatus CameraStatus = _SequencerHandler::ResolveCameraBinding(Sequence, MovieScene, Guid, true, CameraBinding);
		if (!CameraStatus.bOk)
		{
			return _SequencerHandler::FromStatus(CameraStatus);
		}
	}
	FUnrealMCPResult Result = _SequencerHandler::SetBindingPropertyKeys(Sequence, MovieScene, Params, CameraBinding, PropertyName, PropertyPath, 0, Keys, Interp);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("property"), PropertyKey);
	}
	return Result;
}
