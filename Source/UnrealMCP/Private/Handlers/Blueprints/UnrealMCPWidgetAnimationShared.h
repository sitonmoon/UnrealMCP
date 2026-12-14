// Shared declarations for _WidgetHandler. Definitions live in UnrealMCPWidgetAnimation.cpp.
#pragma once

#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Animation/MovieScene2DTransformSection.h"
#include "Animation/MovieScene2DTransformTrack.h"
#include "Animation/MovieSceneMarginSection.h"
#include "Animation/MovieSceneMarginTrack.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Misc/EnumClassFlags.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Curves/RichCurve.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneObjectPathChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Components/PanelSlot.h"
#include "Components/Widget.h"
#include "K2Node_WidgetAnimationEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneByteSection.h"
#include "Sections/MovieSceneColorSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Sections/MovieSceneObjectPropertySection.h"
#include "Sections/MovieSceneParameterSection.h"
#include "Sections/MovieSceneStringSection.h"
#include "Sections/MovieSceneVectorSection.h"
#include "Slate/WidgetTransform.h"
#include "Styling/SlateColor.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneByteTrack.h"
#include "Tracks/MovieSceneColorTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Tracks/MovieSceneStringTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "Animation/MovieSceneWidgetMaterialTrack.h"
#include "Animation/WidgetMaterialTrackUtilities.h"
#include "UObject/EnumProperty.h"
#include "Layout/Margin.h"
#include "MovieScene.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"

namespace _WidgetHandler
{
FUnrealMCPStatus ApplyPlaybackRange(UMovieScene* MovieScene, double Start, double End);

	bool HasFunctionNamed(const UWidgetBlueprint* WidgetBlueprint, const FString& Name);

	FUnrealMCPStatus ValidateAnimationName(UWidgetBlueprint* WidgetBlueprint, const FString& Name, const UWidgetAnimation* Current);

	FString MakeUniqueAnimationName(UWidgetBlueprint* WidgetBlueprint);

	UK2Node_WidgetAnimationEvent* CreateAnimationEventNode(
		UWidgetBlueprint* WidgetBlueprint,
		UWidgetAnimation* Animation,
		EWidgetAnimationEvent Action,
		FName UserTag,
		UEdGraph* Graph,
		int32 X,
		int32 Y,
		FString& OutError);

	bool CollectAnimationEvents(
		UWidgetBlueprint* WidgetBlueprint,
		const UWidgetAnimation* Animation,
		TArray<TPair<EWidgetAnimationEvent, FName>>& OutEvents);

	int32 CopyAnimationEvents(
		UWidgetBlueprint* TargetBlueprint,
		UWidgetAnimation* Animation,
		const TArray<TPair<EWidgetAnimationEvent, FName>>& Events,
		int32& OutSkipped);

	UWidgetAnimation* DuplicateWidgetAnimation(
		UWidgetBlueprint* TargetBlueprint,
		UWidgetAnimation* Source,
		const FString& NewName,
		const TMap<FName, FName>& Remap,
		FUnrealMCPResult& OutError);

	int32 CountTracks(const UWidgetAnimation* Animation);

	TSharedPtr<FJsonObject> AnimationToJson(const UWidgetAnimation* Animation);

	const FWidgetAnimationBinding* FindAnimationBinding(const UWidgetAnimation* Animation, const UWidget* Widget, bool bSlot);

	FGuid EnsurePossessable(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, UWidget* Widget, bool bSlot);

	UMovieScenePropertyTrack* FindPropertyTrack(UMovieScene* MovieScene, const FGuid& Guid, FName PropertyName);

	void DiscardPossessable(UMovieScene* MovieScene, const FGuid& Guid);

	int32 ChannelKeyCount(const FMovieSceneFloatChannel& Channel);

	int32 CountTrackKeys(const UMovieSceneTrack* Track);

	void AppendTrackJson(
		TArray<TSharedPtr<FJsonValue>>& OutTracks,
		const UWidgetAnimation* Animation,
		const FString& WidgetName,
		bool bSlot,
		const UMovieSceneTrack* Track);

	void RemoveAnimationEventNodes(UWidgetBlueprint* WidgetBlueprint, FName AnimationName);

	bool ReadVector2(const TSharedPtr<FJsonObject>& Key, const TCHAR* Field, FVector2D& OutValue, bool& bPresent, FString& OutError);

	FMovieSceneFloatChannel* MutableFloatChannel(UMovieSceneSection* Section, int32 Index);

	UMovieSceneSection* PrimarySection(UMovieScenePropertyTrack* Track, UMovieScene* MovieScene);

	bool FindChannelValue(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, float& OutValue);

	bool TangentAt(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, float& OutArrive, float& OutLeave);

	void PutNumberTangents(TSharedPtr<FJsonObject> Key, const FMovieSceneFloatChannel& Channel, FFrameNumber Frame);

	void PutFieldTangents(TSharedPtr<FJsonObject> Arrive, TSharedPtr<FJsonObject> Leave, const TCHAR* Field, const FMovieSceneFloatChannel& Channel, FFrameNumber Frame);

