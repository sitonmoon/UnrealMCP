// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

FUnrealMCPStatus FUnrealMCPUtils::ParseInterp(const TSharedPtr<FJsonObject>& Params, EUnrealMCPKeyInterp& OutInterp, bool* bSpecified)
{
	if (bSpecified)
	{
		*bSpecified = Params.IsValid() && Params->HasField(TEXT("interp"));
	}
	OutInterp = EUnrealMCPKeyInterp::Cubic;
	if (!Params.IsValid() || !Params->HasField(TEXT("interp")))
	{
		return FUnrealMCPStatus::Ok();
	}
	const FString Text = GetStringParam(Params, TEXT("interp"));
	if (Text == TEXT("cubic"))
	{
		OutInterp = EUnrealMCPKeyInterp::Cubic;
	}
	else if (Text == TEXT("linear"))
	{
		OutInterp = EUnrealMCPKeyInterp::Linear;
	}
	else if (Text == TEXT("constant"))
	{
		OutInterp = EUnrealMCPKeyInterp::Constant;
	}
	else
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("interp must be cubic, linear, or constant"));
	}
	return FUnrealMCPStatus::Ok();
}

FUnrealMCPStatus FUnrealMCPUtils::ParseTimedKeys(const UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, TArray<FUnrealMCPTimedKey>& OutKeys)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("keys"), Values) || !Values)
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("keys is required"));
	}
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("each key must be an object"));
		}
		double Time = 0.0;
		if (!(*Object)->TryGetNumberField(TEXT("time"), Time) || !FMath::IsFinite(Time))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("each key requires a finite time in seconds"));
		}
		FUnrealMCPTimedKey Key;
		Key.Time = Time;
		Key.Frame = SecondsToFrame(MovieScene, Time);
		Key.Object = *Object;
		OutKeys.Add(Key);
	}
	OutKeys.Sort([](const FUnrealMCPTimedKey& A, const FUnrealMCPTimedKey& B)
	{
		return A.Frame < B.Frame;
	});
	for (int32 Index = 1; Index < OutKeys.Num(); ++Index)
	{
		if (OutKeys[Index].Frame == OutKeys[Index - 1].Frame)
		{
			return FUnrealMCPStatus::Fail(TEXT("DuplicateTime"), TEXT("keys contain duplicate times after tick snapping"));
		}
	}
	return FUnrealMCPStatus::Ok();
}

