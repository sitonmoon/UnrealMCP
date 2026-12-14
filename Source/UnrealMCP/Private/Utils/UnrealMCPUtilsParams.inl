// Parameter readers and FText identity helpers split out of UnrealMCPUtils.cpp.

namespace _Params
{
	TArray<TSharedPtr<FJsonValue>> AllowedToJson(const TArray<FString>& Allowed)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& Name : Allowed)
		{
			Values.Add(MakeShared<FJsonValueString>(Name));
		}
		return Values;
	}

	FString AllowedMessage(const TArray<FString>& Allowed)
	{
		if (Allowed.Num() == 0)
		{
			return FString();
		}
		if (Allowed.Num() == 1)
		{
			return Allowed[0];
		}
		FString Joined;
		for (int32 Index = 0; Index < Allowed.Num(); ++Index)
		{
			if (Index > 0)
			{
				Joined += Index == Allowed.Num() - 1 ? TEXT(", or ") : TEXT(", ");
			}
			Joined += Allowed[Index];
		}
		return Joined;
	}

	FUnrealMCPResult TypeError(const FString& Key, const FString& Expected)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		Details->SetStringField(TEXT("expected"), Expected);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("%s must be %s"), *Key, *Expected),
			Details);
	}

	FUnrealMCPResult RangeError(const FString& Key, int32 MinValue, int32 MaxValue, int32 Got)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		Details->SetNumberField(TEXT("min"), MinValue);
		Details->SetNumberField(TEXT("max"), MaxValue);
		Details->SetNumberField(TEXT("got"), Got);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("%s must be from %d to %d"), *Key, MinValue, MaxValue),
			Details);
	}

	FUnrealMCPResult RangeError(const FString& Key, double MinValue, double MaxValue, double Got)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		Details->SetNumberField(TEXT("min"), MinValue);
		Details->SetNumberField(TEXT("max"), MaxValue);
		Details->SetNumberField(TEXT("got"), Got);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(
				TEXT("%s must be from %s to %s"),
				*Key,
				*FString::SanitizeFloat(MinValue),
				*FString::SanitizeFloat(MaxValue)),
			Details);
	}
}