	FUnrealMCPStatus ReadTangentNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, bool& bPresent, float& OutValue);

	FUnrealMCPStatus ApplyUserTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, TFunctionRef<FUnrealMCPStatus(const TSharedPtr<FJsonObject>&, bool&, float&, bool&, float&)> Read);

	FUnrealMCPStatus ApplyScalarTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys);

	bool KeysHaveTangents(const TArray<FUnrealMCPTimedKey>& Keys);

	FUnrealMCPStatus ApplyComponentTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* Component);

	FUnrealMCPStatus ApplyNestedTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* Group, const TCHAR* Component);

	void AppendFrames(const FMovieSceneFloatChannel& Channel, TArray<FFrameNumber>& Frames);

	void SetVectorField(const TSharedPtr<FJsonObject>& Key, const TCHAR* Field, float X, float Y);

	FString EnumShortName(const UEnum* Enum, int64 Value);

	FUnrealMCPStatus ResolveByteValue(const TSharedPtr<FJsonObject>& Key, UEnum* Enum, uint8& OutValue);

	FUnrealMCPStatus ReadBoolValue(const TSharedPtr<FJsonObject>& Key, bool& OutValue);

	bool ParseBrushPath(const FString& Property, TArray<FName>& OutPath);

	FString BrushPathString(const TArray<FName>& Path);

	FUnrealMCPStatus ResolveBrush(UWidget* Widget, const FString& Property, TArray<FName>& OutPath, UMaterialInterface*& OutMaterial);

	int32 CountMaterialParameters(const UMovieSceneParameterSection* Section);

	TArray<FString> MaterialParameterNames(const UMovieSceneParameterSection* Section);

	TArray<FString> TrackPropertyNames(UMovieScene* MovieScene, const FGuid& Guid);

	FUnrealMCPResult ParameterNotFound(
		const FString& Parameter,
		const UMovieSceneParameterSection* Section);

	FUnrealMCPResult TrackNotFound(
		const FString& PropertyName,
		const TArray<FString>& Candidates);

	UMovieSceneWidgetMaterialTrack* FindMaterialTrack(UMovieScene* MovieScene, const FGuid& Guid, const TArray<FName>& Path);

	UMovieSceneParameterSection* MaterialSection(UMovieSceneWidgetMaterialTrack* Track, UMovieScene* MovieScene, bool bCreate);

	void RemoveMaterialBindingIfEmpty(UWidgetAnimation* Animation, UMovieScene* MovieScene, const FGuid& Guid, UMovieSceneTrack* Track);

	const TCHAR* InfinityName(ERichCurveExtrapolation Extrapolation);

	bool ParseInfinity(const FString& Name, ERichCurveExtrapolation& OutExtrapolation);

	void CollectSectionFloatChannels(UMovieSceneSection* Section, TArray<FMovieSceneFloatChannel*>& OutChannels);

	void WriteInfinityFields(TSharedPtr<FJsonObject> Payload, const TArray<FMovieSceneFloatChannel*>& Channels);

	enum class TrackKind : uint8
	{
		Float,
		Bool,
		Byte,
		Color,
		Transform,
		Margin,
		Vector,
		Integer,
		String,
		Object,
		Transform3D,
		Other
	};

	enum class MaterialParameterKind : uint8
	{
		None,
		Scalar,
		Bool,
		Vector,
		Color
	};

	struct TrackType
	{
		TrackKind Kind = TrackKind::Other;
		UClass* TrackClass = nullptr;
		UEnum* Enum = nullptr;
		UClass* PropertyClass = nullptr;
		int32 Channels = 0;
	};

	struct ResolvedTarget
	{
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UObject* PropertyObject = nullptr;
		FProperty* Property = nullptr;
		TrackType Type;
		bool bSlot = false;
	};

	const TCHAR* TrackKindName(TrackKind Kind);

	TrackKind KindFromTrack(const UMovieSceneTrack* Track);

	TrackType TypeFromProperty(FProperty* Property, FString& OutError);

	TArray<TSharedPtr<FJsonValue>> KeysFromSection(const UMovieScene* MovieScene, UMovieSceneSection* Section, TrackKind Kind, UEnum* Enum);

	FUnrealMCPStatus WriteKeys(UMovieScene* MovieScene, UMovieSceneSection* Section, TrackKind Kind, UEnum* Enum, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp);

	FUnrealMCPStatus ResolveTarget(UWidgetBlueprint* WidgetBlueprint, const TSharedPtr<FJsonObject>& Params, ResolvedTarget& OutTarget);

	const TCHAR* MaterialParameterKindName(MaterialParameterKind Kind);

	bool ParseMaterialParameterKind(const FString& Name, MaterialParameterKind& OutKind);

	bool MaterialHasParameter(const UMaterialInterface* Material, FName Name, MaterialParameterKind Kind);

	MaterialParameterKind FindMaterialParameterKind(const UMovieSceneParameterSection* Section, FName Name);

	TArray<TSharedPtr<FJsonValue>> MaterialKeysToJson(UMovieScene* MovieScene, UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind);

	FUnrealMCPStatus WriteMaterialKeys(UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp);

	FUnrealMCPStatus ResolveMaterialRequest(
		UWidgetBlueprint* WidgetBlueprint,
		const TSharedPtr<FJsonObject>& Params,
		bool bRequireKind,
		UWidgetAnimation*& OutAnimation,
		UMovieScene*& OutMovieScene,
		UWidget*& OutWidget,
		TArray<FName>& OutPath,
		UMaterialInterface*& OutMaterial,
		FName& OutParameter,
		MaterialParameterKind& OutKind);

	bool KindHasInfinity(TrackKind Kind);

	void CollectMaterialFloatChannels(UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind, TArray<FMovieSceneFloatChannel*>& OutChannels);
}