void FUnrealMCPUtils::ReplaceFloatChannel(FMovieSceneFloatChannel& Channel, const TArray<FFrameNumber>& Frames, const TArray<float>& Values, EUnrealMCPKeyInterp Interp)
{
	Channel.GetData().Reset();
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		switch (Interp)
		{
		case EUnrealMCPKeyInterp::Linear:
			Channel.AddLinearKey(Frames[Index], Values[Index]);
			break;
		case EUnrealMCPKeyInterp::Constant:
			Channel.AddConstantKey(Frames[Index], Values[Index]);
			break;
		default:
			Channel.AddCubicKey(Frames[Index], Values[Index], RCTM_Auto);
			break;
		}
	}
	if (Interp == EUnrealMCPKeyInterp::Cubic && Frames.Num() > 0)
	{
		Channel.AutoSetTangents();
	}
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::MakeTimeKey(const UMovieScene* MovieScene, FFrameNumber Frame)
{
	TSharedPtr<FJsonObject> Key = MakeShared<FJsonObject>();
	Key->SetNumberField(TEXT("time"), FrameToSeconds(MovieScene, Frame));
	return Key;
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::FloatChannelKeysToJson(const UMovieScene* MovieScene, const FMovieSceneFloatChannel& Channel)
{
	TArray<TSharedPtr<FJsonValue>> Keys;
	const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel.GetData();
	const TArrayView<const FFrameNumber> Times = Data.GetTimes();
	const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
	for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
	{
		TSharedPtr<FJsonObject> Key = MakeTimeKey(MovieScene, Times[Index]);
		Key->SetNumberField(TEXT("value"), Values[Index].Value);
		Keys.Add(MakeShared<FJsonValueObject>(Key));
	}
	return Keys;
}

void FUnrealMCPUtils::ExpandSection(UMovieSceneSection* Section, UMovieScene* MovieScene, const TArray<FFrameNumber>& Frames)
{
	TRange<FFrameNumber> Range = MovieScene->GetPlaybackRange();
	if (Frames.Num() > 0)
	{
		FFrameNumber Min = Frames[0];
		FFrameNumber Max = Frames[0];
		for (FFrameNumber Frame : Frames)
		{
			Min = FMath::Min(Min, Frame);
			Max = FMath::Max(Max, Frame);
		}
		const TRange<FFrameNumber> KeyRange = TRange<FFrameNumber>::Inclusive(Min, Max);
		Range = Range.IsEmpty() ? KeyRange : TRange<FFrameNumber>::Hull(Range, KeyRange);
	}
	if (!Range.IsEmpty())
	{
		Section->SetRange(Range);
	}
}

void FUnrealMCPUtils::AppendFloatTangentJson(const FMovieSceneFloatValue& Value, const TSharedPtr<FJsonObject>& Object)
{
	if (!Object.IsValid())
	{
		return;
	}
	Object->SetStringField(TEXT("interp"), _Utils::UnrealMCP_EnumToString(_Utils::GRichInterp, Value.InterpMode));
	Object->SetStringField(TEXT("tangent_mode"), _Utils::UnrealMCP_EnumToString(_Utils::GRichTangent, Value.TangentMode));
	Object->SetNumberField(TEXT("arrive_tangent"), Value.Tangent.ArriveTangent);
	Object->SetNumberField(TEXT("leave_tangent"), Value.Tangent.LeaveTangent);
	Object->SetStringField(TEXT("tangent_weight"), _Utils::UnrealMCP_EnumToString(_Utils::GRichWeight, Value.Tangent.TangentWeightMode));
	Object->SetNumberField(TEXT("arrive_weight"), Value.Tangent.ArriveTangentWeight);
	Object->SetNumberField(TEXT("leave_weight"), Value.Tangent.LeaveTangentWeight);
}

FUnrealMCPStatus FUnrealMCPUtils::ReplaceFloatChannelFromKeys(FMovieSceneFloatChannel& Channel, const TArray<FFrameNumber>& Frames, const TArray<float>& Values, const TArray<TSharedPtr<FJsonObject>>& KeyObjects, EUnrealMCPKeyInterp DefaultInterp)
{
	if (Frames.Num() != Values.Num() || (KeyObjects.Num() > 0 && KeyObjects.Num() != Frames.Num()))
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("float channel key counts do not match"));
	}
	struct FParsedTangent
	{
		bool bSpecified = false;
		ERichCurveInterpMode Interp = RCIM_Cubic;
		ERichCurveTangentMode TangentMode = RCTM_Auto;
		FMovieSceneTangentData Tangent;
	};
	TArray<FParsedTangent> Tangents;
	Tangents.SetNum(Frames.Num());
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FString Error;
		const TSharedPtr<FJsonObject> Object = KeyObjects.IsValidIndex(Index) ? KeyObjects[Index] : nullptr;
		if (!_Utils::UnrealMCP_ParseFloatTangent(Object, DefaultInterp, Tangents[Index].bSpecified, Tangents[Index].Interp, Tangents[Index].TangentMode, Tangents[Index].Tangent, Error))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error);
		}
	}

	Channel.GetData().Reset();
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		const FParsedTangent& Tangent = Tangents[Index];
		const ERichCurveInterpMode Interp = Tangent.bSpecified ? Tangent.Interp : _Utils::UnrealMCP_DefaultInterp(DefaultInterp);
		if (Interp == RCIM_Linear)
		{
			Channel.AddLinearKey(Frames[Index], Values[Index]);
		}
		else if (Interp == RCIM_Constant)
		{
			Channel.AddConstantKey(Frames[Index], Values[Index]);
		}
		else if (Tangent.bSpecified)
		{
			Channel.AddCubicKey(Frames[Index], Values[Index], Tangent.TangentMode, Tangent.Tangent);
		}
		else
		{
			Channel.AddCubicKey(Frames[Index], Values[Index], RCTM_Auto);
		}
	}
	Channel.AutoSetTangents();
	return FUnrealMCPStatus::Ok();
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::FloatChannelKeysToJsonWithTangents(const UMovieScene* MovieScene, const FMovieSceneFloatChannel& Channel)
{
	TArray<TSharedPtr<FJsonValue>> Keys;
	const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel.GetData();
	const TArrayView<const FFrameNumber> Times = Data.GetTimes();
	const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
	for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
	{
		TSharedPtr<FJsonObject> Key = MakeTimeKey(MovieScene, Times[Index]);
		Key->SetNumberField(TEXT("value"), Values[Index].Value);
		AppendFloatTangentJson(Values[Index], Key);
		Keys.Add(MakeShared<FJsonValueObject>(Key));
	}
	return Keys;
}