bool FUnrealMCPUtils::ReadIntRange(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	int32 DefaultValue,
	int32 MinValue,
	int32 MaxValue,
	int32& OutValue,
	FUnrealMCPResult& OutError)
{
	bool bPresent = false;
	int32 Value = 0;
	FString ParseError;
	if (!TryReadPresentInt(Params, Key, bPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("an integer"));
		return false;
	}
	OutValue = bPresent ? Value : DefaultValue;
	if (OutValue < MinValue || OutValue > MaxValue)
	{
		OutError = _Params::RangeError(Key, MinValue, MaxValue, OutValue);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::ReadNumberRange(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	double DefaultValue,
	double MinValue,
	double MaxValue,
	double& OutValue,
	FUnrealMCPResult& OutError)
{
	bool bPresent = false;
	double Value = 0.0;
	FString ParseError;
	if (!TryReadPresentNumber(Params, Key, bPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("a number"));
		return false;
	}
	OutValue = bPresent ? Value : DefaultValue;
	if (OutValue < MinValue || OutValue > MaxValue)
	{
		OutError = _Params::RangeError(Key, MinValue, MaxValue, OutValue);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::ReadBoolParam(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	bool bDefaultValue,
	bool& OutValue,
	FUnrealMCPResult& OutError)
{
	bool bPresent = false;
	bool Value = false;
	FString ParseError;
	if (!TryReadPresentBool(Params, Key, bPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("a bool"));
		return false;
	}
	OutValue = bPresent ? Value : bDefaultValue;
	return true;
}

bool FUnrealMCPUtils::ReadStringParam(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	const FString& DefaultValue,
	FString& OutValue,
	FUnrealMCPResult& OutError)
{
	bool bPresent = false;
	FString Value;
	FString ParseError;
	if (!TryReadPresentString(Params, Key, bPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("a string"));
		return false;
	}
	OutValue = bPresent ? Value : DefaultValue;
	return true;
}

bool FUnrealMCPUtils::ReadOptionalInt(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	int32 MinValue,
	int32 MaxValue,
	bool& bOutPresent,
	int32& OutValue,
	FUnrealMCPResult& OutError)
{
	bOutPresent = false;
	OutValue = 0;
	int32 Value = 0;
	FString ParseError;
	if (!TryReadPresentInt(Params, Key, bOutPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("an integer"));
		return false;
	}
	if (!bOutPresent)
	{
		return true;
	}
	if (Value < MinValue || Value > MaxValue)
	{
		OutError = _Params::RangeError(Key, MinValue, MaxValue, Value);
		return false;
	}
	OutValue = Value;
	return true;
}

bool FUnrealMCPUtils::ReadOptionalNumber(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	double MinValue,
	double MaxValue,
	bool& bOutPresent,
	double& OutValue,
	FUnrealMCPResult& OutError)
{
	bOutPresent = false;
	OutValue = 0.0;
	double Value = 0.0;
	FString ParseError;
	if (!TryReadPresentNumber(Params, Key, bOutPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("a number"));
		return false;
	}
	if (!bOutPresent)
	{
		return true;
	}
	if (Value < MinValue || Value > MaxValue)
	{
		OutError = _Params::RangeError(Key, MinValue, MaxValue, Value);
		return false;
	}
	OutValue = Value;
	return true;
}

bool FUnrealMCPUtils::ReadPage(
	const TSharedPtr<FJsonObject>& Params,
	int32 DefaultLimit,
	int32 MaxLimit,
	int32& OutOffset,
	int32& OutLimit,
	FUnrealMCPResult& OutError)
{
	return ReadPageRange(
		Params, DefaultLimit, 0, MaxLimit, OutOffset, OutLimit, OutError);
}

bool FUnrealMCPUtils::ReadPageRange(
	const TSharedPtr<FJsonObject>& Params,
	int32 DefaultLimit,
	int32 MinLimit,
	int32 MaxLimit,
	int32& OutOffset,
	int32& OutLimit,
	FUnrealMCPResult& OutError)
{
	bool bOffsetPresent = false;
	int32 Offset = 0;
	int32 Limit = DefaultLimit;
	if (!ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, OutError)
		|| !ReadIntRange(
			Params, TEXT("limit"), DefaultLimit, MinLimit, MaxLimit, Limit, OutError))
	{
		return false;
	}
	OutOffset = Offset;
	OutLimit = Limit;
	return true;
}

bool FUnrealMCPUtils::ReadStringArrayParam(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	int32 MinItems,
	int32 MaxItems,
	bool bRequired,
	TArray<FString>& OutValues,
	FUnrealMCPResult& OutError)
{
	OutValues.Reset();
	const TSharedPtr<FJsonValue> Field = Params.IsValid() ? Params->TryGetField(Key) : nullptr;
	if (!Field.IsValid())
	{
		if (bRequired)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Key);
			Details->SetStringField(TEXT("expected"), TEXT("an array of strings"));
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s is required"), *Key),
				Details);
			return false;
		}
		return true;
	}
	if (Field->Type != EJson::Array)
	{
		OutError = _Params::TypeError(Key, TEXT("an array of strings"));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>& Items = Field->AsArray();
	if (bRequired && Items.Num() == 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		OutError = FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("%s must not be empty"), *Key),
			Details);
		return false;
	}
	if (Items.Num() < MinItems || Items.Num() > MaxItems)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Key);
		Details->SetNumberField(TEXT("min"), MinItems);
		Details->SetNumberField(TEXT("max"), MaxItems);
		Details->SetNumberField(TEXT("got"), Items.Num());
		OutError = FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("%s must have from %d to %d entries"), *Key, MinItems, MaxItems),
			Details);
		return false;
	}
	OutValues.Reserve(Items.Num());
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Item = Items[Index];
		FString Value;
		if (!Item.IsValid() || Item->Type != EJson::String
			|| !Item->TryGetString(Value) || Value.IsEmpty())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Key);
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("expected"), TEXT("a non-empty string"));
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s[%d] must be a non-empty string"), *Key, Index),
				Details);
			return false;
		}
		OutValues.Add(Value);
	}
	return true;
}

