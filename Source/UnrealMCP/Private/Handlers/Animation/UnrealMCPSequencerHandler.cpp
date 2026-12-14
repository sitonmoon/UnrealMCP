#include "Handlers/Animation/UnrealMCPSequencerHandler.h"
#include "Handlers/Animation/UnrealMCPSequencerHandlerShared.h"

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

namespace _SequencerHandler
{
	FUnrealMCPResult SectionNotFoundError(int32 Index, int32 Count){
		TArray<FString> Candidates;
		for (int32 Candidate = 0; Candidate < Count && Candidates.Num() < 5; ++Candidate)
		{
			Candidates.Add(FString::FromInt(Candidate));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(TEXT("section"), FString::FromInt(Index), Candidates);
		Details->SetNumberField(TEXT("requested_index"), Index);
		Details->SetNumberField(TEXT("section_count"), Count);
		return FUnrealMCPResult::Error(
			TEXT("SectionNotFound"),
			FString::Printf(TEXT("Section %d was not found (%d sections)"), Index, Count),
			Details);
	}

	FString GuidString(const FGuid& Guid){
		return Guid.IsValid() ? Guid.ToString(EGuidFormats::DigitsWithHyphens) : FString();
	}

	TWeakObjectPtr<ULevelSequence> CurrentSequence;

	TSharedPtr<FJsonObject> BindingNotFoundDetails(
		UMovieScene* MovieScene,
		const FGuid& Guid){
		TArray<TSharedPtr<FJsonValue>> Bindings;
		int32 Total = 0;
		if (MovieScene)
		{
			for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
			{
				const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
				++Total;
				if (Bindings.Num() < 20)
				{
					TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
					Item->SetStringField(TEXT("name"), Possessable.GetName());
					Item->SetStringField(
						TEXT("guid"),
						GuidString(Possessable.GetGuid()));
					Item->SetStringField(TEXT("type"), TEXT("possessable"));
					Bindings.Add(MakeShareable(new FJsonValueObject(Item)));
				}
			}
			for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
			{
				const FMovieSceneSpawnable& Spawnable = MovieScene->GetSpawnable(Index);
				++Total;
				if (Bindings.Num() < 20)
				{
					TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
					Item->SetStringField(TEXT("name"), Spawnable.GetName());
					Item->SetStringField(
						TEXT("guid"),
						GuidString(Spawnable.GetGuid()));
					Item->SetStringField(TEXT("type"), TEXT("spawnable"));
					Bindings.Add(MakeShareable(new FJsonValueObject(Item)));
				}
			}
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("binding"),
			GuidString(Guid),
			TArray<FString>());
		Details->SetArrayField(TEXT("available_bindings"), Bindings);
		Details->SetNumberField(TEXT("binding_total"), Total);
		Details->SetStringField(
			TEXT("hint"),
			TEXT("Use sequencer.list_bindings to read binding guids and names"));
		return Details;
	}

	TArray<FString> BindingCandidates(UMovieScene* MovieScene){
		TArray<FString> Names;
		if (!MovieScene)
		{
			return Names;
		}
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			Names.AddUnique(MovieScene->GetPossessable(Index).GetName());
		}
		for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
		{
			Names.AddUnique(MovieScene->GetSpawnable(Index).GetName());
		}
		return Names;
	}

	bool ParseGuid(const FString& Text, FGuid& OutGuid){
		return FGuid::Parse(Text, OutGuid) && OutGuid.IsValid();
	}

	FUnrealMCPResult FromStatus(const FUnrealMCPStatus& Status){
		return FUnrealMCPResult::Error(Status.Code, Status.Message, Status.Details);
	}

	FUnrealMCPResult RejectIfPlaying(){
		if (FUnrealMCPUtils::IsPlayActive())
		{
			return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
		}
		return FUnrealMCPResult::Ok();
	}

	bool EnsureLevelSequenceEditor(FString& OutError){
		if (FModuleManager::Get().LoadModule(TEXT("LevelSequenceEditor")))
		{
			return true;
		}
		OutError = TEXT("LevelSequenceEditor module is not available");
		return false;
	}

	void ReadSectionInclusive(const UMovieScene* MovieScene, const UMovieSceneSection* Section, double& OutStart, double& OutEnd){
		if (!Section)
		{
			OutStart = 0.0;
			OutEnd = 0.0;
			return;
		}
		FUnrealMCPUtils::ReadInclusiveRange(MovieScene, Section->GetRange(), OutStart, OutEnd);
	}