bool FUnrealMCPUtils::TryAppendFloatTangentAtFrame(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, const TSharedPtr<FJsonObject>& Object)
{
	const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel.GetData();
	const TArrayView<const FFrameNumber> Times = Data.GetTimes();
	const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
	for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
	{
		if (Times[Index] == Frame)
		{
			AppendFloatTangentJson(Values[Index], Object);
			return true;
		}
	}
	return false;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::RichCurveKeyToJson(const FRichCurveKey& Key)
{
	TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("time"), Key.Time);
	Object->SetNumberField(TEXT("value"), Key.Value);
	Object->SetStringField(TEXT("interp"), _Utils::UnrealMCP_EnumToString(_Utils::GRichInterp, Key.InterpMode));
	Object->SetStringField(TEXT("tangent_mode"), _Utils::UnrealMCP_EnumToString(_Utils::GRichTangent, Key.TangentMode));
	Object->SetNumberField(TEXT("arrive_tangent"), Key.ArriveTangent);
	Object->SetNumberField(TEXT("leave_tangent"), Key.LeaveTangent);
	Object->SetStringField(TEXT("tangent_weight"), _Utils::UnrealMCP_EnumToString(_Utils::GRichWeight, Key.TangentWeightMode));
	Object->SetNumberField(TEXT("arrive_weight"), Key.ArriveTangentWeight);
	Object->SetNumberField(TEXT("leave_weight"), Key.LeaveTangentWeight);
	return Object;
}

bool FUnrealMCPUtils::ParseRichCurveKey(const TSharedPtr<FJsonObject>& Object, FRichCurveKey& OutKey, FString& OutError)
{
	if (!Object.IsValid())
	{
		OutError = TEXT("key must be an object");
		return false;
	}

	bool bPresent = false;
	double Time = 0.0;
	double Value = 0.0;
	if (!FUnrealMCPUtils::ReadNumber(Object, TEXT("time"), true, bPresent, Time, OutError)
		|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("value"), true, bPresent, Value, OutError))
	{
		return false;
	}

	int32 Interp = RCIM_Cubic;
	int32 Tangent = RCTM_Auto;
	int32 Weight = RCTWM_WeightedNone;
	if (!_Utils::UnrealMCP_ReadEnumField(Object, TEXT("interp"), _Utils::GRichInterp, UE_ARRAY_COUNT(_Utils::GRichInterp), RCIM_Cubic, Interp, OutError)
		|| !_Utils::UnrealMCP_ReadEnumField(Object, TEXT("tangent_mode"), _Utils::GRichTangent, UE_ARRAY_COUNT(_Utils::GRichTangent), RCTM_Auto, Tangent, OutError)
		|| !_Utils::UnrealMCP_ReadEnumField(Object, TEXT("tangent_weight"), _Utils::GRichWeight, UE_ARRAY_COUNT(_Utils::GRichWeight), RCTWM_WeightedNone, Weight, OutError))
	{
		return false;
	}

	double Arrive = 0.0;
	double Leave = 0.0;
	double ArriveWeight = 0.0;
	double LeaveWeight = 0.0;
	bool bArrive = false;
	bool bLeave = false;
	bool bArriveWeight = false;
	bool bLeaveWeight = false;
	if (!FUnrealMCPUtils::ReadNumber(Object, TEXT("arrive_tangent"), false, bArrive, Arrive, OutError)
		|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("leave_tangent"), false, bLeave, Leave, OutError)
		|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("arrive_weight"), false, bArriveWeight, ArriveWeight, OutError)
		|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("leave_weight"), false, bLeaveWeight, LeaveWeight, OutError))
	{
		return false;
	}

	OutKey = FRichCurveKey(static_cast<float>(Time), static_cast<float>(Value));
	OutKey.InterpMode = static_cast<ERichCurveInterpMode>(Interp);
	OutKey.TangentMode = static_cast<ERichCurveTangentMode>(Tangent);
	OutKey.TangentWeightMode = static_cast<ERichCurveTangentWeightMode>(Weight);
	OutKey.ArriveTangent = static_cast<float>(Arrive);
	OutKey.LeaveTangent = static_cast<float>(Leave);
	OutKey.ArriveTangentWeight = static_cast<float>(ArriveWeight);
	OutKey.LeaveTangentWeight = static_cast<float>(LeaveWeight);
	return true;
}

