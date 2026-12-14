// Shared declarations for _SequencerHandler. Definitions live in UnrealMCPSequencerHandler.cpp.
#pragma once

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

namespace _SequencerHandler
{
FString GuidString(const FGuid& Guid);

FUnrealMCPResult SectionNotFoundError(int32 Index, int32 Count);

extern TWeakObjectPtr<ULevelSequence> CurrentSequence;

	TSharedPtr<FJsonObject> BindingNotFoundDetails(
		UMovieScene* MovieScene,
		const FGuid& Guid);

	TArray<FString> BindingCandidates(UMovieScene* MovieScene);

	bool ParseGuid(const FString& Text, FGuid& OutGuid);

	FUnrealMCPResult FromStatus(const FUnrealMCPStatus& Status);

	FUnrealMCPResult RejectIfPlaying();

	bool EnsureLevelSequenceEditor(FString& OutError);

	void ReadSectionInclusive(const UMovieScene* MovieScene, const UMovieSceneSection* Section, double& OutStart, double& OutEnd);

	void WriteSectionInclusive(const UMovieScene* MovieScene, UMovieSceneSection* Section, double Start, double End);

	TSharedPtr<FJsonObject> RateJson(const FFrameRate& Rate);

	TSharedPtr<FJsonObject> InfoJson(const ULevelSequence* Sequence);

	void NotifyOpenSequencers(ULevelSequence* Sequence);

	FUnrealMCPResult FinishWrite(ULevelSequence* Sequence, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload);

	FString TrackTypeName(const UMovieSceneTrack* Track);

	bool IsKnownTrackType(const FString& Type);

	int32 CountTrackKeys(const UMovieSceneTrack* Track);

	const TArray<FString>& BindingFieldNames();

	const TArray<FString>& TrackFieldNames();

	const TArray<FString>& ParameterFieldNames();

	TSharedPtr<FJsonObject> TrackJson(const UMovieSceneTrack* Track, const FGuid& Binding, bool bMaster, int32 Index, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	void ApplyPage(int32 Total, int32 Offset, int32 Limit, int32& OutStart, int32& OutEnd);

	TArray<FGuid> ChildBindings(UMovieScene* MovieScene, const FGuid& Guid);

	bool FindBindingRecord(UMovieScene* MovieScene, const FGuid& Guid, FMovieScenePossessable*& OutPossessable, FMovieSceneSpawnable*& OutSpawnable);

	const UClass* BindingClass(UMovieScene* MovieScene, const FGuid& Guid);

	bool IsCameraClass(const UClass* Class);

	FUnrealMCPStatus ParseBindingGuid(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, FGuid& OutGuid, bool& bPresent);

	FUnrealMCPStatus RequireBinding(UMovieScene* MovieScene, const FGuid& Guid);

	void CollectOwnerTracks(UMovieScene* MovieScene, const FGuid& Binding, bool bMaster, TArray<UMovieSceneTrack*>& OutTracks);

	UMovieSceneSection* FirstSection(UMovieSceneTrack* Track);

	UMovieSceneSection* EnsureSection(UMovieSceneTrack* Track, UMovieScene* MovieScene);

	bool ReadVector3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FVector& OutValue, FString& OutError);

	bool ReadRotator(const TSharedPtr<FJsonObject>& Object, FRotator& OutValue, FString& OutError);

	float EvaluateFloat(const FMovieSceneFloatChannel* Channel, FFrameNumber Frame, float Fallback);

	TArray<TSharedPtr<FJsonValue>> TransformKeysJson(const UMovieScene* MovieScene, const UMovieScene3DTransformSection* Section, int32 Offset = 0, int32 Limit = 0, int32* OutTotal = nullptr);

	TArray<TSharedPtr<FJsonValue>> BoolKeysJson(const UMovieScene* MovieScene, const FMovieSceneBoolChannel& Channel);

	FUnrealMCPStatus WriteTransformKeys(UMovieScene* MovieScene, UMovieScene3DTransformSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp);

	FUnrealMCPStatus WriteBoolKeys(UMovieScene* MovieScene, UMovieSceneBoolSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* ValueError = TEXT("visibility key value must be a bool"));

