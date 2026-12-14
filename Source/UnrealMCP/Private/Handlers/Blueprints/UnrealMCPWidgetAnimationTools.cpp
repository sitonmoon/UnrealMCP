// Methods split out of UnrealMCPWidgetAnimation.cpp as an independent translation unit.
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"

#include "Animation/MovieScene2DTransformSection.h"
#include "Animation/MovieScene2DTransformTrack.h"
#include "Animation/MovieSceneMarginSection.h"
#include "Animation/MovieSceneMarginTrack.h"
#include "Animation/UMGSequencePlayer.h"
#include "Animation/UMGSequenceTickManager.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/UserWidget.h"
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
#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListAnimations(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Animations;
	for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (Animation)
		{
			Animations.Add(MakeShareable(new FJsonValueObject(_WidgetHandler::AnimationToJson(Animation))));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("animations"), Animations);
	Payload->SetNumberField(TEXT("count"), Animations.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("animations"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	if (!Animation)
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}

	TSharedPtr<FJsonObject> Payload = _WidgetHandler::AnimationToJson(Animation);
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetBoolField(TEXT("has_movie_scene"), Animation->GetMovieScene() != nullptr);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCreateAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		Name = _WidgetHandler::MakeUniqueAnimationName(WidgetBlueprint);
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to allocate an animation name"));
		}
	}
	else
	{
		const FUnrealMCPStatus NameError = _WidgetHandler::ValidateAnimationName(WidgetBlueprint, Name, nullptr);
		if (!NameError.bOk)
		{
			return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
		}
	}

	const bool bHasStart = Params.IsValid() && Params->HasField(TEXT("start"));
	const bool bHasEnd = Params.IsValid() && Params->HasField(TEXT("end"));
	const double Start = bHasStart ? FUnrealMCPUtils::GetNumberParam(Params, TEXT("start")) : 0.0;
	const double End = bHasEnd ? FUnrealMCPUtils::GetNumberParam(Params, TEXT("end")) : 5.0;
	if (!FMath::IsFinite(Start) || !FMath::IsFinite(End) || End <= Start)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("end must be greater than start"));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Create Widget Animation")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		UWidgetAnimation* Animation = NewObject<UWidgetAnimation>(WidgetBlueprint, NAME_None, RF_Transactional);
		if (!Animation)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create widget animation"));
		}
		Animation->SetDisplayLabel(Name);
		if (!Animation->Rename(*Name))
		{
			Transaction.Cancel();
			Animation->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to name animation '%s'"), *Name));
		}

		UMovieScene* MovieScene = NewObject<UMovieScene>(Animation, FName(*Name), RF_Transactional);
		if (!MovieScene)
		{
			Transaction.Cancel();
			Animation->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create movie scene"));
		}
		Animation->MovieScene = MovieScene;
		MovieScene->SetDisplayRate(FFrameRate(20, 1));
		const FUnrealMCPStatus RangeError = _WidgetHandler::ApplyPlaybackRange(MovieScene, Start, End);
		if (!RangeError.bOk)
		{
			Transaction.Cancel();
			Animation->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			return FUnrealMCPResult::Error(RangeError.Code, RangeError.Message);
		}

		WidgetBlueprint->Animations.Add(Animation);
		Payload = _WidgetHandler::AnimationToJson(Animation);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleRenameAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	if (!Animation || !Animation->GetMovieScene())
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}
	if (Animation->GetName() == NewName)
	{
		TSharedPtr<FJsonObject> Unchanged = _WidgetHandler::AnimationToJson(Animation);
		Unchanged->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		return FUnrealMCPResult::Ok(Unchanged);
	}

	const FUnrealMCPStatus NameError = _WidgetHandler::ValidateAnimationName(WidgetBlueprint, NewName, Animation);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FName OldName = Animation->GetFName();
	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Rename Widget Animation")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Animation);
		UMovieScene* MovieScene = Animation->GetMovieScene();
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		Animation->SetDisplayLabel(NewName);
		if (!Animation->Rename(*NewName) || !MovieScene->Rename(*NewName))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to rename animation '%s' to '%s'"), *Name, *NewName));
		}
		FBlueprintEditorUtils::ReplaceVariableReferences(WidgetBlueprint, OldName, FName(*NewName));
		Payload = _WidgetHandler::AnimationToJson(Animation);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleDeleteAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	if (!Animation)
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Delete Widget Animation")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		const FName AnimationName = Animation->GetFName();
		_WidgetHandler::RemoveAnimationEventNodes(WidgetBlueprint, AnimationName);
		Animation->Rename(nullptr, GetTransientPackage());
		WidgetBlueprint->Animations.Remove(Animation);
		Payload->SetStringField(TEXT("name"), AnimationName.ToString());
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetAnimationRange(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	UMovieScene* MovieScene = Animation ? Animation->GetMovieScene() : nullptr;
	if (!Animation || !MovieScene)
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("start")) || !Params->HasField(TEXT("end")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and end are required"));
	}

	const double Start = FUnrealMCPUtils::GetNumberParam(Params, TEXT("start"));
	const double End = FUnrealMCPUtils::GetNumberParam(Params, TEXT("end"));
	const FUnrealMCPStatus RangeError = FUnrealMCPUtils::ValidateInclusiveRange(MovieScene, Start, End);
	if (!RangeError.bOk)
	{
		return FUnrealMCPResult::Error(RangeError.Code, RangeError.Message);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Animation Range")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Animation);
		const FUnrealMCPStatus Applied = _WidgetHandler::ApplyPlaybackRange(MovieScene, Start, End);
		if (!Applied.bOk)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(Applied.Code, Applied.Message);
		}
		Payload = _WidgetHandler::AnimationToJson(Animation);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListTracks(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	TArray<UWidgetAnimation*> Animations;
	if (!AnimationName.IsEmpty())
	{
		UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
		if (!Animation)
		{
			return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, AnimationName);
		}
		Animations.Add(Animation);
	}
	else
	{
		for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
		{
			if (Animation)
			{
				Animations.Add(Animation);
			}
		}
	}

	struct FTrackEntry
	{
		UWidgetAnimation* Animation = nullptr;
		FString WidgetName;
		bool bSlot = false;
		UMovieSceneTrack* Track = nullptr;
	};
	TArray<FTrackEntry> Entries;
	for (UWidgetAnimation* Animation : Animations)
	{
		UMovieScene* MovieScene = Animation->GetMovieScene();
		if (!MovieScene)
		{
			continue;
		}
		for (UMovieSceneTrack* Track : MovieScene->GetMasterTracks())
		{
			if (Track)
			{
				Entries.Add({Animation, FString(), false, Track});
			}
		}
		for (const FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			FMovieSceneBinding* SceneBinding = MovieScene->FindBinding(Binding.AnimationGuid);
			if (!SceneBinding)
			{
				continue;
			}
			for (UMovieSceneTrack* Track : SceneBinding->GetTracks())
			{
				if (Track)
				{
					Entries.Add({Animation, Binding.WidgetName.ToString(), !Binding.SlotWidgetName.IsNone(), Track});
				}
			}
		}
	}

	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult WidgetPageError;
	if (!_WidgetHandler::ReadWidgetPage(
			Params, 100, 1000, Offset, Limit, WidgetPageError))
	{
		return WidgetPageError;
	}
	const int32 End = Limit > 0 ? FMath::Min(Entries.Num(), Offset + Limit) : Entries.Num();

	TArray<TSharedPtr<FJsonValue>> Tracks;
	for (int32 Index = Offset; Index < End; ++Index)
	{
		const FTrackEntry& Entry = Entries[Index];
		_WidgetHandler::AppendTrackJson(Tracks, Entry.Animation, Entry.WidgetName, Entry.bSlot, Entry.Track);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("tracks"), Tracks);
	Payload->SetNumberField(TEXT("total"), Entries.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Tracks.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Entries.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult WidgetPageError;
	if (!_WidgetHandler::ReadWidgetPage(
			Params, 0, 2000, Offset, Limit, WidgetPageError))
	{
		return WidgetPageError;
	}

	if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter")).IsEmpty())
	{
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UMaterialInterface* Material = nullptr;
		TArray<FName> Path;
		FName Parameter = NAME_None;
		_WidgetHandler::MaterialParameterKind RequestedKind = _WidgetHandler::MaterialParameterKind::None;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveMaterialRequest(WidgetBlueprint, Params, false, Animation, MovieScene, Widget, Path, Material, Parameter, RequestedKind);
		if (!Resolved.bOk)
		{
			return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
		}
		const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Animation, Widget, false);
		UMovieSceneWidgetMaterialTrack* Track = Binding ? _WidgetHandler::FindMaterialTrack(MovieScene, Binding->AnimationGuid, Path) : nullptr;
		UMovieSceneParameterSection* Section = _WidgetHandler::MaterialSection(Track, MovieScene, false);
		_WidgetHandler::MaterialParameterKind Kind = _WidgetHandler::FindMaterialParameterKind(Section, Parameter);
		if (RequestedKind != _WidgetHandler::MaterialParameterKind::None && Kind != _WidgetHandler::MaterialParameterKind::None && Kind != RequestedKind)
		{
			return FUnrealMCPResult::Error(TEXT("TrackTypeMismatch"), FString::Printf(TEXT("Parameter '%s' is %s"), *Parameter.ToString(), _WidgetHandler::MaterialParameterKindName(Kind)));
		}
		if (Kind == _WidgetHandler::MaterialParameterKind::None)
		{
			return _WidgetHandler::ParameterNotFound(Parameter.ToString(), Section);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("animation"), Animation->GetName());
		Payload->SetStringField(TEXT("widget"), Widget->GetName());
		Payload->SetBoolField(TEXT("slot"), false);
		Payload->SetStringField(TEXT("property"), _WidgetHandler::BrushPathString(Path));
		Payload->SetStringField(TEXT("parameter"), Parameter.ToString());
		Payload->SetStringField(TEXT("type"), TEXT("material"));
		Payload->SetStringField(TEXT("parameter_type"), _WidgetHandler::MaterialParameterKindName(Kind));
		int32 Total = 0;
		const TArray<TSharedPtr<FJsonValue>> Keys = FUnrealMCPUtils::PageJsonValues(
			_WidgetHandler::MaterialKeysToJson(MovieScene, Section, Parameter, Kind), Offset, Limit, &Total);
		Payload->SetArrayField(TEXT("keys"), Keys);
		const int32 EffectiveOffset = FMath::Min(Offset, Total);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Keys.Num());
		Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Keys.Num() < Total);
		if (Kind == _WidgetHandler::MaterialParameterKind::Scalar || Kind == _WidgetHandler::MaterialParameterKind::Vector || Kind == _WidgetHandler::MaterialParameterKind::Color)
		{
			TArray<FMovieSceneFloatChannel*> Channels;
			_WidgetHandler::CollectMaterialFloatChannels(Section, Parameter, Kind, Channels);
			_WidgetHandler::WriteInfinityFields(Payload, Channels);
		}
		return FUnrealMCPResult::Ok(Payload);
	}

	_WidgetHandler::ResolvedTarget Target;
	const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveTarget(WidgetBlueprint, Params, Target);
	if (!Resolved.bOk)
	{
		return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
	}

	TArray<TSharedPtr<FJsonValue>> AllKeys;
	const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Target.Animation, Target.Widget, Target.bSlot);
	UMovieScenePropertyTrack* Track = nullptr;
	if (Binding)
	{
		Track = _WidgetHandler::FindPropertyTrack(Target.MovieScene, Binding->AnimationGuid, Target.Property->GetFName());
	}
	if (!Track)
	{
		const TArray<FString> TrackNames = Binding
			? _WidgetHandler::TrackPropertyNames(Target.MovieScene, Binding->AnimationGuid)
			: TArray<FString>();
		return _WidgetHandler::TrackNotFound(Target.Property->GetName(), TrackNames);
	}
	if (Track->GetClass() != Target.Type.TrackClass)
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), FString::Printf(TEXT("Track '%s' is not a supported %s track"), *Target.Property->GetName(), _WidgetHandler::TrackKindName(Target.Type.Kind)));
	}

	TArray<UMovieSceneSection*> Sections(Track->GetAllSections());
	UEnum* Enum = nullptr;
	if (UMovieSceneByteTrack* ByteTrack = Cast<UMovieSceneByteTrack>(Track))
	{
		Enum = ByteTrack->GetEnum();
	}
	if (Sections.Num() > 0)
	{
		AllKeys = _WidgetHandler::KeysFromSection(Target.MovieScene, Sections[0], Target.Type.Kind, Enum);
	}

	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Keys = FUnrealMCPUtils::PageJsonValues(AllKeys, Offset, Limit, &Total);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("animation"), Target.Animation->GetName());
	Payload->SetStringField(TEXT("widget"), Target.Widget->GetName());
	Payload->SetBoolField(TEXT("slot"), Target.bSlot);
	Payload->SetStringField(TEXT("property"), Target.Property->GetName());
	Payload->SetStringField(TEXT("type"), _WidgetHandler::TrackKindName(Target.Type.Kind));
	if (Target.Type.Kind == _WidgetHandler::TrackKind::Vector)
	{
		Payload->SetNumberField(TEXT("channels"), Target.Type.Channels);
	}
	Payload->SetArrayField(TEXT("keys"), Keys);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Keys.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Keys.Num() < Total);
	if (_WidgetHandler::KindHasInfinity(Target.Type.Kind) && Sections.Num() > 0)
	{
		TArray<FMovieSceneFloatChannel*> Channels;
		_WidgetHandler::CollectSectionFloatChannels(Sections[0], Channels);
		_WidgetHandler::WriteInfinityFields(Payload, Channels);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter")).IsEmpty())
	{
		if (FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter_type")).Equals(TEXT("bool"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), TEXT("4.27 does not play bool material parameters"));
		}
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UMaterialInterface* Material = nullptr;
		TArray<FName> Path;
		FName Parameter = NAME_None;
		_WidgetHandler::MaterialParameterKind Kind = _WidgetHandler::MaterialParameterKind::None;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveMaterialRequest(WidgetBlueprint, Params, true, Animation, MovieScene, Widget, Path, Material, Parameter, Kind);
		if (!Resolved.bOk)
		{
			return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
		}
		EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
		bool bInterpSpecified = false;
		const FUnrealMCPStatus InterpError = FUnrealMCPUtils::ParseInterp(Params, Interp, &bInterpSpecified);
		if (!InterpError.bOk)
		{
			return FUnrealMCPResult::Error(InterpError.Code, InterpError.Message);
		}
		if (bInterpSpecified && Kind == _WidgetHandler::MaterialParameterKind::Bool)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("interp applies to scalar, vector, and color parameters"));
		}
		TArray<FUnrealMCPTimedKey> Keys;
		const FUnrealMCPStatus KeyError = FUnrealMCPUtils::ParseTimedKeys(MovieScene, Params, Keys);
		if (!KeyError.bOk)
		{
			return FUnrealMCPResult::Error(KeyError.Code, KeyError.Message);
		}
		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Material Keys")));
			FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
			const FGuid Guid = _WidgetHandler::EnsurePossessable(WidgetBlueprint, Animation, Widget, false);
			UMovieSceneWidgetMaterialTrack* Track = _WidgetHandler::FindMaterialTrack(MovieScene, Guid, Path);
			if (!Track)
			{
				FUnrealMCPUtils::PrepareTransactional(MovieScene);
				Track = Cast<UMovieSceneWidgetMaterialTrack>(MovieScene->AddTrack(UMovieSceneWidgetMaterialTrack::StaticClass(), Guid));
				if (!Track)
				{
					Transaction.Cancel();
					return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add material track"));
				}
				Track->SetBrushPropertyNamePath(Path);
			}
			UMovieSceneParameterSection* Section = _WidgetHandler::MaterialSection(Track, MovieScene, true);
			if (!Section)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material section"));
			}
			const FUnrealMCPStatus Written = _WidgetHandler::WriteMaterialKeys(Section, Parameter, Kind, Keys, Interp);
			if (!Written.bOk)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(Written.Code, Written.Message);
			}
			Payload->SetStringField(TEXT("animation"), Animation->GetName());
			Payload->SetStringField(TEXT("widget"), Widget->GetName());
			Payload->SetBoolField(TEXT("slot"), false);
			Payload->SetStringField(TEXT("property"), _WidgetHandler::BrushPathString(Path));
			Payload->SetStringField(TEXT("parameter"), Parameter.ToString());
			Payload->SetStringField(TEXT("type"), TEXT("material"));
			Payload->SetStringField(TEXT("parameter_type"), _WidgetHandler::MaterialParameterKindName(Kind));
			Payload->SetNumberField(TEXT("key_count"), Keys.Num());
		}
		return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	}

	_WidgetHandler::ResolvedTarget Target;
	const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveTarget(WidgetBlueprint, Params, Target);
	if (!Resolved.bOk)
	{
		return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
	}

	EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
	bool bInterpSpecified = false;
	const FUnrealMCPStatus InterpError = FUnrealMCPUtils::ParseInterp(Params, Interp, &bInterpSpecified);
	if (!InterpError.bOk)
	{
		return FUnrealMCPResult::Error(InterpError.Code, InterpError.Message);
	}
	if (bInterpSpecified && Target.Type.Kind != _WidgetHandler::TrackKind::Float && Target.Type.Kind != _WidgetHandler::TrackKind::Color
		&& Target.Type.Kind != _WidgetHandler::TrackKind::Transform && Target.Type.Kind != _WidgetHandler::TrackKind::Margin
		&& Target.Type.Kind != _WidgetHandler::TrackKind::Vector && Target.Type.Kind != _WidgetHandler::TrackKind::Transform3D)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("interp applies to float, color, transform, margin, vector, and transform3d tracks"));
	}

	TArray<FUnrealMCPTimedKey> Keys;
	const FUnrealMCPStatus KeyError = FUnrealMCPUtils::ParseTimedKeys(Target.MovieScene, Params, Keys);
	if (!KeyError.bOk)
	{
		return FUnrealMCPResult::Error(KeyError.Code, KeyError.Message);
	}

	if (const FWidgetAnimationBinding* ExistingBinding = _WidgetHandler::FindAnimationBinding(Target.Animation, Target.Widget, Target.bSlot))
	{
		if (UMovieScenePropertyTrack* Existing = _WidgetHandler::FindPropertyTrack(Target.MovieScene, ExistingBinding->AnimationGuid, Target.Property->GetFName()))
		{
			if (Existing->GetClass() != Target.Type.TrackClass)
			{
				return FUnrealMCPResult::Error(
					TEXT("TrackTypeMismatch"),
					FString::Printf(TEXT("Track '%s' is %s and cannot store %s keys"), *Target.Property->GetName(), *Existing->GetClass()->GetName(), _WidgetHandler::TrackKindName(Target.Type.Kind)));
			}
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Animation Keys")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		const FGuid Guid = _WidgetHandler::EnsurePossessable(WidgetBlueprint, Target.Animation, Target.Widget, Target.bSlot);
		UMovieScenePropertyTrack* Track = _WidgetHandler::FindPropertyTrack(Target.MovieScene, Guid, Target.Property->GetFName());
		if (!Track)
		{
			FUnrealMCPUtils::PrepareTransactional(Target.MovieScene);
			Track = Cast<UMovieScenePropertyTrack>(Target.MovieScene->AddTrack(Target.Type.TrackClass, Guid));
			if (!Track)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to add track '%s'"), *Target.Property->GetName()));
			}
			Track->SetPropertyNameAndPath(Target.Property->GetFName(), Target.Property->GetName());
			if (UMovieSceneObjectPropertyTrack* ObjectTrack = Cast<UMovieSceneObjectPropertyTrack>(Track))
			{
				ObjectTrack->PropertyClass = Target.Type.PropertyClass;
			}
			if (UMovieSceneVectorTrack* VectorTrack = Cast<UMovieSceneVectorTrack>(Track))
			{
				VectorTrack->SetNumChannelsUsed(Target.Type.Channels);
			}
			if (UMovieSceneByteTrack* ByteTrack = Cast<UMovieSceneByteTrack>(Track))
			{
				ByteTrack->SetEnum(Target.Type.Enum);
			}
		}
		else if (UMovieSceneByteTrack* ByteTrack = Cast<UMovieSceneByteTrack>(Track))
		{
			ByteTrack->SetEnum(Target.Type.Enum);
		}
		else if (UMovieSceneVectorTrack* VectorTrack = Cast<UMovieSceneVectorTrack>(Track))
		{
			if (VectorTrack->GetNumChannelsUsed() != Target.Type.Channels)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(
					TEXT("TrackTypeMismatch"),
					FString::Printf(TEXT("Track '%s' uses %d channels and cannot store %d-channel keys"), *Target.Property->GetName(), VectorTrack->GetNumChannelsUsed(), Target.Type.Channels));
			}
		}
		if (UMovieSceneObjectPropertyTrack* ObjectTrack = Cast<UMovieSceneObjectPropertyTrack>(Track))
		{
			if (!ObjectTrack->PropertyClass)
			{
				ObjectTrack->PropertyClass = Target.Type.PropertyClass;
			}
		}

		UMovieSceneSection* Section = _WidgetHandler::PrimarySection(Track, Target.MovieScene);
		if (!Section)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create track section"));
		}
		if (UMovieSceneObjectPropertySection* ObjectSection = Cast<UMovieSceneObjectPropertySection>(Section))
		{
			if (!ObjectSection->ObjectChannel.GetPropertyClass())
			{
				ObjectSection->ObjectChannel.SetPropertyClass(Target.Type.PropertyClass);
			}
		}

		const FUnrealMCPStatus Written = _WidgetHandler::WriteKeys(Target.MovieScene, Section, Target.Type.Kind, Target.Type.Enum, Keys, Interp);
		if (!Written.bOk)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(Written.Code, Written.Message);
		}

		Payload->SetStringField(TEXT("animation"), Target.Animation->GetName());
		Payload->SetStringField(TEXT("widget"), Target.Widget->GetName());
		Payload->SetBoolField(TEXT("slot"), Target.bSlot);
		Payload->SetStringField(TEXT("property"), Target.Property->GetName());
		Payload->SetStringField(TEXT("type"), _WidgetHandler::TrackKindName(Target.Type.Kind));
		if (Target.Type.Kind == _WidgetHandler::TrackKind::Vector)
		{
			Payload->SetNumberField(TEXT("channels"), Target.Type.Channels);
		}
		if (Target.Type.Kind == _WidgetHandler::TrackKind::Object && Target.Type.PropertyClass)
		{
			Payload->SetStringField(TEXT("object_class"), Target.Type.PropertyClass->GetPathName());
		}
		Payload->SetNumberField(TEXT("key_count"), Keys.Num());
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleRemoveTrack(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	const bool bSlot = FUnrealMCPUtils::GetBoolParam(Params, TEXT("slot"), false);
	if (AnimationName.IsEmpty() || WidgetName.IsEmpty() || PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation, widget, and property are required"));
	}
	if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter")).IsEmpty())
	{
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UMaterialInterface* Material = nullptr;
		TArray<FName> Path;
		FName Parameter = NAME_None;
		_WidgetHandler::MaterialParameterKind RequestedKind = _WidgetHandler::MaterialParameterKind::None;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveMaterialRequest(WidgetBlueprint, Params, false, Animation, MovieScene, Widget, Path, Material, Parameter, RequestedKind);
		if (!Resolved.bOk)
		{
			return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
		}
		const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Animation, Widget, false);
		UMovieSceneWidgetMaterialTrack* Track = Binding ? _WidgetHandler::FindMaterialTrack(MovieScene, Binding->AnimationGuid, Path) : nullptr;
		UMovieSceneParameterSection* Section = _WidgetHandler::MaterialSection(Track, MovieScene, false);
		const _WidgetHandler::MaterialParameterKind Kind = _WidgetHandler::FindMaterialParameterKind(Section, Parameter);
		if (!Track || !Section || Kind == _WidgetHandler::MaterialParameterKind::None)
		{
			return _WidgetHandler::ParameterNotFound(Parameter.ToString(), Section);
		}
		if (RequestedKind != _WidgetHandler::MaterialParameterKind::None && RequestedKind != Kind)
		{
			return FUnrealMCPResult::Error(TEXT("TrackTypeMismatch"), FString::Printf(TEXT("Parameter '%s' is %s"), *Parameter.ToString(), _WidgetHandler::MaterialParameterKindName(Kind)));
		}
		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Remove Widget Material Parameter")));
			FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
			FUnrealMCPUtils::PrepareTransactional(Animation);
			FUnrealMCPUtils::PrepareTransactional(Section);
			bool bRemoved = false;
			if (Kind == _WidgetHandler::MaterialParameterKind::Scalar)
			{
				bRemoved = Section->RemoveScalarParameter(Parameter);
			}
			else if (Kind == _WidgetHandler::MaterialParameterKind::Bool)
			{
				bRemoved = Section->RemoveBoolParameter(Parameter);
			}
			else if (Kind == _WidgetHandler::MaterialParameterKind::Vector)
			{
				bRemoved = Section->RemoveVectorParameter(Parameter);
			}
			else if (Kind == _WidgetHandler::MaterialParameterKind::Color)
			{
				bRemoved = Section->RemoveColorParameter(Parameter);
			}
			bool bTrackRemoved = false;
			if (_WidgetHandler::CountMaterialParameters(Section) == 0)
			{
				_WidgetHandler::RemoveMaterialBindingIfEmpty(Animation, MovieScene, Binding->AnimationGuid, Track);
				bTrackRemoved = true;
			}
			Payload->SetStringField(TEXT("animation"), Animation->GetName());
			Payload->SetStringField(TEXT("widget"), Widget->GetName());
			Payload->SetStringField(TEXT("property"), _WidgetHandler::BrushPathString(Path));
			Payload->SetStringField(TEXT("parameter"), Parameter.ToString());
			Payload->SetStringField(TEXT("parameter_type"), _WidgetHandler::MaterialParameterKindName(Kind));
			Payload->SetBoolField(TEXT("removed"), bRemoved);
			Payload->SetBoolField(TEXT("track_removed"), bTrackRemoved);
		}
		return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	}

	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
	UMovieScene* MovieScene = Animation ? Animation->GetMovieScene() : nullptr;
	if (!Animation || !MovieScene)
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, AnimationName);
	}
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (bSlot && !Widget->Slot)
	{
		return FUnrealMCPResult::Error(TEXT("SlotNotFound"), FString::Printf(TEXT("Widget '%s' has no panel slot"), *WidgetName));
	}

	const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Animation, Widget, bSlot);
	UMovieScenePropertyTrack* Track = Binding ? _WidgetHandler::FindPropertyTrack(MovieScene, Binding->AnimationGuid, *PropertyName) : nullptr;
	if (!Track)
	{
		const TArray<FString> TrackNames = Binding
			? _WidgetHandler::TrackPropertyNames(MovieScene, Binding->AnimationGuid)
			: TArray<FString>();
		return _WidgetHandler::TrackNotFound(PropertyName, TrackNames);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Remove Widget Animation Track")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Animation);
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		const FGuid Guid = Binding->AnimationGuid;
		MovieScene->RemoveTrack(*Track);
		FUnrealMCPUtils::ReleaseToTransient(Track);

		bool bBindingRemoved = false;
		FMovieSceneBinding* SceneBinding = MovieScene->FindBinding(Guid);
		if (!SceneBinding || SceneBinding->GetTracks().Num() == 0)
		{
			MovieScene->RemovePossessable(Guid);
			Animation->AnimationBindings.RemoveAll([&Guid](const FWidgetAnimationBinding& Item)
			{
				return Item.AnimationGuid == Guid;
			});
			bBindingRemoved = true;
		}

		Payload->SetStringField(TEXT("animation"), Animation->GetName());
		Payload->SetStringField(TEXT("widget"), Widget->GetName());
		Payload->SetBoolField(TEXT("slot"), bSlot);
		Payload->SetStringField(TEXT("property"), PropertyName);
		Payload->SetBoolField(TEXT("removed"), true);
		Payload->SetBoolField(TEXT("binding_removed"), bBindingRemoved);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleDuplicateAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	if (!Animation || !Animation->GetMovieScene())
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}
	if (NewName.IsEmpty())
	{
		const FString BaseName = Animation->GetName();
		NewName = BaseName;
		for (int32 Index = 1; Index < 10000; ++Index)
		{
			if (_WidgetHandler::ValidateAnimationName(WidgetBlueprint, NewName, nullptr).bOk)
			{
				break;
			}
			NewName = FString::Printf(TEXT("%s_%d"), *BaseName, Index);
		}
	}
	const FUnrealMCPStatus NameError = _WidgetHandler::ValidateAnimationName(WidgetBlueprint, NewName, nullptr);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Duplicate Widget Animation")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		UWidgetAnimation* Copy = DuplicateObject<UWidgetAnimation>(Animation, WidgetBlueprint, *NewName);
		if (!Copy || !Copy->MovieScene)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to duplicate animation '%s'"), *Name));
		}
		Copy->ClearFlags(RF_Transient);
		Copy->SetFlags(RF_Transactional);
		Copy->MovieScene->Rename(*Copy->GetName(), nullptr, REN_DontCreateRedirectors | REN_ForceNoResetLoaders);
		Copy->SetDisplayLabel(Copy->GetName());
		WidgetBlueprint->Animations.Add(Copy);
		Payload = _WidgetHandler::AnimationToJson(Copy);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetAnimationRate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, Name);
	UMovieScene* MovieScene = Animation ? Animation->GetMovieScene() : nullptr;
	if (!Animation || !MovieScene)
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(WidgetBlueprint, Name);
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("fps")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fps is required"));
	}
	const double FpsNumber = FUnrealMCPUtils::GetNumberParam(Params, TEXT("fps"));
	if (!FMath::IsFinite(FpsNumber) || FpsNumber < 1.0 || FpsNumber > 240.0 || !FMath::IsNearlyEqual(FpsNumber, FMath::RoundToDouble(FpsNumber)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fps must be an integer from 1 to 240"));
	}
	const int32 Fps = FMath::RoundToInt(FpsNumber);
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Animation Rate")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Animation);
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		MovieScene->SetDisplayRate(FFrameRate(Fps, 1));
		Payload = _WidgetHandler::AnimationToJson(Animation);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

namespace _WidgetHandler
{
	UK2Node_WidgetAnimationEvent* CreateAnimationEventNode(
		UWidgetBlueprint* WidgetBlueprint,
		UWidgetAnimation* Animation,
		EWidgetAnimationEvent Action,
		FName UserTag,
		UEdGraph* Graph,
		int32 X,
		int32 Y,
		FString& OutError)
	{
		if (!WidgetBlueprint || !Animation || !Animation->GetMovieScene() || !Graph)
		{
			OutError = TEXT("Animation event node requires a blueprint, animation, and graph");
			return nullptr;
		}
		UK2Node_WidgetAnimationEvent* Event = NewObject<UK2Node_WidgetAnimationEvent>(Graph);
		Event->SourceWidgetBlueprint = WidgetBlueprint;
		Event->AnimationPropertyName = Animation->GetMovieScene()->GetFName();
		Event->Action = Action;
		Event->UserTag = UserTag;
		Event->bInternalEvent = true;
		Event->NodePosX = X;
		Event->NodePosY = Y;
		Event->SetFlags(RF_Transactional);
		Graph->AddNode(Event, true, false);
		Event->CreateNewGuid();
		Event->PostPlacedNewNode();
		Event->CustomFunctionName = *FString::Printf(
			TEXT("WidgetAnimationEvt_%s_%s"),
			*Event->AnimationPropertyName.ToString(),
			*Event->GetName());
		Event->AllocateDefaultPins();
		return Event;
	}

	bool CollectAnimationEvents(
		UWidgetBlueprint* WidgetBlueprint,
		const UWidgetAnimation* Animation,
		TArray<TPair<EWidgetAnimationEvent, FName>>& OutEvents)
	{
		OutEvents.Reset();
		if (!WidgetBlueprint || !Animation || !Animation->GetMovieScene())
		{
			return false;
		}
		const FName AnimationPropertyName = Animation->GetMovieScene()->GetFName();
		TArray<UK2Node_WidgetAnimationEvent*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_WidgetAnimationEvent>(
			WidgetBlueprint, Nodes);
		for (UK2Node_WidgetAnimationEvent* Node : Nodes)
		{
			if (Node && Node->AnimationPropertyName == AnimationPropertyName)
			{
				OutEvents.Add(TPair<EWidgetAnimationEvent, FName>(
					Node->Action, Node->UserTag));
			}
		}
		return true;
	}

	int32 CopyAnimationEvents(
		UWidgetBlueprint* TargetBlueprint,
		UWidgetAnimation* Animation,
		const TArray<TPair<EWidgetAnimationEvent, FName>>& Events,
		int32& OutSkipped)
	{
		OutSkipped = 0;
		if (!TargetBlueprint || !Animation)
		{
			OutSkipped = Events.Num();
			return 0;
		}
		UEdGraph* Graph = TargetBlueprint->UbergraphPages.Num() > 0
			? TargetBlueprint->UbergraphPages[0]
			: nullptr;
		if (!Graph)
		{
			OutSkipped = Events.Num();
			return 0;
		}
		TArray<TPair<EWidgetAnimationEvent, FName>> Existing;
		CollectAnimationEvents(TargetBlueprint, Animation, Existing);
		auto HasEvent = [&Existing](EWidgetAnimationEvent Action, FName Tag)
		{
			for (const TPair<EWidgetAnimationEvent, FName>& Row : Existing)
			{
				if (Row.Key == Action && Row.Value == Tag)
				{
					return true;
				}
			}
			return false;
		};
		int32 Copied = 0;
		for (const TPair<EWidgetAnimationEvent, FName>& Spec : Events)
		{
			if (HasEvent(Spec.Key, Spec.Value))
			{
				++OutSkipped;
				continue;
			}
			FString Error;
			if (!CreateAnimationEventNode(
					TargetBlueprint, Animation, Spec.Key, Spec.Value, Graph, 0, 0, Error))
			{
				++OutSkipped;
				continue;
			}
			Existing.Add(Spec);
			++Copied;
		}
		return Copied;
	}

	UWidgetAnimation* DuplicateWidgetAnimation(
		UWidgetBlueprint* TargetBlueprint,
		UWidgetAnimation* Source,
		const FString& NewName,
		const TMap<FName, FName>& Remap,
		FUnrealMCPResult& OutError)
	{
		if (!TargetBlueprint || !Source)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("Animation duplication requires a source"));
			return nullptr;
		}
		UWidgetAnimation* Copy = DuplicateObject<UWidgetAnimation>(
			Source, TargetBlueprint, *NewName);
		if (!Copy || !Copy->MovieScene)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("CreateFailed"),
				FString::Printf(TEXT("Failed to copy animation '%s'"), *Source->GetName()));
			return nullptr;
		}
		Copy->ClearFlags(RF_Transient);
		Copy->SetFlags(RF_Transactional);
		Copy->MovieScene->Rename(
			*Copy->GetName(),
			nullptr,
			REN_DontCreateRedirectors | REN_ForceNoResetLoaders);
		Copy->SetDisplayLabel(Copy->GetName());
		TargetBlueprint->Animations.Add(Copy);
		if (Remap.Num() > 0)
		{
			FUnrealMCPUtils::PrepareTransactional(Copy);
			FUnrealMCPUtils::PrepareTransactional(Copy->MovieScene);
			for (FWidgetAnimationBinding& Binding : Copy->AnimationBindings)
			{
				const FName* MappedName = Remap.Find(Binding.WidgetName);
				if (!MappedName)
				{
					continue;
				}
				Binding.WidgetName = *MappedName;
				UWidget* TargetWidget =
					TargetBlueprint->WidgetTree->FindWidget(*MappedName);
				const bool bSlot = !Binding.SlotWidgetName.IsNone();
				if (bSlot && (!TargetWidget || !TargetWidget->Slot))
				{
					Copy->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
					OutError = FUnrealMCPResult::Error(
						TEXT("SlotNotFound"),
						FString::Printf(
							TEXT("Widget '%s' has no panel slot"),
							*MappedName->ToString()));
					return nullptr;
				}
				if (bSlot)
				{
					Binding.SlotWidgetName = TargetWidget->Slot->GetFName();
					Binding.bIsRootWidget = false;
				}
				else
				{
					Binding.bIsRootWidget =
						TargetBlueprint->WidgetTree->RootWidget == TargetWidget;
				}
				if (FMovieScenePossessable* Possessable =
						Copy->MovieScene->FindPossessable(Binding.AnimationGuid))
				{
					Possessable->SetName(
						bSlot ? TargetWidget->Slot->GetName() : MappedName->ToString());
				}
			}
		}
		return Copy;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCopyAnimation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* SourceBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!SourceBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString TargetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
	UObject* TargetAsset = FUnrealMCPUtils::LoadAsset(TargetPath, Error);
	if (!TargetAsset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UWidgetBlueprint* TargetBlueprint = Cast<UWidgetBlueprint>(TargetAsset);
	if (!TargetBlueprint)
	{
		if (UClass* TargetClass = Cast<UClass>(TargetAsset))
		{
			TargetBlueprint = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(TargetClass));
		}
	}
	if (!TargetBlueprint)
	{
		return FUnrealMCPResult::Error(TEXT("NotWidgetBlueprint"), FString::Printf(TEXT("Asset is not a Widget Blueprint: %s"), *TargetPath));
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(SourceBlueprint, Name);
	if (!Animation || !Animation->GetMovieScene())
	{
		return FUnrealMCPUtils::WidgetAnimationNotFoundError(SourceBlueprint, Name);
	}
	if (NewName.IsEmpty())
	{
		const FString BaseName = Animation->GetName();
		NewName = BaseName;
		for (int32 Index = 1; Index < 10000; ++Index)
		{
			if (_WidgetHandler::ValidateAnimationName(TargetBlueprint, NewName, nullptr).bOk)
			{
				break;
			}
			NewName = FString::Printf(TEXT("%s_%d"), *BaseName, Index);
		}
	}
	const FUnrealMCPStatus NameError = _WidgetHandler::ValidateAnimationName(TargetBlueprint, NewName, nullptr);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}
	TMap<FName, FName> Remap;
	if (Params.IsValid() && Params->HasField(TEXT("remap")))
	{
		const TSharedPtr<FJsonObject>* RemapObject = nullptr;
		if (!Params->TryGetObjectField(TEXT("remap"), RemapObject) || !RemapObject || !RemapObject->IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("remap must be an object of widget names"));
		}
		if (!TargetBlueprint->WidgetTree)
		{
			return FUnrealMCPResult::Error(TEXT("WidgetTreeMissing"), TEXT("Target Widget Blueprint has no WidgetTree"));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*RemapObject)->Values)
		{
			FString MappedName;
			if (Pair.Key.IsEmpty() || !Pair.Value.IsValid() || !Pair.Value->TryGetString(MappedName) || MappedName.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("remap values must be widget names"));
			}
			if (!TargetBlueprint->WidgetTree->FindWidget(*MappedName))
			{
				return FUnrealMCPResult::Error(
					TEXT("WidgetNotFound"),
					FString::Printf(TEXT("Widget '%s' was not found"), *MappedName),
					FUnrealMCPUtils::NotFoundDetails(
						TEXT("widget"),
						MappedName,
						FUnrealMCPUtils::SuggestNameMatches(
							FUnrealMCPUtils::WidgetTreeNames(TargetBlueprint),
							MappedName,
							5)));
			}
			Remap.Add(*Pair.Key, *MappedName);
		}
	}
	bool bCopyEvents = false;
	FUnrealMCPResult CopyEventsError;
	if (!FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("copy_events"), false, bCopyEvents, CopyEventsError))
	{
		return CopyEventsError;
	}
	if (!FUnrealMCPUtils::CheckoutPackage(TargetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Copy Widget Animation")));
		FUnrealMCPUtils::PrepareTransactional(TargetBlueprint);
		FUnrealMCPResult CopyError;
		UWidgetAnimation* Copy = _WidgetHandler::DuplicateWidgetAnimation(
			TargetBlueprint, Animation, NewName, Remap, CopyError);
		if (!Copy)
		{
			Transaction.Cancel();
			return CopyError;
		}
		TArray<TPair<EWidgetAnimationEvent, FName>> SourceEvents;
		int32 EventNodes = 0;
		int32 EventsSkipped = 0;
		if (bCopyEvents)
		{
			_WidgetHandler::CollectAnimationEvents(SourceBlueprint, Animation, SourceEvents);
			EventNodes = _WidgetHandler::CopyAnimationEvents(
				TargetBlueprint, Copy, SourceEvents, EventsSkipped);
		}
		Payload = _WidgetHandler::AnimationToJson(Copy);
		Payload->SetStringField(TEXT("source"), SourceBlueprint->GetPathName());
		Payload->SetStringField(TEXT("target"), TargetBlueprint->GetPathName());
		Payload->SetNumberField(TEXT("remapped"), Remap.Num());
		Payload->SetNumberField(TEXT("event_nodes"), EventNodes);
		Payload->SetNumberField(TEXT("events_skipped"), EventsSkipped);
		TArray<TPair<EWidgetAnimationEvent, FName>> CopyEvents;
		_WidgetHandler::CollectAnimationEvents(TargetBlueprint, Copy, CopyEvents);
		TArray<TSharedPtr<FJsonValue>> EventRows;
		for (const TPair<EWidgetAnimationEvent, FName>& Event : CopyEvents)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(
				TEXT("action"),
				Event.Key == EWidgetAnimationEvent::Finished
					? TEXT("finished")
					: TEXT("started"));
			Row->SetStringField(
				TEXT("tag"),
				Event.Value.IsNone() ? FString() : Event.Value.ToString());
			EventRows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(TEXT("events"), EventRows);
	}
	return FinishWidgetWrite(TargetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetInfinity(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString PreName = FUnrealMCPUtils::GetStringParam(Params, TEXT("pre")).ToLower();
	const FString PostName = FUnrealMCPUtils::GetStringParam(Params, TEXT("post")).ToLower();
	ERichCurveExtrapolation Pre = RCCE_Constant;
	ERichCurveExtrapolation Post = RCCE_Constant;
	if (!_WidgetHandler::ParseInfinity(PreName, Pre) || !_WidgetHandler::ParseInfinity(PostName, Post))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("pre and post must be constant, linear, cycle, cycle_with_offset, oscillate, or none"));
	}

	TArray<FMovieSceneFloatChannel*> Channels;
	FString AnimationName;
	FString WidgetName;
	FString PropertyName;
	FString ParameterName;
	if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter")).IsEmpty())
	{
		if (FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter_type")).Equals(TEXT("bool"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), TEXT("bool material parameters have no curve extrapolation"));
		}
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UMaterialInterface* Material = nullptr;
		TArray<FName> Path;
		FName Parameter = NAME_None;
		_WidgetHandler::MaterialParameterKind Kind = _WidgetHandler::MaterialParameterKind::None;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveMaterialRequest(WidgetBlueprint, Params, true, Animation, MovieScene, Widget, Path, Material, Parameter, Kind);
		if (!Resolved.bOk)
		{
			return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
		}
		if (Kind == _WidgetHandler::MaterialParameterKind::Bool)
		{
			return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), TEXT("bool material parameters have no curve extrapolation"));
		}
		const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Animation, Widget, false);
		UMovieSceneWidgetMaterialTrack* Track = Binding ? _WidgetHandler::FindMaterialTrack(MovieScene, Binding->AnimationGuid, Path) : nullptr;
		UMovieSceneParameterSection* Section = _WidgetHandler::MaterialSection(Track, MovieScene, false);
		const _WidgetHandler::MaterialParameterKind Existing = _WidgetHandler::FindMaterialParameterKind(Section, Parameter);
		if (!Section || Existing == _WidgetHandler::MaterialParameterKind::None)
		{
			return _WidgetHandler::ParameterNotFound(Parameter.ToString(), Section);
		}
		if (Existing != Kind)
		{
			return FUnrealMCPResult::Error(TEXT("TrackTypeMismatch"), FString::Printf(TEXT("Parameter '%s' is %s"), *Parameter.ToString(), _WidgetHandler::MaterialParameterKindName(Existing)));
		}
		_WidgetHandler::CollectMaterialFloatChannels(Section, Parameter, Existing, Channels);
		AnimationName = Animation->GetName();
		WidgetName = Widget->GetName();
		PropertyName = _WidgetHandler::BrushPathString(Path);
		ParameterName = Parameter.ToString();
	}
	else
	{
		_WidgetHandler::ResolvedTarget Target;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveTarget(WidgetBlueprint, Params, Target);
		if (!Resolved.bOk)
		{
			return FUnrealMCPResult::Error(Resolved.Code, Resolved.Message);
		}
		if (!_WidgetHandler::KindHasInfinity(Target.Type.Kind))
		{
			return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), FString::Printf(TEXT("Track '%s' has no curve extrapolation"), *Target.Property->GetName()));
		}
		const FWidgetAnimationBinding* Binding = _WidgetHandler::FindAnimationBinding(Target.Animation, Target.Widget, Target.bSlot);
		UMovieScenePropertyTrack* Track = Binding ? _WidgetHandler::FindPropertyTrack(Target.MovieScene, Binding->AnimationGuid, Target.Property->GetFName()) : nullptr;
		if (!Track || Track->GetAllSections().Num() == 0)
		{
			const TArray<FString> TrackNames = Binding
				? _WidgetHandler::TrackPropertyNames(Target.MovieScene, Binding->AnimationGuid)
				: TArray<FString>();
			return _WidgetHandler::TrackNotFound(Target.Property->GetName(), TrackNames);
		}
		_WidgetHandler::CollectSectionFloatChannels(Track->GetAllSections()[0], Channels);
		AnimationName = Target.Animation->GetName();
		WidgetName = Target.Widget->GetName();
		PropertyName = Target.Property->GetName();
	}
	if (Channels.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedTrack"), TEXT("track has no float channels"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Animation Infinity")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		for (FMovieSceneFloatChannel* Channel : Channels)
		{
			Channel->PreInfinityExtrap = Pre;
			Channel->PostInfinityExtrap = Post;
		}
		Payload->SetStringField(TEXT("animation"), AnimationName);
		Payload->SetStringField(TEXT("widget"), WidgetName);
		Payload->SetStringField(TEXT("property"), PropertyName);
		if (!ParameterName.IsEmpty())
		{
			Payload->SetStringField(TEXT("parameter"), ParameterName);
		}
		Payload->SetStringField(TEXT("pre"), _WidgetHandler::InfinityName(Pre));
		Payload->SetStringField(TEXT("post"), _WidgetHandler::InfinityName(Post));
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::ApplyAnimationPreview(
	UWidgetBlueprint* WidgetBlueprint,
	UUserWidget* UserWidget,
	const TSharedPtr<FJsonObject>& Params,
	TSharedPtr<FJsonObject>& OutPayload) const
{
	OutPayload = MakeShared<FJsonObject>();
	const bool bHasAnimation = Params.IsValid() && Params->HasField(TEXT("animation"));
	const bool bHasTime = Params.IsValid() && Params->HasField(TEXT("time"));
	if (!bHasAnimation)
	{
		if (bHasTime)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("time requires animation"));
		}
		return FUnrealMCPResult::Ok(OutPayload);
	}
	const FString AnimationName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	if (AnimationName.IsEmpty())
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("animation must not be empty"));
	}
	UWidgetAnimation* Animation =
		FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
	if (!Animation)
	{
		return FUnrealMCPResult::Error(
			TEXT("AnimationNotFound"),
			FUnrealMCPUtils::WidgetAnimationNotFoundMessage(WidgetBlueprint, AnimationName));
	}
	const double StartTime = Animation->GetStartTime();
	const double EndTime = Animation->GetEndTime();
	double Time = StartTime;
	if (bHasTime)
	{
		if (!Params->TryGetNumberField(TEXT("time"), Time)
			|| !FMath::IsFinite(Time) || Time < StartTime || Time > EndTime)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("time"));
			Details->SetNumberField(TEXT("min"), StartTime);
			Details->SetNumberField(TEXT("max"), EndTime);
			Details->SetNumberField(TEXT("got"), Time);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("time must be a finite number inside the animation range"),
				Details);
		}
	}
	UUMGSequencePlayer* Player = UserWidget->PlayAnimation(
		Animation,
		static_cast<float>(Time),
		1,
		EUMGSequencePlayMode::Forward,
		1.0f);
	if (!Player)
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureFailed"), TEXT("Failed to start the animation preview"));
	}
	UserWidget->SetAnimationCurrentTime(Animation, static_cast<float>(Time));
	Player->Tick(0.0f);
	if (UUMGSequenceTickManager* Manager = UUMGSequenceTickManager::Get(UserWidget))
	{
		Manager->ForceFlush();
	}
	OutPayload->SetStringField(TEXT("animation"), Animation->GetName());
	OutPayload->SetNumberField(TEXT("animation_time"), Time);
	OutPayload->SetNumberField(TEXT("animation_duration"), EndTime - StartTime);
	OutPayload->SetBoolField(TEXT("animation_applied"), true);
	return FUnrealMCPResult::Ok(OutPayload);
}