FString FUnrealMCPUtils::RichCurveInterpToString(ERichCurveInterpMode Value)
{
	return _Utils::UnrealMCP_EnumToString(_Utils::GRichInterp, Value);
}

FString FUnrealMCPUtils::RichCurveExtrapolationToString(ERichCurveExtrapolation Value)
{
	return _Utils::UnrealMCP_EnumToString(_Utils::GRichExtrap, Value);
}

bool FUnrealMCPUtils::ReadRichCurveInterpField(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Key,
	ERichCurveInterpMode DefaultValue,
	ERichCurveInterpMode& OutValue,
	FString& OutError)
{
	int32 Parsed = DefaultValue;
	if (!_Utils::UnrealMCP_ReadEnumField(Object, Key, _Utils::GRichInterp, UE_ARRAY_COUNT(_Utils::GRichInterp), DefaultValue, Parsed, OutError))
	{
		return false;
	}
	OutValue = static_cast<ERichCurveInterpMode>(Parsed);
	return true;
}

bool FUnrealMCPUtils::ReadRichCurveExtrapolationField(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Key,
	ERichCurveExtrapolation DefaultValue,
	ERichCurveExtrapolation& OutValue,
	FString& OutError)
{
	int32 Parsed = DefaultValue;
	if (!_Utils::UnrealMCP_ReadEnumField(Object, Key, _Utils::GRichExtrap, UE_ARRAY_COUNT(_Utils::GRichExtrap), DefaultValue, Parsed, OutError))
	{
		return false;
	}
	OutValue = static_cast<ERichCurveExtrapolation>(Parsed);
	return true;
}

bool FUnrealMCPUtils::ParseSplinePointType(const FString& Name, ESplinePointType::Type& OutType)
{
	if (Name.IsEmpty() || Name.Equals(TEXT("curve"), ESearchCase::IgnoreCase))
	{
		OutType = ESplinePointType::Curve;
		return true;
	}
	if (Name.Equals(TEXT("linear"), ESearchCase::IgnoreCase))
	{
		OutType = ESplinePointType::Linear;
		return true;
	}
	if (Name.Equals(TEXT("constant"), ESearchCase::IgnoreCase))
	{
		OutType = ESplinePointType::Constant;
		return true;
	}
	if (Name.Equals(TEXT("curve_clamped"), ESearchCase::IgnoreCase))
	{
		OutType = ESplinePointType::CurveClamped;
		return true;
	}
	if (Name.Equals(TEXT("curve_custom"), ESearchCase::IgnoreCase))
	{
		OutType = ESplinePointType::CurveCustomTangent;
		return true;
	}
	return false;
}

FString FUnrealMCPUtils::SplinePointTypeToString(ESplinePointType::Type Type)
{
	switch (Type)
	{
	case ESplinePointType::Linear:
		return TEXT("linear");
	case ESplinePointType::Constant:
		return TEXT("constant");
	case ESplinePointType::CurveClamped:
		return TEXT("curve_clamped");
	case ESplinePointType::CurveCustomTangent:
		return TEXT("curve_custom");
	case ESplinePointType::Curve:
	default:
		return TEXT("curve");
	}
}