	FUnrealMCPStatus WriteFadeKeys(UMovieScene* MovieScene, UMovieSceneFadeSection* Section, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp);

	bool ActorAlreadyBound(ULevelSequence* Sequence, UWorld* World, AActor* Actor);

	FUnrealMCPStatus ParseDisplayRate(const TSharedPtr<FJsonObject>& Params, FFrameRate& OutRate, bool& bPresent);

	bool ReadOptionalNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool& bPresent, double& OutValue, FString& OutError);

	TSharedPtr<FJsonObject> AnimationJson(const UMovieScene* MovieScene, const UMovieSceneSkeletalAnimationSection* Section, int32 Index);

	UAnimSequenceBase* LoadAnimation(const FString& Path, FString& OutCode, FString& OutError);

	bool SequenceReferences(const UMovieSceneSequence* Root, const ULevelSequence* Target, TSet<const UMovieSceneSequence*>& Visited);

	FString EventName(UMovieSceneEventSectionBase* Section, FMovieSceneEvent& Event, UBlueprint* Director);

	TSharedPtr<ISequencer> FindSequencer(ULevelSequence* Sequence);

	TSharedPtr<FJsonObject> TimeJson(ULevelSequence* Sequence, const TSharedPtr<ISequencer>& Sequencer);

	FGuid CreateSpawnableObject(ULevelSequence* Sequence, UObject* Source, FString& OutError);

	FString AttachmentRuleName(EAttachmentRule Rule);

	FUnrealMCPStatus ParseAttachmentRule(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, EAttachmentRule& OutRule);

	AActor* ResolveBindingActor(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Guid, FString& OutCode, FString& OutError, TSharedPtr<FJsonObject>* OutDetails = nullptr);

	UActorComponent* FindNamedComponent(AActor* Actor, const FString& Name, FString& OutError);

	FGuid FindChildComponent(UMovieScene* MovieScene, const FGuid& ParentGuid, const FString& ComponentName);

	FUnrealMCPStatus EnsureComponentBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& ParentGuid, UActorComponent* Component, AActor* Actor, bool bErrorIfExists, FGuid& OutGuid);

	FString KindFromProperty(FProperty* Property);

	FUnrealMCPStatus ResolveProperty(const UClass* Class, const FString& PropertyName, const FString& PropertyPath, FString& OutKind);

	UMovieScenePropertyTrack* FindPropertyTrack(UMovieScene* MovieScene, const FGuid& Binding, const FString& Kind, const FString& Path, int32 Index, int32& OutIndex, bool& bTypeMismatch);

	bool ReadFinite(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, float& OutValue, FString& OutError);

	TArray<TSharedPtr<FJsonValue>> CompositeFloatKeys(const UMovieScene* MovieScene, const TArray<const FMovieSceneFloatChannel*>& Channels, const TArray<FString>& Fields, const TArray<float>& Fallbacks);

	FUnrealMCPStatus WriteCompositeFloats(FMovieSceneFloatChannel** Channels, int32 ChannelCount, const TArray<FUnrealMCPTimedKey>& Keys, const TArray<FString>& Fields, EUnrealMCPKeyInterp Interp);

	FString ParameterType(const UMovieSceneParameterSection* Section, FName Name);

	void RemoveParameter(UMovieSceneParameterSection* Section, FName Name);

