#include "Handlers/Rendering/UnrealMCPMpcHandler.h"

#include "Factories/MaterialParameterCollectionFactoryNew.h"
#include "Materials/MaterialParameterCollection.h"
#include "Templates/Function.h"
#include "Utils/UnrealMCPUtils.h"

namespace _MpcHandler
{
	const int32 MaxParameters = 1024;

	enum class Slot : uint8
	{
		None,
		Scalar,
		Vector,
		Both
	};

	struct Match
	{
		Slot Slot = Slot::None;
		int32 Index = INDEX_NONE;
	};

	struct NewParameter
	{
		FName Name;
		FString NameText;
		bool bVector = false;
		bool bHasValue = false;
		float Scalar = 0.f;
		FLinearColor Vector = FLinearColor(0.f, 0.f, 0.f, 0.f);
	};

	FString Guid(const FGuid& Id)
	{
		return Id.ToString(EGuidFormats::DigitsWithHyphens);
	}

	int32 FindScalar(const UMaterialParameterCollection* Collection, FName Name)
	{
		for (int32 Index = 0; Index < Collection->ScalarParameters.Num(); ++Index)
		{
			if (Collection->ScalarParameters[Index].ParameterName == Name)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	int32 FindVector(const UMaterialParameterCollection* Collection, FName Name)
	{
		for (int32 Index = 0; Index < Collection->VectorParameters.Num(); ++Index)
		{
			if (Collection->VectorParameters[Index].ParameterName == Name)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	bool NameTaken(const UMaterialParameterCollection* Collection, FName Name)
	{
		return FindScalar(Collection, Name) != INDEX_NONE || FindVector(Collection, Name) != INDEX_NONE;
	}

	Match MatchName(const UMaterialParameterCollection* Collection, FName Name)
	{
		const int32 ScalarIndex = FindScalar(Collection, Name);
		const int32 VectorIndex = FindVector(Collection, Name);
		Match Match;
		if (ScalarIndex != INDEX_NONE && VectorIndex != INDEX_NONE)
		{
			Match.Slot = Slot::Both;
			return Match;
		}
		if (ScalarIndex != INDEX_NONE)
		{
			Match.Slot = Slot::Scalar;
			Match.Index = ScalarIndex;
			return Match;
		}
		if (VectorIndex != INDEX_NONE)
		{
			Match.Slot = Slot::Vector;
			Match.Index = VectorIndex;
		}
		return Match;
	}

	FUnrealMCPResult MatchError(
		const UMaterialParameterCollection* Collection,
		const Match& Match,
		const FString& NameText)
	{
		if (Match.Slot == Slot::Both)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Parameter '%s' exists as both a scalar and a vector"), *NameText));
		}
		TArray<FString> Names;
		if (Collection)
		{
			Names.Reserve(Collection->ScalarParameters.Num() + Collection->VectorParameters.Num());
			for (const FCollectionScalarParameter& Parameter : Collection->ScalarParameters)
			{
				Names.Add(Parameter.ParameterName.ToString());
			}
			for (const FCollectionVectorParameter& Parameter : Collection->VectorParameters)
			{
				Names.Add(Parameter.ParameterName.ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			FString::Printf(TEXT("Parameter '%s' was not found"), *NameText)
				+ FUnrealMCPUtils::SuggestNames(Names, NameText),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"), NameText, FUnrealMCPUtils::SuggestNameMatches(Names, NameText)));
	}

	bool ReadName(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const FString& Label,
		FString& OutText,
		FName& OutName,
		FString& OutCode,
		FString& OutError)
	{
		FString Text = FUnrealMCPUtils::GetStringParam(Object, Key);
		Text.TrimStartAndEndInline();
		if (Text.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s%s is required"), *Label, Key);
			return false;
		}
		OutText = Text;
		OutName = FName(*Text);
		if (OutName.IsNone())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s%s is required"), *Label, Key);
			return false;
		}
		return true;
	}

	bool ReadLinearColor(const TSharedPtr<FJsonObject>& Value, const FString& Label, FLinearColor& OutColor, FString& OutError)
	{
		if (!Value.IsValid())
		{
			OutError = FString::Printf(TEXT("%svalue must be an object with r,g,b,a or x,y,z,w"), *Label);
			return false;
		}

		auto Component = [&Value, &OutError, &Label](const TCHAR* Primary, const TCHAR* Alias, float DefaultValue, bool& bOk) -> float
		{
			const TCHAR* Key = nullptr;
			if (Value->HasField(Primary))
			{
				Key = Primary;
			}
			else if (Value->HasField(Alias))
			{
				Key = Alias;
			}
			else
			{
				return DefaultValue;
			}

			const TSharedPtr<FJsonValue> Field = Value->TryGetField(Key);
			if (!Field.IsValid() || Field->Type != EJson::Number)
			{
				bOk = false;
				OutError = FString::Printf(TEXT("%svalue.%s must be a number"), *Label, Key);
				return 0.f;
			}
			return static_cast<float>(Field->AsNumber());
		};

		if (!Value->HasField(TEXT("r")) && !Value->HasField(TEXT("x")))
		{
			OutError = FString::Printf(TEXT("%svalue.r or value.x is required"), *Label);
			return false;
		}

		bool bOk = true;
		OutColor.R = Component(TEXT("r"), TEXT("x"), 0.f, bOk);
		OutColor.G = Component(TEXT("g"), TEXT("y"), 0.f, bOk);
		OutColor.B = Component(TEXT("b"), TEXT("z"), 0.f, bOk);
		OutColor.A = Component(TEXT("a"), TEXT("w"), 1.f, bOk);
		return bOk;
	}

	bool ReadValueField(
		const TSharedPtr<FJsonObject>& Object,
		const FString& Label,
		bool bRequired,
		bool bVector,
		bool& bPresent,
		float& OutScalar,
		FLinearColor& OutColor,
		FString& OutCode,
		FString& OutError)
	{
		bPresent = false;
		const TSharedPtr<FJsonValue> Field = Object.IsValid() ? Object->TryGetField(TEXT("value")) : nullptr;
		if (!Field.IsValid() || Field->Type == EJson::Null)
		{
			if (bRequired)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("%svalue is required"), *Label);
				return false;
			}
			return true;
		}

		bPresent = true;
		if (!bVector)
		{
			if (Field->Type != EJson::Number)
			{
				OutCode = TEXT("TypeMismatch");
				OutError = FString::Printf(TEXT("%svalue must be a number"), *Label);
				return false;
			}
			OutScalar = static_cast<float>(Field->AsNumber());
			return true;
		}

		const TSharedPtr<FJsonObject>* ColorObject = nullptr;
		if (Field->Type != EJson::Object || !Field->TryGetObject(ColorObject) || !ColorObject || !ColorObject->IsValid())
		{
			OutCode = TEXT("TypeMismatch");
			OutError = FString::Printf(TEXT("%svalue must be an object with r,g,b,a or x,y,z,w"), *Label);
			return false;
		}
		if (!ReadLinearColor(*ColorObject, Label, OutColor, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		return true;
	}

	bool ParseNewParameter(
		const TSharedPtr<FJsonObject>& Object,
		const FString& Label,
		NewParameter& OutParameter,
		FString& OutCode,
		FString& OutError)
	{
		if (!ReadName(Object, TEXT("name"), Label, OutParameter.NameText, OutParameter.Name, OutCode, OutError))
		{
			return false;
		}

		FString Type = FUnrealMCPUtils::GetStringParam(Object, TEXT("type"));
		Type.TrimStartAndEndInline();
		Type = Type.ToLower();
		if (Type == TEXT("scalar"))
		{
			OutParameter.bVector = false;
		}
		else if (Type == TEXT("vector"))
		{
			OutParameter.bVector = true;
		}
		else
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%stype must be scalar or vector"), *Label);
			return false;
		}

		return ReadValueField(
			Object,
			Label,
			false,
			OutParameter.bVector,
			OutParameter.bHasValue,
			OutParameter.Scalar,
			OutParameter.Vector,
			OutCode,
			OutError);
	}

	bool PendingHas(const TArray<NewParameter>& Pending, FName Name)
	{
		for (const NewParameter& Parameter : Pending)
		{
			if (Parameter.Name == Name)
			{
				return true;
			}
		}
		return false;
	}

	bool ParseParameters(
		const TSharedPtr<FJsonObject>& Params,
		const UMaterialParameterCollection* Existing,
		TArray<NewParameter>& OutParameters,
		FString& OutCode,
		FString& OutError)
	{
		OutParameters.Reset();
		if (!Params.IsValid() || !Params->HasField(TEXT("parameters")))
		{
			return true;
		}

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(TEXT("parameters"), Values) || !Values)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("parameters must be an array");
			return false;
		}

		int32 ScalarCount = Existing ? Existing->ScalarParameters.Num() : 0;
		int32 VectorCount = Existing ? Existing->VectorParameters.Num() : 0;
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& Value = (*Values)[Index];
			const TSharedPtr<FJsonObject>* Object = nullptr;
			const FString Label = FString::Printf(TEXT("parameters[%d] "), Index);
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("%smust be an object"), *Label);
				return false;
			}

			NewParameter Parameter;
			if (!ParseNewParameter(*Object, Label, Parameter, OutCode, OutError))
			{
				return false;
			}
			if (PendingHas(OutParameters, Parameter.Name) || (Existing && NameTaken(Existing, Parameter.Name)))
			{
				OutCode = TEXT("ParameterExists");
				OutError = FString::Printf(TEXT("%sParameter '%s' already exists"), *Label, *Parameter.NameText);
				return false;
			}

			if (Parameter.bVector)
			{
				++VectorCount;
			}
			else
			{
				++ScalarCount;
			}
			if (ScalarCount > MaxParameters || VectorCount > MaxParameters)
			{
				OutCode = TEXT("TooManyParameters");
				OutError = FString::Printf(
					TEXT("A Material Parameter Collection can have at most %d %s parameters"),
					MaxParameters,
					ScalarCount > MaxParameters ? TEXT("scalar") : TEXT("vector"));
				return false;
			}
			OutParameters.Add(Parameter);
		}
		return true;
	}

	void Append(UMaterialParameterCollection* Collection, const TArray<NewParameter>& Parameters)
	{
		for (const NewParameter& Parameter : Parameters)
		{
			if (Parameter.bVector)
			{
				FCollectionVectorParameter Item;
				Item.ParameterName = Parameter.Name;
				if (Parameter.bHasValue)
				{
					Item.DefaultValue = Parameter.Vector;
				}
				Collection->VectorParameters.Add(Item);
			}
			else
			{
				FCollectionScalarParameter Item;
				Item.ParameterName = Parameter.Name;
				if (Parameter.bHasValue)
				{
					Item.DefaultValue = Parameter.Scalar;
				}
				Collection->ScalarParameters.Add(Item);
			}
		}
	}

	TSharedPtr<FJsonObject> ScalarJson(const FCollectionScalarParameter& Parameter, int32 Index)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Parameter.ParameterName.ToString());
		Json->SetStringField(TEXT("type"), TEXT("scalar"));
		Json->SetStringField(TEXT("id"), Guid(Parameter.Id));
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetNumberField(TEXT("value"), Parameter.DefaultValue);
		return Json;
	}

	TSharedPtr<FJsonObject> VectorJson(const FCollectionVectorParameter& Parameter, int32 Index)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Parameter.ParameterName.ToString());
		Json->SetStringField(TEXT("type"), TEXT("vector"));
		Json->SetStringField(TEXT("id"), Guid(Parameter.Id));
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::ColorToJson(Parameter.DefaultValue));
		return Json;
	}

	TSharedPtr<FJsonObject> InfoJson(const UMaterialParameterCollection* Collection)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Collection->GetName());
		Json->SetStringField(TEXT("path"), Collection->GetPathName());
		Json->SetNumberField(TEXT("scalar_count"), Collection->ScalarParameters.Num());
		Json->SetNumberField(TEXT("vector_count"), Collection->VectorParameters.Num());
		Json->SetStringField(TEXT("state_id"), Guid(Collection->StateId));
		return Json;
	}

	TSharedPtr<FJsonObject> ListJson(const UMaterialParameterCollection* Collection)
	{
		TArray<TSharedPtr<FJsonValue>> Parameters;
		for (int32 Index = 0; Index < Collection->ScalarParameters.Num(); ++Index)
		{
			Parameters.Add(MakeShared<FJsonValueObject>(ScalarJson(Collection->ScalarParameters[Index], Index)));
		}
		for (int32 Index = 0; Index < Collection->VectorParameters.Num(); ++Index)
		{
			Parameters.Add(MakeShared<FJsonValueObject>(VectorJson(Collection->VectorParameters[Index], Index)));
		}

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Collection->GetName());
		Json->SetStringField(TEXT("path"), Collection->GetPathName());
		Json->SetNumberField(TEXT("scalar_count"), Collection->ScalarParameters.Num());
		Json->SetNumberField(TEXT("vector_count"), Collection->VectorParameters.Num());
		Json->SetStringField(TEXT("state_id"), Guid(Collection->StateId));
		Json->SetArrayField(TEXT("parameters"), Parameters);
		Json->SetNumberField(TEXT("count"), Parameters.Num());
		return Json;
	}

	TSharedPtr<FJsonObject> Result(const UMaterialParameterCollection* Collection, bool bVector, int32 Index)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("path"), Collection->GetPathName());
		if (bVector)
		{
			Json->SetObjectField(TEXT("parameter"), VectorJson(Collection->VectorParameters[Index], Index));
		}
		else
		{
			Json->SetObjectField(TEXT("parameter"), ScalarJson(Collection->ScalarParameters[Index], Index));
		}
		return Json;
	}

	bool ColorEquals(const FLinearColor& Left, const FLinearColor& Right)
	{
		return Left.R == Right.R && Left.G == Right.G && Left.B == Right.B && Left.A == Right.A;
	}

	UMaterialParameterCollection* Load(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError)
	{
		return FUnrealMCPUtils::LoadExactAsset<UMaterialParameterCollection>(Params, TEXT("NotMaterialParameterCollection"), OutCode, OutError);
	}

	FUnrealMCPResult Commit(
		UMaterialParameterCollection* Collection,
		const TSharedPtr<FJsonObject>& Params,
		TFunctionRef<void()> Mutate,
		TFunctionRef<TSharedPtr<FJsonObject>()> MakePayload)
	{
		FString Error;
		if (!FUnrealMCPUtils::CheckoutForEdit(Collection, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}

		FUnrealMCPUtils::PrepareTransactional(Collection);
		Collection->PreEditChange(nullptr);
		Mutate();
		Collection->PostEditChange();
		return FUnrealMCPUtils::FinishAssetWrite(Collection, Params, MakePayload());
	}
}