	void WriteSectionInclusive(const UMovieScene* MovieScene, UMovieSceneSection* Section, double Start, double End){
		const FFrameNumber StartFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Start);
		const FFrameNumber EndFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, End);
		Section->SetRange(TRange<FFrameNumber>(StartFrame, EndFrame + 1));
	}

	TSharedPtr<FJsonObject> RateJson(const FFrameRate& Rate){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("numerator"), Rate.Numerator);
		Json->SetNumberField(TEXT("denominator"), Rate.Denominator);
		return Json;
	}

	TSharedPtr<FJsonObject> InfoJson(const ULevelSequence* Sequence){
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Sequence ? Sequence->GetName() : FString());
		Json->SetStringField(TEXT("path"), Sequence ? Sequence->GetPathName() : FString());
		double Start = 0.0;
		double End = 0.0;
		if (MovieScene)
		{
			FUnrealMCPUtils::ReadPlaybackRange(MovieScene, Start, End);
			Json->SetObjectField(TEXT("display_rate"), RateJson(MovieScene->GetDisplayRate()));
			Json->SetObjectField(TEXT("tick_resolution"), RateJson(MovieScene->GetTickResolution()));
			Json->SetNumberField(TEXT("binding_count"), MovieScene->GetPossessableCount() + MovieScene->GetSpawnableCount());
			Json->SetNumberField(TEXT("master_track_count"), MovieScene->GetMasterTracks().Num());
		}
		Json->SetNumberField(TEXT("start"), Start);
		Json->SetNumberField(TEXT("end"), End);
		const UBlueprint* Director = Sequence ? Sequence->GetDirectorBlueprint() : nullptr;
		Json->SetStringField(TEXT("director"), Director ? Director->GetPathName() : FString());
		return Json;
	}

	void NotifyOpenSequencers(ULevelSequence* Sequence){
		if (!Sequence || !FModuleManager::Get().IsModuleLoaded(TEXT("Sequencer")))
		{
			return;
		}
		for (const TWeakPtr<ISequencer>& Weak : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = Weak.Pin();
			if (Sequencer.IsValid() && Sequencer->GetRootMovieSceneSequence() == Sequence)
			{
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
			}
		}
	}

	FUnrealMCPResult FinishWrite(ULevelSequence* Sequence, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload){
		NotifyOpenSequencers(Sequence);
		return FUnrealMCPUtils::FinishAssetWrite(Sequence, Params, Payload, false);
	}

	FString TrackTypeName(const UMovieSceneTrack* Track){
		if (!Track)
		{
			return TEXT("other");
		}
		if (Track->IsA<UMovieScene3DTransformTrack>())
		{
			return TEXT("transform");
		}
		if (Track->IsA<UMovieSceneVisibilityTrack>())
		{
			return TEXT("visibility");
		}
		if (Track->IsA<UMovieSceneSkeletalAnimationTrack>())
		{
			return TEXT("animation");
		}
		if (Track->IsA<UMovieSceneCameraCutTrack>())
		{
			return TEXT("camera_cut");
		}
		if (Track->IsA<UMovieSceneEventTrack>())
		{
			return TEXT("event");
		}
		if (Track->IsA<UMovieSceneAudioTrack>())
		{
			return TEXT("audio");
		}
		if (Track->IsA<UMovieSceneFadeTrack>())
		{
			return TEXT("fade");
		}
		if (Track->IsA<UMovieSceneCinematicShotTrack>())
		{
			return TEXT("shot");
		}
		if (Track->IsA<UMovieSceneSubTrack>())
		{
			return TEXT("subsequence");
		}
		if (Track->IsA<UMovieSceneSpawnTrack>())
		{
			return TEXT("spawn");
		}
		if (Track->IsA<UMovieScene3DAttachTrack>())
		{
			return TEXT("attach");
		}
		if (Track->IsA<UMovieSceneComponentMaterialTrack>())
		{
			return TEXT("material");
		}
		if (Track->IsA<UMovieSceneMaterialParameterCollectionTrack>())
		{
			return TEXT("material_collection");
		}
		if (Track->IsA<UMovieSceneLevelVisibilityTrack>())
		{
			return TEXT("level_visibility");
		}
		if (Track->IsA<UMovieSceneSlomoTrack>())
		{
			return TEXT("slomo");
		}
		if (Track->IsA<UMovieSceneFloatTrack>())
		{
			return TEXT("float");
		}
		if (Track->IsA<UMovieSceneBoolTrack>())
		{
			return TEXT("bool");
		}
		if (Track->IsA<UMovieSceneVectorTrack>())
		{
			return TEXT("vector");
		}
		if (Track->IsA<UMovieSceneColorTrack>())
		{
			return TEXT("color");
		}
		return TEXT("other");
	}

	TrackOwner TrackOwnerKind(const FString& Type){
		if (Type == TEXT("transform") || Type == TEXT("visibility") || Type == TEXT("animation") || Type == TEXT("spawn")
			|| Type == TEXT("attach") || Type == TEXT("material") || Type == TEXT("float") || Type == TEXT("bool")
			|| Type == TEXT("vector") || Type == TEXT("color"))
		{
			return TrackOwner::Binding;
		}
		if (Type == TEXT("camera_cut") || Type == TEXT("audio") || Type == TEXT("fade") || Type == TEXT("subsequence") || Type == TEXT("shot")
			|| Type == TEXT("material_collection") || Type == TEXT("level_visibility") || Type == TEXT("slomo"))
		{
			return TrackOwner::Master;
		}
		return TrackOwner::Either;
	}

	bool IsKnownTrackType(const FString& Type){
		return Type == TEXT("transform") || Type == TEXT("visibility") || Type == TEXT("animation")
			|| Type == TEXT("camera_cut") || Type == TEXT("event") || Type == TEXT("audio")
			|| Type == TEXT("fade") || Type == TEXT("subsequence") || Type == TEXT("shot")
			|| Type == TEXT("spawn") || Type == TEXT("attach") || Type == TEXT("material")
			|| Type == TEXT("material_collection") || Type == TEXT("level_visibility") || Type == TEXT("slomo")
			|| Type == TEXT("float") || Type == TEXT("bool") || Type == TEXT("vector") || Type == TEXT("color")
			|| Type == TEXT("other");
	}

	int32 CountTrackKeys(const UMovieSceneTrack* Track){
		if (!Track)
		{
			return 0;
		}
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		if (Sections.Num() == 0 || !Sections[0])
		{
			return 0;
		}
		if (const UMovieScene3DTransformSection* Transform = Cast<UMovieScene3DTransformSection>(Sections[0]))
		{
			if (const FMovieSceneFloatChannel* Channel = Transform->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0))
			{
				return Channel->GetNumKeys();
			}
		}
		if (const UMovieSceneBoolSection* BoolSection = Cast<UMovieSceneBoolSection>(Sections[0]))
		{
			return BoolSection->GetChannel().GetNumKeys();
		}
		if (const UMovieSceneFadeSection* Fade = Cast<UMovieSceneFadeSection>(Sections[0]))
		{
			return Fade->FloatCurve.GetNumKeys();
		}
		if (const UMovieSceneEventTriggerSection* EventSection = Cast<UMovieSceneEventTriggerSection>(Sections[0]))
		{
			return EventSection->EventChannel.GetNumKeys();
		}
		if (const UMovieSceneSlomoSection* Slomo = Cast<UMovieSceneSlomoSection>(Sections[0]))
		{
			return Slomo->FloatCurve.GetNumKeys();
		}
		if (const FMovieSceneFloatChannel* Channel = Sections[0]->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0))
		{
			return Channel->GetNumKeys();
		}
		return Sections.Num();
	}

	const TArray<FString>& BindingFieldNames(){
		static const TArray<FString> Names = {
			TEXT("id"),
			TEXT("name"),
			TEXT("class"),
			TEXT("kind"),
			TEXT("parent"),
			TEXT("children"),
		};
		return Names;
	}

	const TArray<FString>& TrackFieldNames(){
		static const TArray<FString> Names = {
			TEXT("binding"),
			TEXT("master"),
			TEXT("type"),
			TEXT("index"),
			TEXT("class"),
			TEXT("section_count"),
			TEXT("key_count"),
			TEXT("property"),
			TEXT("path"),
			TEXT("material_index"),
			TEXT("collection"),
		};
		return Names;
	}

	const TArray<FString>& ParameterFieldNames(){
		static const TArray<FString> Names = {
			TEXT("name"),
			TEXT("type"),
			TEXT("keys"),
			TEXT("count"),
		};
		return Names;
	}

	TSharedPtr<FJsonObject> TrackJson(const UMovieSceneTrack* Track, const FGuid& Binding, bool bMaster, int32 Index, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Fields || Fields->Matches(TEXT("binding")))
		{
			Json->SetStringField(TEXT("binding"), GuidString(Binding));
		}
		if (!Fields || Fields->Matches(TEXT("master")))
		{
			Json->SetBoolField(TEXT("master"), bMaster);
		}
		if (!Fields || Fields->Matches(TEXT("type")))
		{
			Json->SetStringField(TEXT("type"), TrackTypeName(Track));
		}
		if (!Fields || Fields->Matches(TEXT("index")))
		{
			Json->SetNumberField(TEXT("index"), Index);
		}
		if (!Fields || Fields->Matches(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Track && Track->GetClass() ? Track->GetClass()->GetPathName() : FString());
		}
		if (!Fields || Fields->Matches(TEXT("section_count")))
		{
			Json->SetNumberField(TEXT("section_count"), Track ? Track->GetAllSections().Num() : 0);
		}
		if (!Fields || Fields->Matches(TEXT("key_count")))
		{
			Json->SetNumberField(TEXT("key_count"), CountTrackKeys(Track));
		}
		if (const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track))
		{
			if (!Fields || Fields->Matches(TEXT("property")))
			{
				Json->SetStringField(TEXT("property"), PropertyTrack->GetPropertyName().ToString());
			}
			if (!Fields || Fields->Matches(TEXT("path")))
			{
				Json->SetStringField(TEXT("path"), PropertyTrack->GetPropertyPath().ToString());
			}
		}
		if (const UMovieSceneComponentMaterialTrack* MaterialTrack = Cast<UMovieSceneComponentMaterialTrack>(Track))
		{
			if (!Fields || Fields->Matches(TEXT("material_index")))
			{
				Json->SetNumberField(TEXT("material_index"), MaterialTrack->GetMaterialIndex());
			}
		}
		if (const UMovieSceneMaterialParameterCollectionTrack* CollectionTrack = Cast<UMovieSceneMaterialParameterCollectionTrack>(Track))
		{
			if (!Fields || Fields->Matches(TEXT("collection")))
			{
				Json->SetStringField(TEXT("collection"), CollectionTrack->MPC ? CollectionTrack->MPC->GetPathName() : FString());
			}
		}
		return Json;
	}

	void ApplyPage(int32 Total, int32 Offset, int32 Limit, int32& OutStart, int32& OutEnd){
		OutStart = FMath::Clamp(Offset, 0, Total);
		OutEnd = Limit > 0 ? FMath::Min(Total, OutStart + Limit) : Total;
	}

	void AppendTracks(const TArray<UMovieSceneTrack*>& Tracks, const FGuid& Binding, bool bMaster, TrackPage& Page){
		TMap<FString, int32> TypeCounts;
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (!Track)
			{
				continue;
			}
			const FString Type = TrackTypeName(Track);
			int32& Index = TypeCounts.FindOrAdd(Type);
			const int32 AbsoluteIndex = Page.Seen++;
			if (AbsoluteIndex >= Page.Offset
				&& (Page.Limit <= 0 || AbsoluteIndex < Page.Offset + Page.Limit))
			{
				Page.Rows.Add(MakeShared<FJsonValueObject>(
					TrackJson(Track, Binding, bMaster, Index, Page.Fields)));
			}
			++Index;
		}
	}

	TArray<FGuid> ChildBindings(UMovieScene* MovieScene, const FGuid& Guid){
		TArray<FGuid> Children;
		if (const FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(Guid))
		{
			Children.Append(Spawnable->GetChildPossessables());
		}
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
			if (Possessable.GetParent() == Guid)
			{
				Children.AddUnique(Possessable.GetGuid());
			}
		}
		return Children;
	}

	ChildMap BuildChildMap(UMovieScene* MovieScene){
		ChildMap Map;
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
			Map.FindOrAdd(Possessable.GetParent()).AddUnique(Possessable.GetGuid());
		}
		for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
		{
			const FMovieSceneSpawnable& Spawnable = MovieScene->GetSpawnable(Index);
			for (const FGuid& Child : Spawnable.GetChildPossessables())
			{
				Map.FindOrAdd(Spawnable.GetGuid()).AddUnique(Child);
			}
		}
		return Map;
	}

	TSharedPtr<FJsonObject> BindingJson(UMovieScene* MovieScene, const FGuid& Guid, const FString& Name, const UClass* Class, const FString& Kind, const FGuid& Parent, const FUnrealMCPJsonFieldSet* Fields, const ChildMap* ChildMap){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Fields || Fields->Matches(TEXT("id")))
		{
			Json->SetStringField(TEXT("id"), GuidString(Guid));
		}
		if (!Fields || Fields->Matches(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Name);
		}
		if (!Fields || Fields->Matches(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Class ? Class->GetPathName() : FString());
		}
		if (!Fields || Fields->Matches(TEXT("kind")))
		{
			Json->SetStringField(TEXT("kind"), Kind);
		}
		if (!Fields || Fields->Matches(TEXT("parent")))
		{
			Json->SetStringField(TEXT("parent"), GuidString(Parent));
		}
		if (!Fields || Fields->Matches(TEXT("children")))
		{
			TArray<TSharedPtr<FJsonValue>> Children;
			if (ChildMap)
			{
				if (const TArray<FGuid>* ChildGuids = ChildMap->Find(Guid))
				{
					for (const FGuid& Child : *ChildGuids)
					{
						Children.Add(MakeShared<FJsonValueString>(GuidString(Child)));
					}
				}
			}
			else
			{
				for (const FGuid& Child : ChildBindings(MovieScene, Guid))
				{
					Children.Add(MakeShared<FJsonValueString>(GuidString(Child)));
				}
			}
			Json->SetArrayField(TEXT("children"), Children);
		}
		return Json;
	}

	TSharedPtr<FJsonObject> PossessableJson(UMovieScene* MovieScene, const FMovieScenePossessable& Possessable, const FUnrealMCPJsonFieldSet* Fields, const ChildMap* ChildMap){
		return BindingJson(MovieScene, Possessable.GetGuid(), Possessable.GetName(), Possessable.GetPossessedObjectClass(), TEXT("possessable"), Possessable.GetParent(), Fields, ChildMap);
	}

	TSharedPtr<FJsonObject> SpawnableJson(UMovieScene* MovieScene, const FMovieSceneSpawnable& Spawnable, const FUnrealMCPJsonFieldSet* Fields, const ChildMap* ChildMap){
		const UObject* Template = Spawnable.GetObjectTemplate();
		return BindingJson(MovieScene, Spawnable.GetGuid(), Spawnable.GetName(), Template ? Template->GetClass() : nullptr, TEXT("spawnable"), FGuid(), Fields, ChildMap);
	}

	bool FindBindingRecord(UMovieScene* MovieScene, const FGuid& Guid, FMovieScenePossessable*& OutPossessable, FMovieSceneSpawnable*& OutSpawnable){
		OutPossessable = MovieScene->FindPossessable(Guid);
		OutSpawnable = OutPossessable ? nullptr : MovieScene->FindSpawnable(Guid);
		return OutPossessable || OutSpawnable;
	}

	const UClass* BindingClass(UMovieScene* MovieScene, const FGuid& Guid){
		if (const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Guid))
		{
			return Possessable->GetPossessedObjectClass();
		}
		if (const FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(Guid))
		{
			const UObject* Template = Spawnable->GetObjectTemplate();
			return Template ? Template->GetClass() : nullptr;
		}
		return nullptr;
	}

	bool IsCameraClass(const UClass* Class){
		return Class && (Class->IsChildOf(ACameraActor::StaticClass()) || Class->IsChildOf(UCameraComponent::StaticClass()));
	}

	FUnrealMCPStatus ParseBindingGuid(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, FGuid& OutGuid, bool& bPresent){
		bPresent = Params.IsValid() && Params->HasField(Key);
		OutGuid.Invalidate();
		if (!bPresent)
		{
			if (bRequired)
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s is required"), Key));
			}
			return FUnrealMCPStatus::Ok();
		}
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, Key);
		if (Text.IsEmpty())
		{
			if (bRequired)
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s is required"), Key));
			}
			return FUnrealMCPStatus::Ok();
		}
		if (!ParseGuid(Text, OutGuid))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s must be a binding guid"), Key));
		}
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus RequireBinding(UMovieScene* MovieScene, const FGuid& Guid){
		if (!MovieScene->FindPossessable(Guid) && !MovieScene->FindSpawnable(Guid))
		{
			return FUnrealMCPStatus::Fail(
				TEXT("BindingNotFound"),
				FString::Printf(
					TEXT("Binding '%s' was not found"),
					*GuidString(Guid)),
				BindingNotFoundDetails(MovieScene, Guid));
		}
		return FUnrealMCPStatus::Ok();
	}

	void CollectOwnerTracks(UMovieScene* MovieScene, const FGuid& Binding, bool bMaster, TArray<UMovieSceneTrack*>& OutTracks){
		if (bMaster)
		{
			OutTracks.Append(MovieScene->GetMasterTracks());
			return;
		}
		if (FMovieSceneBinding* Found = MovieScene->FindBinding(Binding))
		{
			OutTracks.Append(Found->GetTracks());
		}
	}

	FUnrealMCPStatus FindTypedTrack(UMovieScene* MovieScene, const FString& Type, const FGuid& Binding, bool bBindingSpecified, int32 Index, TrackRef& OutTrack){
		if (!IsKnownTrackType(Type) || Type == TEXT("other"))
		{
			if (Type != TEXT("other"))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("type is not a sequencer track type"));
			}
		}
		const TrackOwner Owner = TrackOwnerKind(Type);
		if (Owner == TrackOwner::Binding && !bBindingSpecified)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("binding is required"));
		}
		if (Owner == TrackOwner::Master && bBindingSpecified)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("binding is not used for this track type"));
		}
		if (bBindingSpecified)
		{
			const FUnrealMCPStatus Found = RequireBinding(MovieScene, Binding);
			if (!Found.bOk)
			{
				return Found;
			}
		}
		if (Index < 0)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("index must be >= 0"));
		}

		TArray<UMovieSceneTrack*> Tracks;
		const bool bSearchMaster = !bBindingSpecified;
		CollectOwnerTracks(MovieScene, Binding, bSearchMaster, Tracks);
		int32 Match = 0;
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (!Track || TrackTypeName(Track) != Type)
			{
				continue;
			}
			if (Match == Index)
			{
				OutTrack.Track = Track;
				OutTrack.Binding = bSearchMaster ? FGuid() : Binding;
				OutTrack.bMaster = bSearchMaster;
				OutTrack.Index = Index;
				OutTrack.Type = Type;
				return FUnrealMCPStatus::Ok();
			}
			++Match;
		}

		int32 TypeCount = 0;
		TArray<TSharedPtr<FJsonValue>> AvailableTypes;
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (!Track)
			{
				continue;
			}
			const FString TrackType = TrackTypeName(Track);
			if (TrackType == Type)
			{
				++TypeCount;
			}
			bool bListed = false;
			for (const TSharedPtr<FJsonValue>& Value : AvailableTypes)
			{
				if (Value.IsValid() && Value->AsString() == TrackType)
				{
					bListed = true;
					break;
				}
			}
			if (!bListed)
			{
				AvailableTypes.Add(MakeShared<FJsonValueString>(TrackType));
			}
		}
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("track_type"), Type);
		Details->SetNumberField(TEXT("index"), Index);
		Details->SetNumberField(TEXT("track_type_count"), TypeCount);
		Details->SetStringField(TEXT("scope"), bSearchMaster ? TEXT("master") : TEXT("binding"));
		if (bBindingSpecified)
		{
			Details->SetStringField(TEXT("binding"), Binding.ToString());
		}
		Details->SetArrayField(TEXT("available_track_types"), AvailableTypes);
		Details->SetStringField(
			TEXT("hint"),
			TypeCount > 0
				? TEXT("index must be less than track_type_count; use sequencer_list_tracks to inspect existing tracks")
				: TEXT("no track of this type exists on the target; create one first or use sequencer_list_tracks to inspect existing tracks"));
		return FUnrealMCPStatus::Fail(
			TEXT("TrackNotFound"),
			FString::Printf(TEXT("Track type '%s' index %d was not found"), *Type, Index),
			Details);
	}

	UMovieSceneSection* FirstSection(UMovieSceneTrack* Track){
		const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
		return Sections.Num() > 0 ? Sections[0] : nullptr;
	}

	UMovieSceneSection* EnsureSection(UMovieSceneTrack* Track, UMovieScene* MovieScene){
		if (UMovieSceneSection* Section = FirstSection(Track))
		{
			return Section;
		}
		UMovieSceneSection* Section = Track->CreateNewSection();
		if (!Section)
		{
			return nullptr;
		}
		Section->SetRange(MovieScene->GetPlaybackRange());
		Track->AddSection(*Section);
		return Section;
	}

	bool ReadVector3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FVector& OutValue, FString& OutError){
		const TSharedPtr<FJsonObject>* Child = nullptr;
		if (!Object->TryGetObjectField(Field, Child) || !Child || !Child->IsValid())
		{
			OutError = FString::Printf(TEXT("%s must be an object with x, y, and z"), Field);
			return false;
		}
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;
		if (!(*Child)->TryGetNumberField(TEXT("x"), X) || !(*Child)->TryGetNumberField(TEXT("y"), Y) || !(*Child)->TryGetNumberField(TEXT("z"), Z)
			|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
		{
			OutError = FString::Printf(TEXT("%s requires finite x, y, and z"), Field);
			return false;
		}
		OutValue = FVector(X, Y, Z);
		return true;
	}

	bool ReadRotator(const TSharedPtr<FJsonObject>& Object, FRotator& OutValue, FString& OutError){
		const TSharedPtr<FJsonObject>* Child = nullptr;
		if (!Object->TryGetObjectField(TEXT("rotation"), Child) || !Child || !Child->IsValid())
		{
			OutError = TEXT("rotation must be an object with pitch, yaw, and roll");
			return false;
		}
		double Pitch = 0.0;
		double Yaw = 0.0;
		double Roll = 0.0;
		if (!(*Child)->TryGetNumberField(TEXT("pitch"), Pitch) || !(*Child)->TryGetNumberField(TEXT("yaw"), Yaw) || !(*Child)->TryGetNumberField(TEXT("roll"), Roll)
			|| !FMath::IsFinite(Pitch) || !FMath::IsFinite(Yaw) || !FMath::IsFinite(Roll))
		{
			OutError = TEXT("rotation requires finite pitch, yaw, and roll");
			return false;
		}
		OutValue = FRotator(Pitch, Yaw, Roll);
		return true;
	}

	float EvaluateFloat(const FMovieSceneFloatChannel* Channel, FFrameNumber Frame, float Fallback){
		float Value = Fallback;
		if (Channel)
		{
			Channel->Evaluate(Frame, Value);
		}
		return Value;
	}

	TArray<TSharedPtr<FJsonValue>> TransformKeysJson(const UMovieScene* MovieScene, const UMovieScene3DTransformSection* Section, int32 Offset, int32 Limit, int32* OutTotal){
		TArray<TSharedPtr<FJsonValue>> Keys;
		if (!Section)
		{
			if (OutTotal)
			{
				*OutTotal = 0;
			}
			return Keys;
		}
		TArray<FFrameNumber> Frames;
		for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
		{
			const FMovieSceneFloatChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(ChannelIndex);
			if (!Channel)
			{
				continue;
			}
			for (FFrameNumber Frame : Channel->GetData().GetTimes())
			{
				Frames.AddUnique(Frame);
			}
		}
		Frames.Sort();
		const int32 Total = Frames.Num();
		if (OutTotal)
		{
			*OutTotal = Total;
		}
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
		for (int32 FrameIndex = Start; FrameIndex < End; ++FrameIndex)
		{
			const FFrameNumber Frame = Frames[FrameIndex];
			const FMovieSceneFloatChannel* Channels[9];
			for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
			{
				Channels[ChannelIndex] = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(ChannelIndex);
			}
			TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
			Key->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(FVector(
				EvaluateFloat(Channels[0], Frame, 0.f),
				EvaluateFloat(Channels[1], Frame, 0.f),
				EvaluateFloat(Channels[2], Frame, 0.f))));
			Key->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(FRotator(
				EvaluateFloat(Channels[4], Frame, 0.f),
				EvaluateFloat(Channels[5], Frame, 0.f),
				EvaluateFloat(Channels[3], Frame, 0.f))));
			Key->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(FVector(
				EvaluateFloat(Channels[6], Frame, 1.f),
				EvaluateFloat(Channels[7], Frame, 1.f),
				EvaluateFloat(Channels[8], Frame, 1.f))));
			if (Channels[0])
			{
				FUnrealMCPUtils::TryAppendFloatTangentAtFrame(*Channels[0], Frame, Key);
			}
			Keys.Add(MakeShared<FJsonValueObject>(Key));
		}
		return Keys;
	}

	TArray<TSharedPtr<FJsonValue>> BoolKeysJson(const UMovieScene* MovieScene, const FMovieSceneBoolChannel& Channel){
		TArray<TSharedPtr<FJsonValue>> Keys;
		const TMovieSceneChannelData<const bool> Data = Channel.GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		const TArrayView<const bool> Values = Data.GetValues();
		for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
		{
			TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
			Key->SetBoolField(TEXT("value"), Values[Index]);
			Keys.Add(MakeShared<FJsonValueObject>(Key));
		}
		return Keys;
	}

	FUnrealMCPStatus WriteTransformKeys(UMovieScene* MovieScene, UMovieScene3DTransformSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp){
		Section->SetMask(FMovieSceneTransformMask(EMovieSceneTransformChannel::AllTransform));
		FMovieSceneFloatChannel* Channels[9];
		for (int32 Index = 0; Index < 9; ++Index)
		{
			Channels[Index] = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(Index);
			if (!Channels[Index])
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("transform section is missing a channel"));
			}
		}
		TArray<FFrameNumber> Frames;
		TArray<float> Location[3];
		TArray<float> Rotation[3];
		TArray<float> Scale[3];
		TArray<TSharedPtr<FJsonObject>> KeyObjects;
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			FVector LocationValue = FVector::ZeroVector;
			FRotator RotationValue = FRotator::ZeroRotator;
			FVector ScaleValue = FVector::OneVector;
			FString Error;
			if (!ReadVector3(Key.Object, TEXT("location"), LocationValue, Error) || !ReadRotator(Key.Object, RotationValue, Error) || !ReadVector3(Key.Object, TEXT("scale"), ScaleValue, Error))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error);
			}
			Frames.Add(Key.Frame);
			Location[0].Add(LocationValue.X);
			Location[1].Add(LocationValue.Y);
			Location[2].Add(LocationValue.Z);
			Rotation[0].Add(RotationValue.Roll);
			Rotation[1].Add(RotationValue.Pitch);
			Rotation[2].Add(RotationValue.Yaw);
			Scale[0].Add(ScaleValue.X);
			Scale[1].Add(ScaleValue.Y);
			Scale[2].Add(ScaleValue.Z);
			KeyObjects.Add(Key.Object);
		}
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FUnrealMCPStatus LocationStatus = FUnrealMCPUtils::ReplaceFloatChannelFromKeys(*Channels[Index], Frames, Location[Index], KeyObjects, Interp);
			const FUnrealMCPStatus RotationStatus = LocationStatus.bOk ? FUnrealMCPUtils::ReplaceFloatChannelFromKeys(*Channels[Index + 3], Frames, Rotation[Index], KeyObjects, Interp) : LocationStatus;
			const FUnrealMCPStatus ScaleStatus = RotationStatus.bOk ? FUnrealMCPUtils::ReplaceFloatChannelFromKeys(*Channels[Index + 6], Frames, Scale[Index], KeyObjects, Interp) : RotationStatus;
			if (!ScaleStatus.bOk)
			{
				return ScaleStatus;
			}
		}
		FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus WriteBoolKeys(UMovieScene* MovieScene, UMovieSceneBoolSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* ValueError){
		FMovieSceneBoolChannel& Channel = Section->GetChannel();
		Channel.GetData().Reset();
		TArray<FFrameNumber> Frames;
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			bool Value = false;
			if (!Key.Object->TryGetBoolField(TEXT("value"), Value))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), ValueError);
			}
			Channel.GetData().AddKey(Key.Frame, Value);
			Frames.Add(Key.Frame);
		}
		FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus WriteFadeKeys(UMovieScene* MovieScene, UMovieSceneFadeSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp){
		TArray<FFrameNumber> Frames;
		TArray<float> Values;
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			double Value = 0.0;
			if (!Key.Object->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("fade key value must be a finite number"));
			}
			Frames.Add(Key.Frame);
			Values.Add(static_cast<float>(Value));
		}
		TArray<TSharedPtr<FJsonObject>> KeyObjects;
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			KeyObjects.Add(Key.Object);
		}
		const FUnrealMCPStatus Written = FUnrealMCPUtils::ReplaceFloatChannelFromKeys(Section->FloatCurve, Frames, Values, KeyObjects, Interp);
		if (!Written.bOk)
		{
			return Written;
		}
		FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		return FUnrealMCPStatus::Ok();
	}

	bool ActorAlreadyBound(ULevelSequence* Sequence, UWorld* World, AActor* Actor){
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			TArray<UObject*, TInlineAllocator<1>> Objects;
			Sequence->LocateBoundObjects(MovieScene->GetPossessable(Index).GetGuid(), World, Objects);
			if (Objects.Contains(Actor))
			{
				return true;
			}
		}
		return false;
	}

	FUnrealMCPStatus ParseDisplayRate(const TSharedPtr<FJsonObject>& Params, FFrameRate& OutRate, bool& bPresent){
		bPresent = Params.IsValid() && Params->HasField(TEXT("display_rate"));
		if (!bPresent)
		{
			return FUnrealMCPStatus::Ok();
		}
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(TEXT("display_rate"));
		double Fps = 0.0;
		if (Value.IsValid() && Value->TryGetNumber(Fps))
		{
			if (!FMath::IsFinite(Fps) || Fps <= 0.0 || !FMath::IsNearlyEqual(Fps, FMath::RoundToDouble(Fps)))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("display_rate number must be a positive whole frame rate; use numerator and denominator otherwise"));
			}
			OutRate = FFrameRate(static_cast<int32>(FMath::RoundToDouble(Fps)), 1);
			return FUnrealMCPStatus::Ok();
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("display_rate must be a frame rate or {numerator, denominator}"));
		}
		double Numerator = 0.0;
		double Denominator = 0.0;
		if (!(*Object)->TryGetNumberField(TEXT("numerator"), Numerator) || !(*Object)->TryGetNumberField(TEXT("denominator"), Denominator))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("display_rate object requires numerator and denominator"));
		}
		if (Numerator <= 0.0 || Denominator <= 0.0 || !FMath::IsNearlyEqual(Numerator, FMath::RoundToDouble(Numerator)) || !FMath::IsNearlyEqual(Denominator, FMath::RoundToDouble(Denominator)))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("display_rate numerator and denominator must be positive integers"));
		}
		OutRate = FFrameRate(static_cast<int32>(FMath::RoundToDouble(Numerator)), static_cast<int32>(FMath::RoundToDouble(Denominator)));
		return FUnrealMCPStatus::Ok();
	}

	bool ReadOptionalNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool& bPresent, double& OutValue, FString& OutError){
		bPresent = Object.IsValid() && Object->HasField(Key);
		if (!bPresent)
		{
			return true;
		}
		if (!Object->TryGetNumberField(Key, OutValue) || !FMath::IsFinite(OutValue))
		{
			OutError = FString::Printf(TEXT("%s must be a finite number"), Key);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> AnimationJson(const UMovieScene* MovieScene, const UMovieSceneSkeletalAnimationSection* Section, int32 Index){
		double Start = 0.0;
		double End = 0.0;
		ReadSectionInclusive(MovieScene, Section, Start, End);
		const FMovieSceneSkeletalAnimationParams& Params = Section->Params;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("section"), Index);
		Json->SetStringField(TEXT("animation"), Params.Animation ? Params.Animation->GetPathName() : FString());
		Json->SetNumberField(TEXT("start"), Start);
		Json->SetNumberField(TEXT("end"), End);
		Json->SetNumberField(TEXT("duration"), End - Start);
		Json->SetNumberField(TEXT("play_rate"), Params.PlayRate);
		Json->SetStringField(TEXT("slot"), Params.SlotName.ToString());
		Json->SetBoolField(TEXT("reverse"), Params.bReverse != 0);
		return Json;
	}

	UAnimSequenceBase* LoadAnimation(const FString& Path, FString& OutCode, FString& OutError){
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("animation must be an exact asset path");
			return nullptr;
		}
		UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
		UAnimSequenceBase* Animation = Cast<UAnimSequenceBase>(Asset);
		if (!Animation)
		{
			OutCode = Asset ? TEXT("NotAnimation") : TEXT("AssetNotFound");
			if (Asset)
			{
				OutError = FString::Printf(TEXT("Asset '%s' is not an animation sequence"), *Asset->GetPathName());
			}
			return nullptr;
		}
		return Animation;
	}

	bool SequenceReferences(const UMovieSceneSequence* Root, const ULevelSequence* Target, TSet<const UMovieSceneSequence*>& Visited){
		if (!Root || !Root->GetMovieScene() || Visited.Contains(Root))
		{
			return false;
		}
		Visited.Add(Root);
		TArray<UMovieSceneTrack*> Tracks;
		Tracks.Append(Root->GetMovieScene()->GetMasterTracks());
		for (const FMovieSceneBinding& Binding : Root->GetMovieScene()->GetBindings())
		{
			Tracks.Append(Binding.GetTracks());
		}
		for (UMovieSceneTrack* Track : Tracks)
		{
			const UMovieSceneSubTrack* SubTrack = Cast<UMovieSceneSubTrack>(Track);
			if (!SubTrack)
			{
				continue;
			}
			for (UMovieSceneSection* Section : SubTrack->GetAllSections())
			{
				const UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(Section);
				UMovieSceneSequence* Inner = SubSection ? SubSection->GetSequence() : nullptr;
				if (Inner == Target || SequenceReferences(Inner, Target, Visited))
				{
					return true;
				}
			}
		}
		return false;
	}

	FString EventName(UMovieSceneEventSectionBase* Section, FMovieSceneEvent& Event, UBlueprint* Director){
		if (!Section || !Director)
		{
			return FString();
		}
		UK2Node* Endpoint = FMovieSceneEventUtils::FindEndpoint(&Event, Section, Director);
		if (const UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(Endpoint))
		{
			return CustomEvent->CustomFunctionName.ToString();
		}
		return Endpoint ? Endpoint->GetName() : FString();
	}

	TSharedPtr<ISequencer> FindSequencer(ULevelSequence* Sequence){
		if (!Sequence || !FModuleManager::Get().IsModuleLoaded(TEXT("Sequencer")))
		{
			return nullptr;
		}
		for (const TWeakPtr<ISequencer>& Weak : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = Weak.Pin();
			if (Sequencer.IsValid() && Sequencer->GetRootMovieSceneSequence() == Sequence)
			{
				return Sequencer;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> TimeJson(ULevelSequence* Sequence, const TSharedPtr<ISequencer>& Sequencer){
		const FQualifiedFrameTime Time = Sequencer->GetGlobalTime();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("path"), Sequence->GetPathName());
		Json->SetNumberField(TEXT("time"), Time.AsSeconds());
		Json->SetBoolField(TEXT("playing"), Sequencer->GetPlaybackStatus() == EMovieScenePlayerStatus::Playing);
		return Json;
	}

	FGuid CreateSpawnableObject(ULevelSequence* Sequence, UObject* Source, FString& OutError){
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene || !Source)
		{
			OutError = TEXT("Failed to create spawnable");
			return FGuid();
		}

		TArray<TSharedRef<IMovieSceneObjectSpawner>> ObjectSpawners;
		ILevelSequenceModule& LevelSequenceModule = FModuleManager::LoadModuleChecked<ILevelSequenceModule>(TEXT("LevelSequence"));
		LevelSequenceModule.GenerateObjectSpawners(ObjectSpawners);

		FText LastError;
		for (const TSharedRef<IMovieSceneObjectSpawner>& Spawner : ObjectSpawners)
		{
			TValueOrError<FNewSpawnable, FText> Result = Spawner->CreateNewSpawnableType(*Source, *MovieScene, nullptr);
			if (!Result.IsValid())
			{
				LastError = Result.GetError();
				continue;
			}

			FNewSpawnable& NewSpawnable = Result.GetValue();
			if (!NewSpawnable.ObjectTemplate)
			{
				continue;
			}

			NewSpawnable.Name = MovieSceneHelpers::MakeUniqueSpawnableName(MovieScene, NewSpawnable.Name);
			const FGuid NewGuid = MovieScene->AddSpawnable(NewSpawnable.Name, *NewSpawnable.ObjectTemplate);
			if (UMovieSceneSpawnTrack* SpawnTrack = MovieScene->AddTrack<UMovieSceneSpawnTrack>(NewGuid))
			{
				if (UMovieSceneSection* Section = SpawnTrack->CreateNewSection())
				{
					SpawnTrack->AddSection(*Section);
				}
			}
			return NewGuid;
		}

		OutError = LastError.IsEmpty() ? TEXT("Failed to create spawnable") : LastError.ToString();
		return FGuid();
	}

	FString AttachmentRuleName(EAttachmentRule Rule){
		switch (Rule)
		{
		case EAttachmentRule::SnapToTarget:
			return TEXT("snap");
		case EAttachmentRule::KeepWorld:
			return TEXT("keep_world");
		default:
			return TEXT("keep");
		}
	}

	FUnrealMCPStatus ParseAttachmentRule(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, EAttachmentRule& OutRule){
		OutRule = EAttachmentRule::KeepRelative;
		if (!Object.IsValid() || !Object->HasField(Key))
		{
			return FUnrealMCPStatus::Ok();
		}
		const FString Text = FUnrealMCPUtils::GetStringParam(Object, Key);
		if (Text == TEXT("keep"))
		{
			OutRule = EAttachmentRule::KeepRelative;
		}
		else if (Text == TEXT("snap"))
		{
			OutRule = EAttachmentRule::SnapToTarget;
		}
		else if (Text == TEXT("keep_world"))
		{
			OutRule = EAttachmentRule::KeepWorld;
		}
		else
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s must be keep, snap, or keep_world"), Key));
		}
		return FUnrealMCPStatus::Ok();
	}

	AActor* ResolveBindingActor(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Guid, FString& OutCode, FString& OutError, TSharedPtr<FJsonObject>* OutDetails){
		if (FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(Guid))
		{
			AActor* Actor = Cast<AActor>(Spawnable->GetObjectTemplate());
			if (!Actor)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("Binding is not an actor");
			}
			return Actor;
		}
		if (!MovieScene->FindPossessable(Guid))
		{
			OutCode = TEXT("BindingNotFound");
			OutError = FString::Printf(TEXT("Binding '%s' was not found"), *GuidString(Guid));
			if (OutDetails)
			{
				*OutDetails = BindingNotFoundDetails(MovieScene, Guid);
			}
			return nullptr;
		}
		UWorld* World = FUnrealMCPUtils::GetEditorWorld(OutError);
		if (!World)
		{
			OutCode = TEXT("NoEditorWorld");
			return nullptr;
		}
		TArray<UObject*, TInlineAllocator<1>> Objects;
		Sequence->LocateBoundObjects(Guid, World, Objects);
		for (UObject* Object : Objects)
		{
			if (AActor* Actor = Cast<AActor>(Object))
			{
				return Actor;
			}
			if (UActorComponent* Component = Cast<UActorComponent>(Object))
			{
				if (AActor* Owner = Component->GetOwner())
				{
					return Owner;
				}
			}
		}
		OutCode = TEXT("ActorNotFound");
		OutError = TEXT("Bound actor is not loaded");
		return nullptr;
	}

	UActorComponent* FindNamedComponent(AActor* Actor, const FString& Name, FString& OutError){
		if (!Actor || Name.IsEmpty())
		{
			OutError = TEXT("component is required");
			return nullptr;
		}
		FString Unused;
		if (UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, Name, Unused))
		{
			return Component;
		}
		TArray<UObject*> Inners;
		GetObjectsWithOuter(Actor, Inners, false);
		for (UObject* Inner : Inners)
		{
			UActorComponent* Component = Cast<UActorComponent>(Inner);
			if (Component && Component->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				return Component;
			}
		}
		TArray<FString> ComponentNames;
		for (UActorComponent* Component : Actor->GetComponents())
		{
			if (Component)
			{
				ComponentNames.Add(Component->GetName());
			}
		}
		for (UObject* Inner : Inners)
		{
			if (UActorComponent* Component = Cast<UActorComponent>(Inner))
			{
				ComponentNames.AddUnique(Component->GetName());
			}
		}
		OutError = FString::Printf(TEXT("Component '%s' was not found on '%s'"), *Name, *Actor->GetName())
			+ FUnrealMCPUtils::SuggestNames(ComponentNames, Name, 5);
		return nullptr;
	}

	FGuid FindChildComponent(UMovieScene* MovieScene, const FGuid& ParentGuid, const FString& ComponentName){
		for (const FGuid& Child : ChildBindings(MovieScene, ParentGuid))
		{
			const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Child);
			if (Possessable && Possessable->GetName().Equals(ComponentName, ESearchCase::IgnoreCase))
			{
				return Child;
			}
		}
		return FGuid();
	}

	FUnrealMCPStatus EnsureComponentBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& ParentGuid, UActorComponent* Component, AActor* Actor, bool bErrorIfExists, FGuid& OutGuid){
		if (!Component || !Actor)
		{
			return FUnrealMCPStatus::Fail(TEXT("ComponentNotFound"), TEXT("Component was not found"));
		}
		const FGuid Existing = FindChildComponent(MovieScene, ParentGuid, Component->GetName());
		if (Existing.IsValid())
		{
			if (bErrorIfExists)
			{
				return FUnrealMCPStatus::Fail(TEXT("BindingExists"), FString::Printf(TEXT("Component '%s' is already bound as %s"), *Component->GetName(), *GuidString(Existing)));
			}
			OutGuid = Existing;
			return FUnrealMCPStatus::Ok();
		}
		FUnrealMCPUtils::PrepareTransactional(Sequence);
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		const FGuid ChildGuid = MovieScene->AddPossessable(Component->GetName(), Component->GetClass());
		FMovieScenePossessable* Child = MovieScene->FindPossessable(ChildGuid);
		if (!ChildGuid.IsValid() || !Child)
		{
			return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), FString::Printf(TEXT("Component '%s' cannot be bound"), *Component->GetName()));
		}
		Child->SetParent(ParentGuid);
		if (FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(ParentGuid))
		{
			Spawnable->AddChildPossessable(ChildGuid);
		}
		Sequence->BindPossessableObject(ChildGuid, *Component, Actor);
		OutGuid = ChildGuid;
		return FUnrealMCPStatus::Ok();
	}

	FString KindFromProperty(FProperty* Property){
		if (CastField<FFloatProperty>(Property))
		{
			return TEXT("float");
		}
		if (CastField<FBoolProperty>(Property))
		{
			return TEXT("bool");
		}
		if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (StructProperty->Struct == TBaseStructure<FVector>::Get())
			{
				return TEXT("vector");
			}
			if (StructProperty->Struct == TBaseStructure<FLinearColor>::Get())
			{
				return TEXT("color");
			}
		}
		return FString();
	}

	FUnrealMCPStatus ResolveProperty(const UClass* Class, const FString& PropertyName, const FString& PropertyPath, FString& OutKind){
		if (!Class)
		{
			return FUnrealMCPStatus::Fail(TEXT("UnsupportedProperty"), TEXT("Binding has no class"));
		}
		if (PropertyName.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("property is required"));
		}
		const FString Path = PropertyPath.IsEmpty() ? PropertyName : PropertyPath;
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("."), true);
		if (Parts.Num() == 0)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("property path is empty"));
		}
		if (!PropertyName.Equals(Parts.Last(), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("property does not match the last path segment"));
		}
		const UStruct* Struct = Class;
		FProperty* Found = nullptr;
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			Found = Struct ? Struct->FindPropertyByName(*Parts[Index]) : nullptr;
			if (!Found)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedProperty"), FString::Printf(TEXT("Property '%s' was not found"), *Path));
			}
			if (Index + 1 < Parts.Num())
			{
				FStructProperty* StructProperty = CastField<FStructProperty>(Found);
				if (!StructProperty || !StructProperty->Struct)
				{
					return FUnrealMCPStatus::Fail(TEXT("UnsupportedProperty"), FString::Printf(TEXT("Property '%s' is not a struct"), *Parts[Index]));
				}
				Struct = StructProperty->Struct;
			}
		}
		OutKind = KindFromProperty(Found);
		if (OutKind.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("UnsupportedProperty"), FString::Printf(TEXT("Property '%s' is not a float, bool, vector, or color"), *Path));
		}
		return FUnrealMCPStatus::Ok();
	}

	UMovieScenePropertyTrack* FindPropertyTrack(UMovieScene* MovieScene, const FGuid& Binding, const FString& Kind, const FString& Path, int32 Index, int32& OutIndex, bool& bTypeMismatch){
		bTypeMismatch = false;
		OutIndex = INDEX_NONE;
		TArray<UMovieSceneTrack*> Tracks;
		CollectOwnerTracks(MovieScene, Binding, false, Tracks);
		int32 Match = 0;
		for (UMovieSceneTrack* Track : Tracks)
		{
			UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
			if (!PropertyTrack || PropertyTrack->GetPropertyPath() != FName(*Path))
			{
				continue;
			}
			if (TrackTypeName(Track) != Kind)
			{
				bTypeMismatch = true;
				continue;
			}
			if (Match == Index)
			{
				OutIndex = Match;
				return PropertyTrack;
			}
			++Match;
		}
		return nullptr;
	}

	bool ReadFinite(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, float& OutValue, FString& OutError){
		double Value = 0.0;
		if (!Object.IsValid() || !Object->TryGetNumberField(Field, Value) || !FMath::IsFinite(Value))
		{
			OutError = FString::Printf(TEXT("%s must be a finite number"), Field);
			return false;
		}
		OutValue = static_cast<float>(Value);
		return true;
	}

	TArray<TSharedPtr<FJsonValue>> CompositeFloatKeys(const UMovieScene* MovieScene, const TArray<const FMovieSceneFloatChannel*>& Channels, const TArray<FString>& Fields, const TArray<float>& Fallbacks){
		TArray<TSharedPtr<FJsonValue>> Keys;
		TArray<FFrameNumber> Frames;
		for (const FMovieSceneFloatChannel* Channel : Channels)
		{
			if (!Channel)
			{
				continue;
			}
			for (FFrameNumber Frame : Channel->GetData().GetTimes())
			{
				Frames.AddUnique(Frame);
			}
		}
		Frames.Sort();
		for (FFrameNumber Frame : Frames)
		{
			TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
			for (int32 Index = 0; Index < Channels.Num() && Index < Fields.Num(); ++Index)
			{
				const float Fallback = Fallbacks.IsValidIndex(Index) ? Fallbacks[Index] : 0.f;
				Key->SetNumberField(Fields[Index], EvaluateFloat(Channels[Index], Frame, Fallback));
			}
			if (Channels.Num() > 0 && Channels[0])
			{
				FUnrealMCPUtils::TryAppendFloatTangentAtFrame(*Channels[0], Frame, Key);
			}
			Keys.Add(MakeShared<FJsonValueObject>(Key));
		}
		return Keys;
	}

	FUnrealMCPStatus WriteCompositeFloats(FMovieSceneFloatChannel** Channels, int32 ChannelCount, const TArray<FUnrealMCPTimedKey>& Keys, const TArray<FString>& Fields, EUnrealMCPKeyInterp Interp){
		if (ChannelCount != Fields.Num())
		{
			return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), TEXT("Property channel count does not match"));
		}
		TArray<FFrameNumber> Frames;
		TArray<TArray<float>> Values;
		Values.SetNum(ChannelCount);
		TArray<TSharedPtr<FJsonObject>> KeyObjects;
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			Frames.Add(Key.Frame);
			KeyObjects.Add(Key.Object);
			for (int32 Index = 0; Index < ChannelCount; ++Index)
			{
				float Value = 0.f;
				FString Error;
				if (!ReadFinite(Key.Object, *Fields[Index], Value, Error))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error);
				}
				Values[Index].Add(Value);
			}
		}
		for (int32 Index = 0; Index < ChannelCount; ++Index)
		{
			if (!Channels[Index])
			{
				return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), TEXT("Property section is missing a channel"));
			}
			const FUnrealMCPStatus Written = FUnrealMCPUtils::ReplaceFloatChannelFromKeys(*Channels[Index], Frames, Values[Index], KeyObjects, Interp);
			if (!Written.bOk)
			{
				return Written;
			}
		}
		return FUnrealMCPStatus::Ok();
	}

	FString ParameterType(const UMovieSceneParameterSection* Section, FName Name){
		if (!Section)
		{
			return FString();
		}
		for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("scalar");
			}
		}
		for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("vector");
			}
		}
		for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("color");
			}
		}
		for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("bool");
			}
		}
		for (const FVector2DParameterNameAndCurves& Item : Section->GetVector2DParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("vector2");
			}
		}
		for (const FTransformParameterNameAndCurves& Item : Section->GetTransformParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return TEXT("transform");
			}
		}
		return FString();
	}

	void RemoveParameter(UMovieSceneParameterSection* Section, FName Name){
		Section->RemoveScalarParameter(Name);
		Section->RemoveVectorParameter(Name);
		Section->RemoveColorParameter(Name);
		Section->RemoveBoolParameter(Name);
		Section->RemoveVector2DParameter(Name);
		Section->RemoveTransformParameter(Name);
	}

	FUnrealMCPStatus ParseParameterEdits(UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, bool bCollection, const UMaterialParameterCollection* Collection, TArray<ParameterEdit>& OutEdits){
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("parameters"), Values) || !Values)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("parameters is required"));
		}
		TSet<FName> Seen;
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("each parameter must be an object"));
			}
			const FString NameText = FUnrealMCPUtils::GetStringParam(*Object, TEXT("name"));
			if (NameText.IsEmpty())
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("parameter name is required"));
			}
			const FName Name(*NameText);
			if (Seen.Contains(Name))
			{
				return FUnrealMCPStatus::Fail(TEXT("DuplicateParameter"), FString::Printf(TEXT("Parameter '%s' is repeated"), *NameText));
			}
			Seen.Add(Name);
			const FString Type = FUnrealMCPUtils::GetStringParam(*Object, TEXT("type"));
			if (Type != TEXT("scalar") && Type != TEXT("vector") && Type != TEXT("color"))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("parameter type must be scalar, vector, or color"));
			}
			if (bCollection && Type == TEXT("vector"))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("collection vector parameters use type color"));
			}
			if (bCollection)
			{
				if (!Collection)
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("collection is required"));
				}
				if (Type == TEXT("scalar") && !Collection->GetScalarParameterByName(Name))
				{
					TArray<FName> ParameterNames;
					Collection->GetParameterNames(ParameterNames, false);
					TArray<FString> Names;
					for (const FName& ParameterName : ParameterNames)
					{
						Names.Add(ParameterName.ToString());
					}
					return FUnrealMCPStatus::Fail(
						TEXT("ParameterNotFound"),
						FString::Printf(TEXT("Scalar parameter '%s' was not found"), *NameText)
							+ FUnrealMCPUtils::SuggestNames(Names, NameText),
						FUnrealMCPUtils::NotFoundDetails(
							TEXT("parameter"),
							NameText,
							FUnrealMCPUtils::SuggestNameMatches(Names, NameText, 5)));
				}
				if (Type == TEXT("color") && !Collection->GetVectorParameterByName(Name))
				{
					TArray<FName> ParameterNames;
					Collection->GetParameterNames(ParameterNames, true);
					TArray<FString> Names;
					for (const FName& ParameterName : ParameterNames)
					{
						Names.Add(ParameterName.ToString());
					}
					return FUnrealMCPStatus::Fail(
						TEXT("ParameterNotFound"),
						FString::Printf(TEXT("Vector parameter '%s' was not found"), *NameText)
							+ FUnrealMCPUtils::SuggestNames(Names, NameText),
						FUnrealMCPUtils::NotFoundDetails(
							TEXT("parameter"),
							NameText,
							FUnrealMCPUtils::SuggestNameMatches(Names, NameText, 5)));
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* KeyValues = nullptr;
			if (!(*Object)->TryGetArrayField(TEXT("keys"), KeyValues) || !KeyValues)
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("parameter keys is required"));
			}
			ParameterEdit Edit;
			Edit.Name = Name;
			Edit.Type = Type;
			Edit.bClear = KeyValues->Num() == 0;
			const FUnrealMCPStatus InterpStatus = FUnrealMCPUtils::ParseInterp(*Object, Edit.Interp);
			if (!InterpStatus.bOk)
			{
				return InterpStatus;
			}
			if (!Edit.bClear)
			{
				TSharedPtr<FJsonObject> Wrapper = MakeShared<FJsonObject>();
				Wrapper->SetArrayField(TEXT("keys"), *KeyValues);
				const FUnrealMCPStatus KeyStatus = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Wrapper, Edit.Keys);
				if (!KeyStatus.bOk)
				{
					return KeyStatus;
				}
			}
			OutEdits.Add(MoveTemp(Edit));
		}
		return FUnrealMCPStatus::Ok();
	}