extern const int32 MaxParameterKeys;

	void AppendParameterKeys(const UMovieScene* MovieScene, const FString& Type, const FName Name, const UMovieSceneParameterSection* Section, TArray<TSharedPtr<FJsonValue>>& OutParameters, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	TArray<TSharedPtr<FJsonValue>> ListSectionParameters(const UMovieScene* MovieScene, const UMovieSceneParameterSection* Section, int32 Offset = 0, int32 Limit = 0, const FUnrealMCPJsonFieldSet* Fields = nullptr, int32* OutTotal = nullptr);

	FUnrealMCPStatus ResolveMaterialBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, const FString& ComponentName, bool bCreate, FGuid& OutBinding);

	UMovieSceneComponentMaterialTrack* FindMaterialTrack(UMovieScene* MovieScene, const FGuid& Binding, int32 MaterialIndex);

	TSharedPtr<FJsonObject> AttachmentJson(const UMovieScene* MovieScene, const FGuid& Binding, int32 TrackIndex, int32 SectionIndex, const UMovieScene3DAttachSection* Section);

	bool CameraProperty(const FString& Key, FString& OutName, FString& OutPath);

	FUnrealMCPStatus ResolveCameraBinding(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, bool bCreate, FGuid& OutBinding);

	TArray<TSharedPtr<FJsonValue>> ReadPropertyKeyValues(const UMovieScene* MovieScene, const UMovieSceneTrack* Track, const FString& Kind);

	FUnrealMCPResult GetBindingPropertyKeys(ULevelSequence* Sequence, UMovieScene* MovieScene, const FGuid& Binding, const FString& PropertyName, const FString& PropertyPath, int32 Index, int32 Offset = 0, int32 Limit = 0);

	FUnrealMCPResult SetBindingPropertyKeys(ULevelSequence* Sequence, UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, const FGuid& Binding, const FString& PropertyName, const FString& PropertyPath, int32 Index, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp);

	enum class TrackOwner : uint8
	{
		Master,
		Binding,
		Either
	};

	struct TrackRef
	{
		UMovieSceneTrack* Track = nullptr;
		FGuid Binding;
		bool bMaster = false;
		int32 Index = 0;
		FString Type;
	};

	struct TrackPage
	{
		int32 Offset = 0;
		int32 Limit = 0;
		int32 Seen = 0;
		const FUnrealMCPJsonFieldSet* Fields = nullptr;
		TArray<TSharedPtr<FJsonValue>> Rows;
	};

	using ChildMap = TMap<FGuid, TArray<FGuid>>;

	template <typename TrackClass>
	TrackClass* FindOrAddMasterTrack(UMovieScene* MovieScene)
	{
		for (UMovieSceneTrack* Track : MovieScene->GetMasterTracks())
		{
			if (Track && Track->GetClass() == TrackClass::StaticClass())
			{
				return static_cast<TrackClass*>(Track);
			}
		}
		return MovieScene->AddMasterTrack<TrackClass>();
	};

	template <typename TrackClass>
	TrackClass* FindOrAddBindingTrack(UMovieScene* MovieScene, const FGuid& Binding)
	{
		if (TrackClass* Track = MovieScene->FindTrack<TrackClass>(Binding))
		{
			return Track;
		}
		return MovieScene->AddTrack<TrackClass>(Binding);
	};

	struct ParameterEdit
	{
		FName Name;
		FString Type;
		bool bClear = false;
		EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
		TArray<FUnrealMCPTimedKey> Keys;
	};

	TrackOwner TrackOwnerKind(const FString& Type);

	void AppendTracks(const TArray<UMovieSceneTrack*>& Tracks, const FGuid& Binding, bool bMaster, TrackPage& Page);

	ChildMap BuildChildMap(UMovieScene* MovieScene);

	TSharedPtr<FJsonObject> BindingJson(UMovieScene* MovieScene, const FGuid& Guid, const FString& Name, const UClass* Class, const FString& Kind, const FGuid& Parent, const FUnrealMCPJsonFieldSet* Fields = nullptr, const ChildMap* ChildMap = nullptr);

	TSharedPtr<FJsonObject> PossessableJson(UMovieScene* MovieScene, const FMovieScenePossessable& Possessable, const FUnrealMCPJsonFieldSet* Fields = nullptr, const ChildMap* ChildMap = nullptr);

	TSharedPtr<FJsonObject> SpawnableJson(UMovieScene* MovieScene, const FMovieSceneSpawnable& Spawnable, const FUnrealMCPJsonFieldSet* Fields = nullptr, const ChildMap* ChildMap = nullptr);

	FUnrealMCPStatus FindTypedTrack(UMovieScene* MovieScene, const FString& Type, const FGuid& Binding, bool bBindingSpecified, int32 Index, TrackRef& OutTrack);

	FUnrealMCPStatus ParseParameterEdits(UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, bool bCollection, const UMaterialParameterCollection* Collection, TArray<ParameterEdit>& OutEdits);

	FUnrealMCPStatus ApplyParameterEdits(UMovieScene* MovieScene, UMovieSceneParameterSection* Section, const TArray<ParameterEdit>& Edits);
}