FUnrealMCPResult FUnrealMCPMpcHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_parameters")) return HandleListParameters(Params);
	if (Method == TEXT("add_parameter")) return HandleAddParameter(Params);
	if (Method == TEXT("set_parameter")) return HandleSetParameter(Params);
	if (Method == TEXT("rename_parameter")) return HandleRenameParameter(Params);
	if (Method == TEXT("remove_parameter")) return HandleRemoveParameter(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	TArray<_MpcHandler::NewParameter> NewParameters;
	if (!_MpcHandler::ParseParameters(Params, nullptr, NewParameters, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		if (Code == TEXT("AlreadyExists"))
		{
			Code = TEXT("AssetExists");
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	UMaterialParameterCollectionFactoryNew* Factory = NewObject<UMaterialParameterCollectionFactoryNew>();
	UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(Factory->FactoryCreateNew(
		UMaterialParameterCollection::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Collection)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Material Parameter Collection"));
	}

	if (NewParameters.Num() > 0)
	{
		FUnrealMCPUtils::PrepareTransactional(Collection);
		Collection->PreEditChange(nullptr);
		_MpcHandler::Append(Collection, NewParameters);
		Collection->PostEditChange();
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Collection);
	return FUnrealMCPUtils::FinishAssetWrite(Collection, Params, _MpcHandler::InfoJson(Collection), true);
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_MpcHandler::InfoJson(Collection));
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleListParameters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = _MpcHandler::ListJson(Collection);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("parameters"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleAddParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	_MpcHandler::NewParameter Parameter;
	if (!_MpcHandler::ParseNewParameter(Params, FString(), Parameter, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (_MpcHandler::NameTaken(Collection, Parameter.Name))
	{
		return FUnrealMCPResult::Error(TEXT("ParameterExists"), FString::Printf(TEXT("Parameter '%s' already exists"), *Parameter.NameText));
	}

	const int32 Count = Parameter.bVector ? Collection->VectorParameters.Num() : Collection->ScalarParameters.Num();
	if (Count >= _MpcHandler::MaxParameters)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyParameters"),
			FString::Printf(
				TEXT("A Material Parameter Collection can have at most %d %s parameters"),
				_MpcHandler::MaxParameters,
				Parameter.bVector ? TEXT("vector") : TEXT("scalar")));
	}

	TArray<_MpcHandler::NewParameter> Parameters;
	Parameters.Add(Parameter);
	return _MpcHandler::Commit(
		Collection,
		Params,
		[&]()
		{
			_MpcHandler::Append(Collection, Parameters);
		},
		[&]()
		{
			const int32 Index = Parameter.bVector ? Collection->VectorParameters.Num() - 1 : Collection->ScalarParameters.Num() - 1;
			return _MpcHandler::Result(Collection, Parameter.bVector, Index);
		});
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleSetParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString NameText;
	FName Name;
	if (!_MpcHandler::ReadName(Params, TEXT("name"), FString(), NameText, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const _MpcHandler::Match MatchValue = _MpcHandler::MatchName(Collection, Name);
	if (MatchValue.Slot == _MpcHandler::Slot::None || MatchValue.Slot == _MpcHandler::Slot::Both)
	{
		return _MpcHandler::MatchError(Collection, MatchValue, NameText);
	}

	const bool bVector = MatchValue.Slot == _MpcHandler::Slot::Vector;
	bool bPresent = false;
	float Scalar = 0.f;
	FLinearColor Color = FLinearColor(0.f, 0.f, 0.f, 0.f);
	if (!_MpcHandler::ReadValueField(Params, FString(), true, bVector, bPresent, Scalar, Color, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	if (bVector)
	{
		if (_MpcHandler::ColorEquals(Collection->VectorParameters[MatchValue.Index].DefaultValue, Color))
		{
			return FUnrealMCPResult::Ok(_MpcHandler::Result(Collection, true, MatchValue.Index));
		}
	}
	else if (Collection->ScalarParameters[MatchValue.Index].DefaultValue == Scalar)
	{
		return FUnrealMCPResult::Ok(_MpcHandler::Result(Collection, false, MatchValue.Index));
	}

	return _MpcHandler::Commit(
		Collection,
		Params,
		[&]()
		{
			if (bVector)
			{
				Collection->VectorParameters[MatchValue.Index].DefaultValue = Color;
			}
			else
			{
				Collection->ScalarParameters[MatchValue.Index].DefaultValue = Scalar;
			}
		},
		[&]()
		{
			return _MpcHandler::Result(Collection, bVector, MatchValue.Index);
		});
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleRenameParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString NameText;
	FName Name;
	FString NewText;
	FName NewName;
	if (!_MpcHandler::ReadName(Params, TEXT("name"), FString(), NameText, Name, Code, Error)
		|| !_MpcHandler::ReadName(Params, TEXT("new_name"), FString(), NewText, NewName, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const _MpcHandler::Match MatchValue = _MpcHandler::MatchName(Collection, Name);
	if (MatchValue.Slot == _MpcHandler::Slot::None || MatchValue.Slot == _MpcHandler::Slot::Both)
	{
		return _MpcHandler::MatchError(Collection, MatchValue, NameText);
	}
	if (NewName == Name)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is the same as name"));
	}
	if (_MpcHandler::NameTaken(Collection, NewName))
	{
		return FUnrealMCPResult::Error(TEXT("ParameterExists"), FString::Printf(TEXT("Parameter '%s' already exists"), *NewText));
	}

	const bool bVector = MatchValue.Slot == _MpcHandler::Slot::Vector;
	return _MpcHandler::Commit(
		Collection,
		Params,
		[&]()
		{
			if (bVector)
			{
				Collection->VectorParameters[MatchValue.Index].ParameterName = NewName;
			}
			else
			{
				Collection->ScalarParameters[MatchValue.Index].ParameterName = NewName;
			}
		},
		[&]()
		{
			return _MpcHandler::Result(Collection, bVector, MatchValue.Index);
		});
}

FUnrealMCPResult FUnrealMCPMpcHandler::HandleRemoveParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialParameterCollection* Collection = _MpcHandler::Load(Params, Code, Error);
	if (!Collection)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString NameText;
	FName Name;
	if (!_MpcHandler::ReadName(Params, TEXT("name"), FString(), NameText, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const _MpcHandler::Match MatchValue = _MpcHandler::MatchName(Collection, Name);
	if (MatchValue.Slot == _MpcHandler::Slot::None || MatchValue.Slot == _MpcHandler::Slot::Both)
	{
		return _MpcHandler::MatchError(Collection, MatchValue, NameText);
	}

	const bool bVector = MatchValue.Slot == _MpcHandler::Slot::Vector;
	const FString StoredName = bVector
		? Collection->VectorParameters[MatchValue.Index].ParameterName.ToString()
		: Collection->ScalarParameters[MatchValue.Index].ParameterName.ToString();
	return _MpcHandler::Commit(
		Collection,
		Params,
		[&]()
		{
			if (bVector)
			{
				Collection->VectorParameters.RemoveAt(MatchValue.Index);
			}
			else
			{
				Collection->ScalarParameters.RemoveAt(MatchValue.Index);
			}
		},
		[&]()
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), Collection->GetPathName());
			Payload->SetStringField(TEXT("name"), StoredName);
			Payload->SetStringField(TEXT("type"), bVector ? TEXT("vector") : TEXT("scalar"));
			return Payload;
		});
}