extern const int32 MaxParameterKeys = 1000;

	void AppendParameterKeys(const UMovieScene* MovieScene, const FString& Type, const FName Name, const UMovieSceneParameterSection* Section, TArray<TSharedPtr<FJsonValue>>& OutParameters, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Fields || Fields->Matches(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Name.ToString());
		}
		if (!Fields || Fields->Matches(TEXT("type")))
		{
			Json->SetStringField(TEXT("type"), Type);
		}
		const bool bNeedKeys = !Fields || Fields->Matches(TEXT("keys")) || Fields->Matches(TEXT("count"));
		if (bNeedKeys)
		{
			TArray<TSharedPtr<FJsonValue>> Keys;
			if (Type == TEXT("scalar"))
			{
				for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Keys = FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(MovieScene, Item.ParameterCurve);
						break;
					}
				}
			}
			else if (Type == TEXT("vector"))
			{
				for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Keys = CompositeFloatKeys(MovieScene, {&Item.XCurve, &Item.YCurve, &Item.ZCurve}, {TEXT("x"), TEXT("y"), TEXT("z")}, {0.f, 0.f, 0.f});
						break;
					}
				}
			}
			else if (Type == TEXT("color"))
			{
				for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Keys = CompositeFloatKeys(MovieScene, {&Item.RedCurve, &Item.GreenCurve, &Item.BlueCurve, &Item.AlphaCurve}, {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")}, {0.f, 0.f, 0.f, 1.f});
						break;
					}
				}
			}
			else if (Type == TEXT("bool"))
			{
				for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Keys = BoolKeysJson(MovieScene, Item.ParameterCurve);
						break;
					}
				}
			}
			const int32 KeysTotal = Keys.Num();
			if (Keys.Num() > MaxParameterKeys)
			{
				Keys.SetNum(MaxParameterKeys);
			}
			if (!Fields || Fields->Matches(TEXT("keys")))
			{
				Json->SetArrayField(TEXT("keys"), Keys);
			}
			if (!Fields || Fields->Matches(TEXT("count")))
			{
				Json->SetNumberField(TEXT("count"), Keys.Num());
				Json->SetNumberField(TEXT("keys_total"), KeysTotal);
				Json->SetBoolField(
					TEXT("keys_truncated"),
					KeysTotal > MaxParameterKeys);
			}
		}
		OutParameters.Add(MakeShared<FJsonValueObject>(Json));
	}

	TArray<TSharedPtr<FJsonValue>> ListSectionParameters(const UMovieScene* MovieScene, const UMovieSceneParameterSection* Section, int32 Offset, int32 Limit, const FUnrealMCPJsonFieldSet* Fields, int32* OutTotal){
		TArray<TSharedPtr<FJsonValue>> Parameters;
		if (!Section)
		{
			if (OutTotal)
			{
				*OutTotal = 0;
			}
			return Parameters;
		}
		TSet<FName> Names;
		Section->GetParameterNames(Names);
		TArray<FName> Sorted = Names.Array();
		Sorted.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		TArray<TPair<FName, FString>> Supported;
		Supported.Reserve(Sorted.Num());
		for (const FName Name : Sorted)
		{
			const FString Type = ParameterType(Section, Name);
			if (Type == TEXT("vector2") || Type == TEXT("transform") || Type.IsEmpty())
			{
				continue;
			}
			Supported.Emplace(Name, Type);
		}
		const int32 Total = Supported.Num();
		if (OutTotal)
		{
			*OutTotal = Total;
		}
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
		for (int32 Index = Start; Index < End; ++Index)
		{
			AppendParameterKeys(
				MovieScene,
				Supported[Index].Value,
				Supported[Index].Key,
				Section,
				Parameters,
				Fields);
		}
		return Parameters;
	}

	FUnrealMCPStatus ApplyParameterEdits(UMovieScene* MovieScene, UMovieSceneParameterSection* Section, const TArray<ParameterEdit>& Edits){
		for (const ParameterEdit& Edit : Edits)
		{
			const FString Existing = ParameterType(Section, Edit.Name);
			if (!Existing.IsEmpty() && Existing != Edit.Type && !Edit.bClear)
			{
				return FUnrealMCPStatus::Fail(TEXT("TypeMismatch"), FString::Printf(TEXT("Parameter '%s' is %s"), *Edit.Name.ToString(), *Existing));
			}
		}
		TArray<FFrameNumber> Frames;
		for (const ParameterEdit& Edit : Edits)
		{
			if (Edit.bClear)
			{
				RemoveParameter(Section, Edit.Name);
				continue;
			}
			if (Edit.Type == TEXT("scalar"))
			{
				if (!ParameterType(Section, Edit.Name).Equals(TEXT("scalar")))
				{
					Section->AddScalarParameterKey(Edit.Name, 0, 0.f);
				}
				FMovieSceneFloatChannel* Channel = nullptr;
				for (FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
				{
					if (Item.ParameterName == Edit.Name)
					{
						Channel = &Item.ParameterCurve;
						break;
					}
				}
				FMovieSceneFloatChannel* Channels[] = {Channel};
				const FUnrealMCPStatus Written = WriteCompositeFloats(Channels, 1, Edit.Keys, {TEXT("value")}, Edit.Interp);
				if (!Written.bOk)
				{
					return Written;
				}
			}
			else if (Edit.Type == TEXT("vector"))
			{
				if (ParameterType(Section, Edit.Name) != TEXT("vector"))
				{
					Section->AddVectorParameterKey(Edit.Name, 0, FVector::ZeroVector);
				}
				FVectorParameterNameAndCurves* Found = nullptr;
				for (FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Edit.Name)
					{
						Found = &Item;
						break;
					}
				}
				if (!Found)
				{
					return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), TEXT("Failed to create vector parameter"));
				}
				FMovieSceneFloatChannel* Channels[] = {&Found->XCurve, &Found->YCurve, &Found->ZCurve};
				const FUnrealMCPStatus Written = WriteCompositeFloats(Channels, 3, Edit.Keys, {TEXT("x"), TEXT("y"), TEXT("z")}, Edit.Interp);
				if (!Written.bOk)
				{
					return Written;
				}
			}
			else if (Edit.Type == TEXT("color"))
			{
				if (ParameterType(Section, Edit.Name) != TEXT("color"))
				{
					Section->AddColorParameterKey(Edit.Name, 0, FLinearColor::Black);
				}
				FColorParameterNameAndCurves* Found = nullptr;
				for (FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Edit.Name)
					{
						Found = &Item;
						break;
					}
				}
				if (!Found)
				{
					return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), TEXT("Failed to create color parameter"));
				}
				FMovieSceneFloatChannel* Channels[] = {&Found->RedCurve, &Found->GreenCurve, &Found->BlueCurve, &Found->AlphaCurve};
				const FUnrealMCPStatus Written = WriteCompositeFloats(Channels, 4, Edit.Keys, {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")}, Edit.Interp);
				if (!Written.bOk)
				{
					return Written;
				}
			}
			for (const FUnrealMCPTimedKey& Key : Edit.Keys)
			{
				Frames.Add(Key.Frame);
			}
		}
		FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus ResolveMaterialBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, const FString& ComponentName, bool bCreate, FGuid& OutBinding){
		const UClass* Class = BindingClass(MovieScene, Binding);
		if (Class && Class->IsChildOf(UActorComponent::StaticClass()) && !Class->IsChildOf(AActor::StaticClass()))
		{
			if (!ComponentName.IsEmpty())
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("component is only used when binding is an actor"));
			}
			OutBinding = Binding;
			return FUnrealMCPStatus::Ok();
		}
		if (!Class || !Class->IsChildOf(AActor::StaticClass()))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("binding must be an actor or a component"));
		}
		if (ComponentName.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("component is required when binding is an actor"));
		}
		if (!bCreate)
		{
			const FGuid Existing = FindChildComponent(MovieScene, Binding, ComponentName);
			if (!Existing.IsValid())
			{
				OutBinding.Invalidate();
				return FUnrealMCPStatus::Ok();
			}
			OutBinding = Existing;
			return FUnrealMCPStatus::Ok();
		}
		FString Code;
		FString Error;
		TSharedPtr<FJsonObject> BindingDetails;
		AActor* Actor = ResolveBindingActor(
			Sequence, MovieScene, Binding, Code, Error, &BindingDetails);
		if (!Actor)
		{
			return FUnrealMCPStatus::Fail(*Code, Error, BindingDetails);
		}
		UActorComponent* Component = FindNamedComponent(Actor, ComponentName, Error);
		if (!Component)
		{
			return FUnrealMCPStatus::Fail(TEXT("ComponentNotFound"), Error);
		}
		return EnsureComponentBinding(Sequence, MovieScene, Binding, Component, Actor, false, OutBinding);
	}

	UMovieSceneComponentMaterialTrack* FindMaterialTrack(UMovieScene* MovieScene, const FGuid& Binding, int32 MaterialIndex){
		TArray<UMovieSceneTrack*> Tracks;
		CollectOwnerTracks(MovieScene, Binding, false, Tracks);
		for (UMovieSceneTrack* Track : Tracks)
		{
			UMovieSceneComponentMaterialTrack* MaterialTrack = Cast<UMovieSceneComponentMaterialTrack>(Track);
			if (MaterialTrack && MaterialTrack->GetMaterialIndex() == MaterialIndex)
			{
				return MaterialTrack;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> AttachmentJson(const UMovieScene* MovieScene, const FGuid& Binding, int32 TrackIndex, int32 SectionIndex, const UMovieScene3DAttachSection* Section){
		double Start = 0.0;
		double End = 0.0;
		ReadSectionInclusive(MovieScene, Section, Start, End);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("binding"), GuidString(Binding));
		Json->SetNumberField(TEXT("index"), TrackIndex);
		Json->SetNumberField(TEXT("section"), SectionIndex);
		Json->SetStringField(TEXT("target"), Section ? GuidString(Section->GetConstraintBindingID().GetGuid()) : FString());
		Json->SetStringField(TEXT("socket"), Section ? Section->AttachSocketName.ToString() : FString());
		Json->SetStringField(TEXT("component"), Section ? Section->AttachComponentName.ToString() : FString());
		Json->SetStringField(TEXT("location_rule"), Section ? AttachmentRuleName(Section->AttachmentLocationRule) : TEXT("keep"));
		Json->SetStringField(TEXT("rotation_rule"), Section ? AttachmentRuleName(Section->AttachmentRotationRule) : TEXT("keep"));
		Json->SetStringField(TEXT("scale_rule"), Section ? AttachmentRuleName(Section->AttachmentScaleRule) : TEXT("keep"));
		Json->SetNumberField(TEXT("start"), Start);
		Json->SetNumberField(TEXT("end"), End);
		Json->SetNumberField(TEXT("duration"), End - Start);
		return Json;
	}

	bool CameraProperty(const FString& Key, FString& OutName, FString& OutPath){
		if (Key == TEXT("focal_length"))
		{
			OutName = TEXT("CurrentFocalLength");
			OutPath = TEXT("CurrentFocalLength");
			return true;
		}
		if (Key == TEXT("aperture"))
		{
			OutName = TEXT("CurrentAperture");
			OutPath = TEXT("CurrentAperture");
			return true;
		}
		if (Key == TEXT("focus_distance"))
		{
			OutName = TEXT("ManualFocusDistance");
			OutPath = TEXT("FocusSettings.ManualFocusDistance");
			return true;
		}
		return false;
	}

	FUnrealMCPStatus ResolveCameraBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, bool bCreate, FGuid& OutBinding){
		const UClass* Class = BindingClass(MovieScene, Binding);
		if (Class && Class->IsChildOf(UCineCameraComponent::StaticClass()))
		{
			OutBinding = Binding;
			return FUnrealMCPStatus::Ok();
		}
		FString Code;
		FString Error;
		TSharedPtr<FJsonObject> BindingDetails;
		AActor* Actor = ResolveBindingActor(
			Sequence, MovieScene, Binding, Code, Error, &BindingDetails);
		if (!Actor)
		{
			return FUnrealMCPStatus::Fail(*Code, Error, BindingDetails);
		}
		ACineCameraActor* CineActor = Cast<ACineCameraActor>(Actor);
		UCineCameraComponent* CameraComponent = CineActor ? CineActor->GetCineCameraComponent() : nullptr;
		if (!CameraComponent)
		{
			return FUnrealMCPStatus::Fail(TEXT("NotCamera"), TEXT("Binding is not a cine camera"));
		}
		if (!bCreate)
		{
			const FGuid Existing = FindChildComponent(MovieScene, Binding, CameraComponent->GetName());
			OutBinding = Existing;
			return FUnrealMCPStatus::Ok();
		}
		return EnsureComponentBinding(Sequence, MovieScene, Binding, CameraComponent, Actor, false, OutBinding);
	}

	TArray<TSharedPtr<FJsonValue>> ReadPropertyKeyValues(const UMovieScene* MovieScene, const UMovieSceneTrack* Track, const FString& Kind){
		const UMovieSceneSection* Section = Track ? Track->GetAllSections().Num() > 0 ? Track->GetAllSections()[0] : nullptr : nullptr;
		if (!Section)
		{
			return TArray<TSharedPtr<FJsonValue>>();
		}
		if (Kind == TEXT("bool"))
		{
			const UMovieSceneBoolSection* BoolSection = Cast<UMovieSceneBoolSection>(Section);
			return BoolSection ? BoolKeysJson(MovieScene, BoolSection->GetChannel()) : TArray<TSharedPtr<FJsonValue>>();
		}
		if (Kind == TEXT("float"))
		{
			if (const FMovieSceneFloatChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0))
			{
				return FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(MovieScene, *Channel);
			}
		}
		if (Kind == TEXT("vector"))
		{
			return CompositeFloatKeys(
				MovieScene,
				{
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0),
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(1),
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(2)
				},
				{TEXT("x"), TEXT("y"), TEXT("z")},
				{0.f, 0.f, 0.f});
		}
		if (Kind == TEXT("color"))
		{
			return CompositeFloatKeys(
				MovieScene,
				{
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0),
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(1),
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(2),
					Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(3)
				},
				{TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")},
				{0.f, 0.f, 0.f, 1.f});
		}
		return TArray<TSharedPtr<FJsonValue>>();
	}

	FUnrealMCPResult GetBindingPropertyKeys(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, const FString& PropertyName, const FString& PropertyPath, int32 Index, int32 Offset, int32 Limit){
		const FString Path = PropertyPath.IsEmpty() ? PropertyName : PropertyPath;
		FString Kind;
		const UClass* Class = BindingClass(MovieScene, Binding);
		const FUnrealMCPStatus Resolved = ResolveProperty(Class, PropertyName, Path, Kind);
		if (!Resolved.bOk)
		{
			return FromStatus(Resolved);
		}
		int32 FoundIndex = INDEX_NONE;
		bool bTypeMismatch = false;
		UMovieScenePropertyTrack* Track = FindPropertyTrack(MovieScene, Binding, Kind, Path, Index, FoundIndex, bTypeMismatch);
		if (!Track && bTypeMismatch && Index == 0)
		{
			return FUnrealMCPResult::Error(TEXT("TypeMismatch"), FString::Printf(TEXT("Property '%s' has a different track type"), *Path));
		}
		if (!Track && Index > 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("property_path"), Path);
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("hint"), TEXT("index must be less than the number of tracks for this property; use sequencer_list_tracks to inspect existing tracks"));
			return FUnrealMCPResult::Error(
				TEXT("TrackNotFound"),
				FString::Printf(TEXT("Property '%s' index %d was not found"), *Path, Index),
				Details);
		}
		int32 Total = 0;
		const TArray<TSharedPtr<FJsonValue>> AllKeys = ReadPropertyKeyValues(MovieScene, Track, Kind);
		const TArray<TSharedPtr<FJsonValue>> Keys = FUnrealMCPUtils::PageJsonValues(AllKeys, Offset, Limit, &Total);
		const int32 EffectiveOffset = FMath::Min(Offset, Total);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), GuidString(Binding));
		Payload->SetStringField(TEXT("property"), PropertyName);
		Payload->SetStringField(TEXT("property_path"), Path);
		Payload->SetStringField(TEXT("type"), Kind);
		Payload->SetNumberField(TEXT("index"), Track ? FoundIndex : 0);
		Payload->SetArrayField(TEXT("keys"), Keys);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Keys.Num());
		Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Keys.Num() < Total);
		return FUnrealMCPResult::Ok(Payload);
	}

	FUnrealMCPResult SetBindingPropertyKeys(ULevelSequence* Sequence, UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, const FGuid& Binding, const FString& PropertyName, const FString& PropertyPath, int32 Index, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp){
		const FString Path = PropertyPath.IsEmpty() ? PropertyName : PropertyPath;
		FString Kind;
		const UClass* Class = BindingClass(MovieScene, Binding);
		const FUnrealMCPStatus Resolved = ResolveProperty(Class, PropertyName, Path, Kind);
		if (!Resolved.bOk)
		{
			return FromStatus(Resolved);
		}
		int32 FoundIndex = INDEX_NONE;
		bool bTypeMismatch = false;
		UMovieScenePropertyTrack* Existing = FindPropertyTrack(MovieScene, Binding, Kind, Path, Index, FoundIndex, bTypeMismatch);
		if (bTypeMismatch && !Existing)
		{
			return FUnrealMCPResult::Error(TEXT("TypeMismatch"), FString::Printf(TEXT("Property '%s' has a different track type"), *Path));
		}
		if (!Existing && Index > 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("property_path"), Path);
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("hint"), TEXT("index must be less than the number of tracks for this property; use sequencer_list_tracks to inspect existing tracks"));
			return FUnrealMCPResult::Error(
				TEXT("TrackNotFound"),
				FString::Printf(TEXT("Property '%s' index %d was not found"), *Path, Index),
				Details);
		}
		if (!Existing && Keys.Num() == 0)
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
			Payload->SetStringField(TEXT("binding"), GuidString(Binding));
			Payload->SetStringField(TEXT("property"), PropertyName);
			Payload->SetStringField(TEXT("property_path"), Path);
			Payload->SetStringField(TEXT("type"), Kind);
			Payload->SetNumberField(TEXT("count"), 0);
			return FUnrealMCPResult::Ok(Payload);
		}
		FString Error;
		if (!FUnrealMCPUtils::CheckoutForEdit(Sequence, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		UMovieScenePropertyTrack* Track = Existing;
		if (!Track)
		{
			if (Kind == TEXT("float"))
			{
				Track = MovieScene->AddTrack<UMovieSceneFloatTrack>(Binding);
			}
			else if (Kind == TEXT("bool"))
			{
				Track = MovieScene->AddTrack<UMovieSceneBoolTrack>(Binding);
			}
			else if (Kind == TEXT("vector"))
			{
				UMovieSceneVectorTrack* VectorTrack = MovieScene->AddTrack<UMovieSceneVectorTrack>(Binding);
				if (VectorTrack)
				{
					VectorTrack->SetNumChannelsUsed(3);
				}
				Track = VectorTrack;
			}
			else if (Kind == TEXT("color"))
			{
				Track = MovieScene->AddTrack<UMovieSceneColorTrack>(Binding);
			}
			if (!Track)
			{
				return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create property track"));
			}
			Track->SetPropertyNameAndPath(*PropertyName, Path);
			FoundIndex = 0;
		}
		UMovieSceneSection* Section = EnsureSection(Track, MovieScene);
		if (UMovieSceneVectorSection* VectorSection = Cast<UMovieSceneVectorSection>(Section))
		{
			if (VectorSection->GetChannelsUsed() != 3)
			{
				VectorSection->SetChannelsUsed(3);
			}
		}
		if (!Section)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create property section"));
		}
		FUnrealMCPUtils::PrepareTransactional(Section);
		FUnrealMCPStatus Written = FUnrealMCPStatus::Ok();
		if (Kind == TEXT("bool"))
		{
			Written = WriteBoolKeys(MovieScene, Cast<UMovieSceneBoolSection>(Section), Keys, TEXT("property key value must be a bool"));
		}
		else if (Kind == TEXT("float"))
		{
			FMovieSceneFloatChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
			FMovieSceneFloatChannel* Channels[] = {Channel};
			Written = WriteCompositeFloats(Channels, 1, Keys, {TEXT("value")}, Interp);
		}
		else if (Kind == TEXT("vector"))
		{
			FMovieSceneFloatChannel* Channels[] = {
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0),
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(1),
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(2)
			};
			Written = WriteCompositeFloats(Channels, 3, Keys, {TEXT("x"), TEXT("y"), TEXT("z")}, Interp);
		}
		else if (Kind == TEXT("color"))
		{
			FMovieSceneFloatChannel* Channels[] = {
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0),
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(1),
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(2),
				Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(3)
			};
			Written = WriteCompositeFloats(Channels, 4, Keys, {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")}, Interp);
		}
		if (!Written.bOk)
		{
			return FromStatus(Written);
		}
		if (Kind != TEXT("bool"))
		{
			TArray<FFrameNumber> Frames;
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				Frames.Add(Key.Frame);
			}
			FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Sequence->GetPathName());
		Payload->SetStringField(TEXT("binding"), GuidString(Binding));
		Payload->SetStringField(TEXT("property"), PropertyName);
		Payload->SetStringField(TEXT("property_path"), Path);
		Payload->SetStringField(TEXT("type"), Kind);
		Payload->SetNumberField(TEXT("index"), FoundIndex);
		Payload->SetArrayField(TEXT("keys"), ReadPropertyKeyValues(MovieScene, Track, Kind));
		Payload->SetNumberField(TEXT("count"), Keys.Num());
		return FinishWrite(Sequence, Params, Payload);
	}
}

