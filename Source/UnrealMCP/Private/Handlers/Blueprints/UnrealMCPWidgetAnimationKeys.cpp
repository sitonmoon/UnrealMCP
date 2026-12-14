// Tangent and frame helpers split out of UnrealMCPWidgetAnimation.cpp.
#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"

namespace _WidgetHandler
{
	bool FindChannelValue(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, float& OutValue){
		const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel.GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == Frame)
			{
				OutValue = Values[Index].Value;
				return true;
			}
		}
		return false;
	}

	bool TangentAt(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, float& OutArrive, float& OutLeave){
		const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel.GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
		for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
		{
			if (Times[Index] == Frame)
			{
				OutArrive = Values[Index].Tangent.ArriveTangent;
				OutLeave = Values[Index].Tangent.LeaveTangent;
				return true;
			}
		}
		return false;
	}

	void PutNumberTangents(TSharedPtr<FJsonObject> Key, const FMovieSceneFloatChannel& Channel, FFrameNumber Frame){
		float Arrive = 0.0f;
		float Leave = 0.0f;
		if (!TangentAt(Channel, Frame, Arrive, Leave))
		{
			return;
		}
		Key->SetNumberField(TEXT("arrive"), Arrive);
		Key->SetNumberField(TEXT("leave"), Leave);
	}

	void PutFieldTangents(TSharedPtr<FJsonObject> Arrive, TSharedPtr<FJsonObject> Leave, const TCHAR* Field, const FMovieSceneFloatChannel& Channel, FFrameNumber Frame){
		float ArriveValue = 0.0f;
		float LeaveValue = 0.0f;
		if (!TangentAt(Channel, Frame, ArriveValue, LeaveValue))
		{
			return;
		}
		Arrive->SetNumberField(Field, ArriveValue);
		Leave->SetNumberField(Field, LeaveValue);
	}

	FUnrealMCPStatus ReadTangentNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, bool& bPresent, float& OutValue){
		bPresent = Object.IsValid() && Object->HasField(Field);
		OutValue = 0.0f;
		if (!bPresent)
		{
			return FUnrealMCPStatus::Ok();
		}
		double Number = 0.0;
		if (!Object->TryGetNumberField(Field, Number) || !FMath::IsFinite(Number))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s must be a finite number"), Field));
		}
		OutValue = static_cast<float>(Number);
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus ApplyUserTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, TFunctionRef<FUnrealMCPStatus(const TSharedPtr<FJsonObject>&, bool&, float&, bool&, float&)> Read){
		TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
		TArrayView<FMovieSceneFloatValue> Values = Data.GetValues();
		for (int32 Index = 0; Index < Keys.Num() && Index < Values.Num(); ++Index)
		{
			bool bArrive = false;
			bool bLeave = false;
			float Arrive = 0.0f;
			float Leave = 0.0f;
			const FUnrealMCPStatus ReadError = Read(Keys[Index].Object, bArrive, Arrive, bLeave, Leave);
			if (!ReadError.bOk)
			{
				return ReadError;
			}
			if (!bArrive && !bLeave)
			{
				continue;
			}
			Values[Index].TangentMode = RCTM_User;
			Values[Index].Tangent.ArriveTangent = bArrive ? Arrive : 0.0f;
			Values[Index].Tangent.LeaveTangent = bLeave ? Leave : 0.0f;
		}
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus ApplyScalarTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys){
		return ApplyUserTangents(Channel, Keys, [](const TSharedPtr<FJsonObject>& Key, bool& bArrive, float& Arrive, bool& bLeave, float& Leave)
		{
			const FUnrealMCPStatus ArriveError = ReadTangentNumber(Key, TEXT("arrive"), bArrive, Arrive);
			if (!ArriveError.bOk)
			{
				return ArriveError;
			}
			return ReadTangentNumber(Key, TEXT("leave"), bLeave, Leave);
		});
	}

	bool KeysHaveTangents(const TArray<FUnrealMCPTimedKey>& Keys){
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			if (Key.Object.IsValid() && (Key.Object->HasField(TEXT("arrive")) || Key.Object->HasField(TEXT("leave"))))
			{
				return true;
			}
		}
		return false;
	}

	FUnrealMCPStatus ApplyComponentTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* Component){
		return ApplyUserTangents(Channel, Keys, [Component](const TSharedPtr<FJsonObject>& Key, bool& bArrive, float& Arrive, bool& bLeave, float& Leave)
		{
			const TSharedPtr<FJsonObject>* ArriveObject = nullptr;
			const TSharedPtr<FJsonObject>* LeaveObject = nullptr;
			if (Key->HasField(TEXT("arrive")) && !Key->TryGetObjectField(TEXT("arrive"), ArriveObject))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("arrive must be an object"));
			}
			if (Key->HasField(TEXT("leave")) && !Key->TryGetObjectField(TEXT("leave"), LeaveObject))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("leave must be an object"));
			}
			const FUnrealMCPStatus ArriveError = ReadTangentNumber(ArriveObject && ArriveObject->IsValid() ? *ArriveObject : nullptr, Component, bArrive, Arrive);
			if (!ArriveError.bOk)
			{
				return ArriveError;
			}
			return ReadTangentNumber(LeaveObject && LeaveObject->IsValid() ? *LeaveObject : nullptr, Component, bLeave, Leave);
		});
	}

	FUnrealMCPStatus ApplyNestedTangents(FMovieSceneFloatChannel& Channel, const TArray<FUnrealMCPTimedKey>& Keys, const TCHAR* Group, const TCHAR* Component){
		return ApplyUserTangents(Channel, Keys, [Group, Component](const TSharedPtr<FJsonObject>& Key, bool& bArrive, float& Arrive, bool& bLeave, float& Leave)
		{
			auto ReadGroup = [Group, Component](const TSharedPtr<FJsonObject>& Side, bool& bPresent, float& OutValue) -> FUnrealMCPStatus
			{
				bPresent = false;
				OutValue = 0.0f;
				if (!Side.IsValid() || !Side->HasField(Group))
				{
					return FUnrealMCPStatus::Ok();
				}
				if (Component == nullptr)
				{
					return ReadTangentNumber(Side, Group, bPresent, OutValue);
				}
				const TSharedPtr<FJsonObject>* GroupObject = nullptr;
				if (!Side->TryGetObjectField(Group, GroupObject) || !GroupObject || !GroupObject->IsValid())
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("%s must be an object"), Group));
				}
				return ReadTangentNumber(*GroupObject, Component, bPresent, OutValue);
			};
			const TSharedPtr<FJsonObject>* ArriveObject = nullptr;
			const TSharedPtr<FJsonObject>* LeaveObject = nullptr;
			if (Key->HasField(TEXT("arrive")) && !Key->TryGetObjectField(TEXT("arrive"), ArriveObject))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("arrive must be an object"));
			}
			if (Key->HasField(TEXT("leave")) && !Key->TryGetObjectField(TEXT("leave"), LeaveObject))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("leave must be an object"));
			}
			const FUnrealMCPStatus ArriveError = ReadGroup(ArriveObject && ArriveObject->IsValid() ? *ArriveObject : nullptr, bArrive, Arrive);
			if (!ArriveError.bOk)
			{
				return ArriveError;
			}
			return ReadGroup(LeaveObject && LeaveObject->IsValid() ? *LeaveObject : nullptr, bLeave, Leave);
		});
	}

	void AppendFrames(const FMovieSceneFloatChannel& Channel, TArray<FFrameNumber>& Frames){
		for (FFrameNumber Frame : Channel.GetData().GetTimes())
		{
			Frames.AddUnique(Frame);
		}
	}

	void SetVectorField(const TSharedPtr<FJsonObject>& Key, const TCHAR* Field, float X, float Y){
		TSharedPtr<FJsonObject> Vector = MakeShared<FJsonObject>();
		Vector->SetNumberField(TEXT("x"), X);
		Vector->SetNumberField(TEXT("y"), Y);
		Key->SetObjectField(Field, Vector);
	}

	bool KeyTime(const TSharedPtr<FJsonValue>& Value, double& OutTime)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !(*Object).IsValid())
		{
			return false;
		}
		return (*Object)->TryGetNumberField(TEXT("time"), OutTime) && FMath::IsFinite(OutTime);
	}

	EUnrealMCPKeyInterp InterpFromFloatChannel(const FMovieSceneFloatChannel& Channel)
	{
		const auto Values = Channel.GetData().GetValues();
		if (Values.Num() == 0)
		{
			return EUnrealMCPKeyInterp::Cubic;
		}
		switch (Values[0].InterpMode)
		{
		case RCIM_Linear:
			return EUnrealMCPKeyInterp::Linear;
		case RCIM_Constant:
			return EUnrealMCPKeyInterp::Constant;
		default:
			return EUnrealMCPKeyInterp::Cubic;
		}
	}

	EUnrealMCPKeyInterp InferSectionInterp(UMovieSceneSection* Section, TrackKind Kind)
	{
		if (!Section || !KindHasInfinity(Kind))
		{
			return EUnrealMCPKeyInterp::Cubic;
		}
		TArray<FMovieSceneFloatChannel*> Channels;
		CollectSectionFloatChannels(Section, Channels);
		for (FMovieSceneFloatChannel* Channel : Channels)
		{
			if (Channel && Channel->GetData().GetValues().Num() > 0)
			{
				return InterpFromFloatChannel(*Channel);
			}
		}
		return EUnrealMCPKeyInterp::Cubic;
	}

	EUnrealMCPKeyInterp InferMaterialInterp(
		UMovieSceneParameterSection* Section,
		FName Name,
		MaterialParameterKind Kind)
	{
		if (!Section || (Kind != MaterialParameterKind::Scalar
			&& Kind != MaterialParameterKind::Vector && Kind != MaterialParameterKind::Color))
		{
			return EUnrealMCPKeyInterp::Cubic;
		}
		TArray<FMovieSceneFloatChannel*> Channels;
		CollectMaterialFloatChannels(Section, Name, Kind, Channels);
		for (FMovieSceneFloatChannel* Channel : Channels)
		{
			if (Channel && Channel->GetData().GetValues().Num() > 0)
			{
				return InterpFromFloatChannel(*Channel);
			}
		}
		return EUnrealMCPKeyInterp::Cubic;
	}

	void StripKeyTangents(TArray<TSharedPtr<FJsonValue>>& Keys)
	{
		for (const TSharedPtr<FJsonValue>& Value : Keys)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Object) && Object && (*Object).IsValid())
			{
				(*Object)->RemoveField(TEXT("arrive"));
				(*Object)->RemoveField(TEXT("leave"));
			}
		}
	}

	FUnrealMCPStatus MergeKeyAtTime(
		const UMovieScene* MovieScene,
		TArray<TSharedPtr<FJsonValue>>& Keys,
		bool bRemove,
		const TSharedPtr<FJsonObject>& KeyObject,
		double Time,
		double Tolerance,
		FString& OutAction,
		double& OutReplacedTime,
		double& OutNearestTime)
	{
		const FFrameNumber NewFrame = FUnrealMCPUtils::SecondsToFrame(MovieScene, Time);
		const int32 ToleranceFrames = Tolerance <= 0.0
			? 0
			: FMath::Max(1, (Tolerance * MovieScene->GetTickResolution()).RoundToFrame().Value);
		int32 MatchIndex = INDEX_NONE;
		double NearestDistance = TNumericLimits<double>::Max();
		for (int32 Index = 0; Index < Keys.Num(); ++Index)
		{
			double ExistingTime = 0.0;
			if (!KeyTime(Keys[Index], ExistingTime))
			{
				return FUnrealMCPStatus::Fail(
					TEXT("InvalidRequest"), TEXT("an existing key has no finite time"));
			}
			const double Distance = FMath::Abs(ExistingTime - Time);
			if (Distance < NearestDistance)
			{
				NearestDistance = Distance;
				OutNearestTime = ExistingTime;
			}
			const FFrameNumber ExistingFrame =
				FUnrealMCPUtils::SecondsToFrame(MovieScene, ExistingTime);
			if (FMath::Abs((ExistingFrame - NewFrame).Value) <= ToleranceFrames)
			{
				MatchIndex = Index;
				OutReplacedTime = ExistingTime;
				break;
			}
		}
		if (bRemove)
		{
			if (MatchIndex == INDEX_NONE)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("time"), Time);
				Details->SetNumberField(TEXT("tolerance"), Tolerance);
				Details->SetNumberField(TEXT("nearest_time"), OutNearestTime);
				Details->SetNumberField(TEXT("keys_total"), Keys.Num());
				return FUnrealMCPStatus::Fail(
					TEXT("KeyNotFound"),
					FString::Printf(TEXT("No key was found at %.4f seconds"), Time),
					Details);
			}
			Keys.RemoveAt(MatchIndex);
			OutAction = TEXT("removed");
			return FUnrealMCPStatus::Ok();
		}
		if (MatchIndex != INDEX_NONE)
		{
			TSharedPtr<FJsonObject> Replacement = MakeShared<FJsonObject>();
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : KeyObject->Values)
			{
				Replacement->SetField(Pair.Key, Pair.Value);
			}
			Replacement->SetNumberField(TEXT("time"), OutReplacedTime);
			Keys[MatchIndex] = MakeShared<FJsonValueObject>(Replacement);
			OutAction = TEXT("replaced");
		}
		else
		{
			const TSharedPtr<FJsonValue> NewValue = MakeShared<FJsonValueObject>(KeyObject);
			Keys.Add(NewValue);
			OutAction = TEXT("inserted");
		}
		return FUnrealMCPStatus::Ok();
	}

}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetKey(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	auto StatusError = [](const FUnrealMCPStatus& Status)
	{
		return FUnrealMCPResult::Error(Status.Code, Status.Message, Status.Details);
	};
	const FString Mode =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("upsert")).ToLower();
	const bool bRemove = Mode == TEXT("remove");
	if (Mode != TEXT("upsert") && !bRemove)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode must be upsert or remove"));
	}
	double Tolerance = 0.0;
	FUnrealMCPResult ToleranceError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("tolerance"), 0.0, 0.0, 0.5, Tolerance, ToleranceError))
	{
		return ToleranceError;
	}
	bool bHasTime = false;
	double Time = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("time"), bHasTime, Time, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bHasTime && (!FMath::IsFinite(Time) || Time < 0.0))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("time"));
		Details->SetNumberField(TEXT("min"), 0.0);
		Details->SetNumberField(TEXT("got"), Time);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("time must be a finite number >= 0"), Details);
	}

	TSharedPtr<FJsonObject> KeyObject;
	if (!bRemove)
	{
		const TSharedPtr<FJsonObject>* KeyField = nullptr;
		if (!Params.IsValid() || !Params->TryGetObjectField(TEXT("key"), KeyField)
			|| !KeyField || !(*KeyField).IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key must be an object"));
		}
		KeyObject = *KeyField;
		double KeyTime = 0.0;
		if (!KeyObject->TryGetNumberField(TEXT("time"), KeyTime)
			|| !FMath::IsFinite(KeyTime) || KeyTime < 0.0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("key.time"));
			Details->SetNumberField(TEXT("min"), 0.0);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("key.time must be a finite number >= 0"), Details);
		}
		if (bHasTime && !FMath::IsNearlyEqual(Time, KeyTime, 1e-4))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("time must match key.time when both are provided"));
		}
		Time = KeyTime;
	}
	else if (!bHasTime)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("time is required when mode=remove"));
	}

	EUnrealMCPKeyInterp Interp = EUnrealMCPKeyInterp::Cubic;
	bool bInterpSpecified = false;
	const FUnrealMCPStatus InterpError =
		FUnrealMCPUtils::ParseInterp(Params, Interp, &bInterpSpecified);
	if (!InterpError.bOk)
	{
		return StatusError(InterpError);
	}

	if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter")).IsEmpty())
	{
		UWidgetAnimation* Animation = nullptr;
		UMovieScene* MovieScene = nullptr;
		UWidget* Widget = nullptr;
		UMaterialInterface* Material = nullptr;
		TArray<FName> Path;
		FName Parameter = NAME_None;
		_WidgetHandler::MaterialParameterKind Kind = _WidgetHandler::MaterialParameterKind::None;
		const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveMaterialRequest(
			WidgetBlueprint,
			Params,
			true,
			Animation,
			MovieScene,
			Widget,
			Path,
			Material,
			Parameter,
			Kind);
		if (!Resolved.bOk)
		{
			return StatusError(Resolved);
		}
		if (Kind == _WidgetHandler::MaterialParameterKind::Bool)
		{
			return FUnrealMCPResult::Error(
				TEXT("UnsupportedTrack"), TEXT("4.27 does not play bool material parameters"));
		}

		const FWidgetAnimationBinding* Binding =
			_WidgetHandler::FindAnimationBinding(Animation, Widget, false);
		UMovieSceneWidgetMaterialTrack* Track = Binding
			? _WidgetHandler::FindMaterialTrack(MovieScene, Binding->AnimationGuid, Path)
			: nullptr;
		UMovieSceneParameterSection* Section =
			Track ? _WidgetHandler::MaterialSection(Track, MovieScene, false) : nullptr;
		if (bRemove && !Section)
		{
			return _WidgetHandler::TrackNotFound(Parameter.ToString(), TArray<FString>());
		}
		TArray<TSharedPtr<FJsonValue>> Keys;
		if (Section)
		{
			const _WidgetHandler::MaterialParameterKind ExistingKind =
				_WidgetHandler::FindMaterialParameterKind(Section, Parameter);
			if (ExistingKind == _WidgetHandler::MaterialParameterKind::None)
			{
				return _WidgetHandler::ParameterNotFound(Parameter.ToString(), Section);
			}
			if (ExistingKind != Kind)
			{
				return FUnrealMCPResult::Error(
					TEXT("TrackTypeMismatch"),
					FString::Printf(
						TEXT("Parameter '%s' is %s and cannot store %s keys"),
						*Parameter.ToString(),
						_WidgetHandler::MaterialParameterKindName(ExistingKind),
						_WidgetHandler::MaterialParameterKindName(Kind)));
			}
			Keys = _WidgetHandler::MaterialKeysToJson(MovieScene, Section, Parameter, Kind);
		}

		FString Action;
		double ReplacedTime = 0.0;
		double NearestTime = 0.0;
		const FUnrealMCPStatus Merged = _WidgetHandler::MergeKeyAtTime(
			MovieScene,
			Keys,
			bRemove,
			KeyObject,
			Time,
			Tolerance,
			Action,
			ReplacedTime,
			NearestTime);
		if (!Merged.bOk)
		{
			return StatusError(Merged);
		}
		if (!bInterpSpecified)
		{
			Interp = Section
				? _WidgetHandler::InferMaterialInterp(Section, Parameter, Kind)
				: EUnrealMCPKeyInterp::Cubic;
		}
		if (Interp != EUnrealMCPKeyInterp::Cubic)
		{
			_WidgetHandler::StripKeyTangents(Keys);
		}
		TSharedPtr<FJsonObject> KeyParams = MakeShared<FJsonObject>();
		KeyParams->SetArrayField(TEXT("keys"), Keys);
		TArray<FUnrealMCPTimedKey> ParsedKeys;
		const FUnrealMCPStatus KeyError =
			FUnrealMCPUtils::ParseTimedKeys(MovieScene, KeyParams, ParsedKeys);
		if (!KeyError.bOk)
		{
			return StatusError(KeyError);
		}

		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Material Key")));
			FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
			const FGuid Guid =
				_WidgetHandler::EnsurePossessable(WidgetBlueprint, Animation, Widget, false);
			Track = _WidgetHandler::FindMaterialTrack(MovieScene, Guid, Path);
			if (!Track)
			{
				FUnrealMCPUtils::PrepareTransactional(MovieScene);
				Track = Cast<UMovieSceneWidgetMaterialTrack>(
					MovieScene->AddTrack(UMovieSceneWidgetMaterialTrack::StaticClass(), Guid));
				if (!Track)
				{
					Transaction.Cancel();
					return FUnrealMCPResult::Error(
						TEXT("CreateFailed"), TEXT("Failed to add material track"));
				}
				Track->SetBrushPropertyNamePath(Path);
			}
			Section = _WidgetHandler::MaterialSection(Track, MovieScene, true);
			if (!Section)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(
					TEXT("CreateFailed"), TEXT("Failed to create material section"));
			}
			const FUnrealMCPStatus Written =
				_WidgetHandler::WriteMaterialKeys(Section, Parameter, Kind, ParsedKeys, Interp);
			if (!Written.bOk)
			{
				Transaction.Cancel();
				return StatusError(Written);
			}
			Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
			Payload->SetStringField(TEXT("animation"), Animation->GetName());
			Payload->SetStringField(TEXT("widget"), Widget->GetName());
			Payload->SetBoolField(TEXT("slot"), false);
			Payload->SetStringField(TEXT("property"), _WidgetHandler::BrushPathString(Path));
			Payload->SetStringField(TEXT("parameter"), Parameter.ToString());
			Payload->SetStringField(TEXT("type"), TEXT("material"));
			Payload->SetStringField(
				TEXT("parameter_type"), _WidgetHandler::MaterialParameterKindName(Kind));
			Payload->SetStringField(TEXT("action"), Action);
			Payload->SetNumberField(TEXT("key_count"), ParsedKeys.Num());
			if (Action == TEXT("replaced"))
			{
				Payload->SetNumberField(TEXT("replaced_time"), ReplacedTime);
			}
			else if (Action == TEXT("removed"))
			{
				Payload->SetNumberField(TEXT("removed_time"), ReplacedTime);
			}
			else
			{
				Payload->SetObjectField(TEXT("key"), KeyObject);
			}
			if (Kind == _WidgetHandler::MaterialParameterKind::Scalar
				|| Kind == _WidgetHandler::MaterialParameterKind::Vector
				|| Kind == _WidgetHandler::MaterialParameterKind::Color)
			{
				TArray<FMovieSceneFloatChannel*> Channels;
				_WidgetHandler::CollectMaterialFloatChannels(Section, Parameter, Kind, Channels);
				_WidgetHandler::WriteInfinityFields(Payload, Channels);
			}
		}
		return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	}

	_WidgetHandler::ResolvedTarget Target;
	const FUnrealMCPStatus Resolved = _WidgetHandler::ResolveTarget(WidgetBlueprint, Params, Target);
	if (!Resolved.bOk)
	{
		return StatusError(Resolved);
	}
	const FWidgetAnimationBinding* Binding =
		_WidgetHandler::FindAnimationBinding(Target.Animation, Target.Widget, Target.bSlot);
	UMovieScenePropertyTrack* Track = Binding
		? _WidgetHandler::FindPropertyTrack(
			Target.MovieScene, Binding->AnimationGuid, Target.Property->GetFName())
		: nullptr;
	if (Track && Track->GetClass() != Target.Type.TrackClass)
	{
		return FUnrealMCPResult::Error(
			TEXT("TrackTypeMismatch"),
			FString::Printf(
				TEXT("Track '%s' is %s and cannot store %s keys"),
				*Target.Property->GetName(),
				*Track->GetClass()->GetName(),
				_WidgetHandler::TrackKindName(Target.Type.Kind)));
	}
	UMovieSceneSection* Section = Track
		? _WidgetHandler::PrimarySection(Track, Target.MovieScene)
		: nullptr;
	if (bRemove && !Section)
	{
		return _WidgetHandler::TrackNotFound(
			Target.Property->GetName(),
			Binding
				? _WidgetHandler::TrackPropertyNames(Target.MovieScene, Binding->AnimationGuid)
				: TArray<FString>());
	}
	UEnum* Enum = Target.Type.Enum;
	if (UMovieSceneByteTrack* ByteTrack = Cast<UMovieSceneByteTrack>(Track))
	{
		Enum = ByteTrack->GetEnum();
	}
	TArray<TSharedPtr<FJsonValue>> Keys;
	if (Section)
	{
		Keys = _WidgetHandler::KeysFromSection(
			Target.MovieScene, Section, Target.Type.Kind, Enum);
	}
	FString Action;
	double ReplacedTime = 0.0;
	double NearestTime = 0.0;
	const FUnrealMCPStatus Merged = _WidgetHandler::MergeKeyAtTime(
		Target.MovieScene,
		Keys,
		bRemove,
		KeyObject,
		Time,
		Tolerance,
		Action,
		ReplacedTime,
		NearestTime);
	if (!Merged.bOk)
	{
		return StatusError(Merged);
	}
	if (!bInterpSpecified)
	{
		Interp = Section
			? _WidgetHandler::InferSectionInterp(Section, Target.Type.Kind)
			: EUnrealMCPKeyInterp::Cubic;
	}
	if (Interp != EUnrealMCPKeyInterp::Cubic)
	{
		_WidgetHandler::StripKeyTangents(Keys);
	}
	TSharedPtr<FJsonObject> KeyParams = MakeShared<FJsonObject>();
	KeyParams->SetArrayField(TEXT("keys"), Keys);
	TArray<FUnrealMCPTimedKey> ParsedKeys;
	const FUnrealMCPStatus KeyError =
		FUnrealMCPUtils::ParseTimedKeys(Target.MovieScene, KeyParams, ParsedKeys);
	if (!KeyError.bOk)
	{
		return StatusError(KeyError);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Animation Key")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		const FGuid Guid =
			_WidgetHandler::EnsurePossessable(
				WidgetBlueprint, Target.Animation, Target.Widget, Target.bSlot);
		Track = _WidgetHandler::FindPropertyTrack(
			Target.MovieScene, Guid, Target.Property->GetFName());
		if (!Track)
		{
			FUnrealMCPUtils::PrepareTransactional(Target.MovieScene);
			Track = Cast<UMovieScenePropertyTrack>(
				Target.MovieScene->AddTrack(Target.Type.TrackClass, Guid));
			if (!Track)
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(
					TEXT("CreateFailed"),
					FString::Printf(TEXT("Failed to add track '%s'"), *Target.Property->GetName()));
			}
			Track->SetPropertyNameAndPath(
				Target.Property->GetFName(), Target.Property->GetName());
			if (UMovieSceneObjectPropertyTrack* ObjectTrack =
					Cast<UMovieSceneObjectPropertyTrack>(Track))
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
					FString::Printf(
						TEXT("Track '%s' uses %d channels and cannot store %d-channel keys"),
						*Target.Property->GetName(),
						VectorTrack->GetNumChannelsUsed(),
						Target.Type.Channels));
			}
		}
		if (UMovieSceneObjectPropertyTrack* ObjectTrack =
				Cast<UMovieSceneObjectPropertyTrack>(Track))
		{
			if (!ObjectTrack->PropertyClass)
			{
				ObjectTrack->PropertyClass = Target.Type.PropertyClass;
			}
		}

		Section = _WidgetHandler::PrimarySection(Track, Target.MovieScene);
		if (!Section)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(
				TEXT("CreateFailed"), TEXT("Failed to create track section"));
		}
		if (UMovieSceneObjectPropertySection* ObjectSection =
				Cast<UMovieSceneObjectPropertySection>(Section))
		{
			if (!ObjectSection->ObjectChannel.GetPropertyClass())
			{
				ObjectSection->ObjectChannel.SetPropertyClass(Target.Type.PropertyClass);
			}
		}
		const FUnrealMCPStatus Written = _WidgetHandler::WriteKeys(
			Target.MovieScene,
			Section,
			Target.Type.Kind,
			Target.Type.Enum,
			ParsedKeys,
			Interp);
		if (!Written.bOk)
		{
			Transaction.Cancel();
			return StatusError(Written);
		}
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
		if (Target.Type.Kind == _WidgetHandler::TrackKind::Object && Target.Type.PropertyClass)
		{
			Payload->SetStringField(
				TEXT("object_class"), Target.Type.PropertyClass->GetPathName());
		}
		Payload->SetStringField(TEXT("action"), Action);
		Payload->SetNumberField(TEXT("key_count"), ParsedKeys.Num());
		if (Action == TEXT("replaced"))
		{
			Payload->SetNumberField(TEXT("replaced_time"), ReplacedTime);
		}
		else if (Action == TEXT("removed"))
		{
			Payload->SetNumberField(TEXT("removed_time"), ReplacedTime);
		}
		else
		{
			Payload->SetObjectField(TEXT("key"), KeyObject);
		}
		if (_WidgetHandler::KindHasInfinity(Target.Type.Kind) && Section)
		{
			TArray<FMovieSceneFloatChannel*> Channels;
			_WidgetHandler::CollectSectionFloatChannels(Section, Channels);
			_WidgetHandler::WriteInfinityFields(Payload, Channels);
		}
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}