bool FUnrealMCPUtils::ReadEnumParam(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	const TArray<FString>& Allowed,
	const FString& DefaultValue,
	FString& OutValue,
	FUnrealMCPResult& OutError,
	bool bCaseSensitive)
{
	bool bPresent = false;
	FString Value;
	FString ParseError;
	if (!TryReadPresentString(Params, Key, bPresent, Value, ParseError))
	{
		OutError = _Params::TypeError(Key, TEXT("a string"));
		return false;
	}
	OutValue = bPresent ? Value : DefaultValue;
	for (const FString& Candidate : Allowed)
	{
		const bool bMatch = bCaseSensitive
			? Candidate.Equals(OutValue, ESearchCase::CaseSensitive)
			: Candidate.Equals(OutValue, ESearchCase::IgnoreCase);
		if (bMatch)
		{
			OutValue = Candidate;
			return true;
		}
	}
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetStringField(TEXT("parameter"), Key);
	Details->SetStringField(TEXT("unknown"), OutValue);
	Details->SetArrayField(TEXT("allowed"), _Params::AllowedToJson(Allowed));
	OutError = FUnrealMCPResult::Error(
		TEXT("InvalidRequest"),
		FString::Printf(TEXT("%s must be %s"), *Key, *_Params::AllowedMessage(Allowed)),
		Details);
	return false;
}

bool FUnrealMCPUtils::ValidateObjectKeys(
	const TSharedPtr<FJsonObject>& Object,
	const TArray<FString>& Allowed,
	const FString& Path,
	int32 Index,
	FUnrealMCPResult& OutError)
{
	if (!Object.IsValid())
	{
		return true;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
	{
		if (Allowed.Contains(Pair.Key))
		{
			continue;
		}
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), Pair.Key);
		if (!Path.IsEmpty())
		{
			Details->SetStringField(TEXT("path"), Path);
		}
		if (Index >= 0)
		{
			Details->SetNumberField(TEXT("index"), Index);
		}
		Details->SetArrayField(TEXT("allowed"), _Params::AllowedToJson(Allowed));
		const FString Message = Path.IsEmpty()
			? FString::Printf(TEXT("Unknown parameter '%s'"), *Pair.Key)
			: FString::Printf(TEXT("%s has unknown parameter '%s'"), *Path, *Pair.Key);
		OutError = FUnrealMCPResult::Error(TEXT("UnknownParameter"), Message, Details);
		return false;
	}
	return true;
}


TSharedPtr<FJsonObject> FUnrealMCPUtils::TextIdentityToJson(const FText& Text)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	bool bHasKey = false;
	if (const TOptional<FString> Namespace = FTextInspector::GetNamespace(Text))
	{
		Json->SetStringField(TEXT("namespace"), *Namespace);
	}
	if (const TOptional<FString> Key = FTextInspector::GetKey(Text))
	{
		Json->SetStringField(TEXT("key"), *Key);
		bHasKey = true;
	}
	FName TableId;
	FString TableKey;
	const bool bFromTable = FTextInspector::GetTableIdAndKey(Text, TableId, TableKey);
	Json->SetBoolField(TEXT("is_from_string_table"), bFromTable);
	if (bFromTable)
	{
		Json->SetStringField(TEXT("string_table"), TableId.ToString());
		if (!bHasKey)
		{
			Json->SetStringField(TEXT("key"), TableKey);
		}
	}
	const bool bCultureInvariant = Text.IsCultureInvariant();
	Json->SetBoolField(TEXT("is_culture_invariant"), bCultureInvariant);
	Json->SetBoolField(
		TEXT("is_localized"),
		!bCultureInvariant && (bHasKey || bFromTable));
	return Json;
}