FUnrealMCPResult FUnrealMCPSequencerHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("set_playback")) return HandleSetPlayback(Params);
	if (Method == TEXT("list_bindings")) return HandleListBindings(Params);
	if (Method == TEXT("add_possessable")) return HandleAddPossessable(Params);
	if (Method == TEXT("add_spawnable")) return HandleAddSpawnable(Params);
	if (Method == TEXT("remove_binding")) return HandleRemoveBinding(Params);
	if (Method == TEXT("rename_binding")) return HandleRenameBinding(Params);
	if (Method == TEXT("list_tracks")) return HandleListTracks(Params);
	if (Method == TEXT("get_transform_keys")) return HandleGetTransformKeys(Params);
	if (Method == TEXT("set_transform_keys")) return HandleSetTransformKeys(Params);
	if (Method == TEXT("get_visibility_keys")) return HandleGetVisibilityKeys(Params);
	if (Method == TEXT("set_visibility_keys")) return HandleSetVisibilityKeys(Params);
	if (Method == TEXT("list_animations")) return HandleListAnimations(Params);
	if (Method == TEXT("add_animation")) return HandleAddAnimation(Params);
	if (Method == TEXT("set_animation")) return HandleSetAnimation(Params);
	if (Method == TEXT("list_camera_cuts")) return HandleListCameraCuts(Params);
	if (Method == TEXT("set_camera_cuts")) return HandleSetCameraCuts(Params);
	if (Method == TEXT("list_audio")) return HandleListAudio(Params);
	if (Method == TEXT("add_audio")) return HandleAddAudio(Params);
	if (Method == TEXT("get_fade_keys")) return HandleGetFadeKeys(Params);
	if (Method == TEXT("set_fade_keys")) return HandleSetFadeKeys(Params);
	if (Method == TEXT("list_subsequences")) return HandleListSubsequences(Params);
	if (Method == TEXT("add_subsequence")) return HandleAddSubsequence(Params);
	if (Method == TEXT("list_events")) return HandleListEvents(Params);
	if (Method == TEXT("add_event")) return HandleAddEvent(Params);
	if (Method == TEXT("remove_track")) return HandleRemoveTrack(Params);
	if (Method == TEXT("remove_section")) return HandleRemoveSection(Params);
	if (Method == TEXT("open")) return HandleOpen(Params);
	if (Method == TEXT("close")) return HandleClose(Params);
	if (Method == TEXT("get_time")) return HandleGetTime(Params);
	if (Method == TEXT("set_time")) return HandleSetTime(Params);
	if (Method == TEXT("play")) return HandlePlay(Params);
	if (Method == TEXT("pause")) return HandlePause(Params);
	if (Method == TEXT("get_spawn_keys")) return HandleGetSpawnKeys(Params);
	if (Method == TEXT("set_spawn_keys")) return HandleSetSpawnKeys(Params);
	if (Method == TEXT("list_attachments")) return HandleListAttachments(Params);
	if (Method == TEXT("add_attachment")) return HandleAddAttachment(Params);
	if (Method == TEXT("list_material_parameters")) return HandleListMaterialParameters(Params);
	if (Method == TEXT("set_material_parameters")) return HandleSetMaterialParameters(Params);
	if (Method == TEXT("list_collection_parameters")) return HandleListCollectionParameters(Params);
	if (Method == TEXT("set_collection_parameters")) return HandleSetCollectionParameters(Params);
	if (Method == TEXT("list_level_visibility")) return HandleListLevelVisibility(Params);
	if (Method == TEXT("set_level_visibility")) return HandleSetLevelVisibility(Params);
	if (Method == TEXT("get_slomo_keys")) return HandleGetSlomoKeys(Params);
	if (Method == TEXT("set_slomo_keys")) return HandleSetSlomoKeys(Params);
	if (Method == TEXT("add_component")) return HandleAddComponent(Params);
	if (Method == TEXT("list_properties")) return HandleListProperties(Params);
	if (Method == TEXT("get_property_keys")) return HandleGetPropertyKeys(Params);
	if (Method == TEXT("set_property_keys")) return HandleSetPropertyKeys(Params);
	if (Method == TEXT("get_camera_keys")) return HandleGetCameraKeys(Params);
	if (Method == TEXT("set_camera_keys")) return HandleSetCameraKeys(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

ULevelSequence* FUnrealMCPSequencerHandler::LoadSequence(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		OutCode = TEXT("InvalidPath");
		OutError = TEXT("Exact asset path is required");
		return nullptr;
	}
	UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
	ULevelSequence* Sequence = Cast<ULevelSequence>(Asset);
	if (!Sequence)
	{
		OutCode = Asset ? TEXT("NotLevelSequence") : TEXT("AssetNotFound");
		if (Asset)
		{
			OutError = FString::Printf(TEXT("Asset '%s' is not a Level Sequence"), *Asset->GetPathName());
		}
		return nullptr;
	}
	if (!Sequence->GetMovieScene())
	{
		OutCode = TEXT("CreateFailed");
		OutError = TEXT("Level Sequence has no MovieScene");
		return nullptr;
	}
	return Sequence;
}

UMovieScene* FUnrealMCPSequencerHandler::LoadMovieScene(const TSharedPtr<FJsonObject>& Params, ULevelSequence*& OutSequence, FString& OutCode, FString& OutError) const
{
	OutSequence = LoadSequence(Params, OutCode, OutError);
	return OutSequence ? OutSequence->GetMovieScene() : nullptr;
}



