#include "Handlers/Assets/UnrealMCPDataAssetHandler.h"

#include "Engine/DataAsset.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Utils/UnrealMCPUtils.h"

namespace _DataAssetHandler
{
	UDataAsset* LoadDataAsset(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError)
	{
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("path is required");
			return nullptr;
		}

		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = (OutError.Contains(TEXT("not found")) || OutError.Contains(TEXT("Failed to load")))
				? TEXT("AssetNotFound")
				: TEXT("InvalidPath");
			return nullptr;
		}

		UDataAsset* Asset = Cast<UDataAsset>(Object);
		if (!Asset)
		{
			OutCode = TEXT("NotDataAsset");
			OutError = FString::Printf(TEXT("Asset '%s' is not a Data Asset"), *Object->GetPathName());
			return nullptr;
		}
		return Asset;
	}

	void AddIdentityFields(const TSharedPtr<FJsonObject>& Payload, const UDataAsset* Asset)
	{
		UClass* Class = Asset ? Asset->GetClass() : nullptr;
		UClass* Parent = Class ? Class->GetSuperClass() : nullptr;
		const UPrimaryDataAsset* Primary = Cast<UPrimaryDataAsset>(Asset);
		FString PrimaryType;
		FString PrimaryName;
		if (Primary)
		{
			const FPrimaryAssetId Id = Primary->GetPrimaryAssetId();
			if (Id.IsValid())
			{
				PrimaryType = Id.PrimaryAssetType.ToString();
				PrimaryName = Id.PrimaryAssetName.ToString();
			}
		}

		Payload->SetStringField(TEXT("name"), Asset ? Asset->GetName() : FString());
		Payload->SetStringField(TEXT("path"), Asset ? Asset->GetPathName() : FString());
		Payload->SetStringField(TEXT("class"), Class ? Class->GetPathName() : FString());
		Payload->SetStringField(TEXT("parent_class"), Parent ? Parent->GetPathName() : FString());
		Payload->SetBoolField(TEXT("is_primary"), Primary != nullptr);
		Payload->SetStringField(TEXT("primary_asset_type"), PrimaryType);
		Payload->SetStringField(TEXT("primary_asset_name"), PrimaryName);
	}

	FUnrealMCPResult FailProperty(const FString& Error)
	{
		if (Error.Contains(TEXT("not editable")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotEditable"), Error);
		}
		if (Error.Contains(TEXT("not found")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UClass* ResolveDataAssetClass(const FString& ClassName, FString& OutCode, FString& OutError)
	{
		if (ClassName.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("class is required");
			return nullptr;
		}

		UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, OutError);
		if (!Class)
		{
			OutCode = TEXT("ClassNotFound");
			return nullptr;
		}
		if (!Class->IsChildOf(UDataAsset::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract))
		{
			OutCode = TEXT("InvalidClass");
			OutError = FString::Printf(TEXT("'%s' is not an instantiable Data Asset class"), *Class->GetPathName());
			return nullptr;
		}
		return Class;
	}
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("get_schema")) return HandleGetSchema(Params);
	if (Method == TEXT("get")) return HandleGet(Params);
	if (Method == TEXT("get_property")) return HandleGetProperty(Params);
		if (Method == TEXT("create")) return HandleCreate(Params);
		return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_DataAssetHandler::AddIdentityFields(Payload, Asset);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleGetSchema(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> AllFields = FUnrealMCPUtils::DescribeEditableProperties(Asset->GetClass());
	AllFields.Sort([](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		const TSharedPtr<FJsonObject>* Left = nullptr;
		const TSharedPtr<FJsonObject>* Right = nullptr;
		if (!A.IsValid() || !B.IsValid() || !A->TryGetObject(Left) || !B->TryGetObject(Right)
			|| !Left || !Right)
		{
			return false;
		}
		FString LeftName;
		FString RightName;
		(*Left)->TryGetStringField(TEXT("name"), LeftName);
		(*Right)->TryGetStringField(TEXT("name"), RightName);
		return LeftName < RightName;
	});
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RequestedLimit = 50;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 50, 0, 2000, RequestedLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RequestedLimit <= 0 ? AllFields.Num() : RequestedLimit;
	const int32 Start = FMath::Min(Offset, AllFields.Num());
	const int32 End = FMath::Min(AllFields.Num(), Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Fields;
	Fields.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Fields.Add(AllFields[Index]);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass()->GetPathName());
	Payload->SetArrayField(TEXT("fields"), Fields);
	Payload->SetNumberField(TEXT("fields_total"), AllFields.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Fields.Num());
	Payload->SetBoolField(TEXT("truncated"), End < AllFields.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleGet(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::EditableObjectToJson(Asset, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TArray<FString> AllowedFields;
	AllowedFields.Reserve(Values->Values.Num());
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Values->Values)
	{
		AllowedFields.Add(Pair.Key);
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass()->GetPathName());
	Payload->SetObjectField(TEXT("values"), FUnrealMCPUtils::ProjectObject(Values, Fields));
	Payload->SetNumberField(TEXT("values_total"), AllowedFields.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}

	TSharedPtr<FJsonValue> Value;
	if (!FUnrealMCPUtils::EditablePropertyToJson(Asset, PropertyName, Value, Error))
	{
		return _DataAssetHandler::FailProperty(Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("property"), PropertyName);
	Payload->SetField(TEXT("value"), Value);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::ResolveJsonValues(Params, TEXT("property"), true, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TArray<FString> Applied;
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Asset, Values, Error, &Applied))
	{
		return _DataAssetHandler::FailProperty(Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	TArray<TSharedPtr<FJsonValue>> AppliedJson;
	for (const FString& Name : Applied)
	{
		AppliedJson.Add(MakeShareable(new FJsonValueString(Name)));
	}
	Payload->SetArrayField(TEXT("applied"), AppliedJson);
	return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, false);
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));

	FString Code;
	FString Error;
	UClass* Class = _DataAssetHandler::ResolveDataAssetClass(ClassName, Code, Error);
	if (!Class)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::ResolveJsonValues(Params, TEXT("property"), false, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(Path, Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UDataAsset* Asset = NewObject<UDataAsset>(Package, Class, *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Data Asset"));
	}

	if (Values.IsValid())
	{
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Asset, Values, Error, nullptr))
		{
			FUnrealMCPUtils::DiscardNewAsset(Asset);
			return _DataAssetHandler::FailProperty(Error);
		}
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Asset);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_DataAssetHandler::AddIdentityFields(Payload, Asset);
	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Asset);
	}
	return Saved;
}

FUnrealMCPResult FUnrealMCPDataAssetHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact Data Asset path is required"));
	}

	FString Code;
	FString Error;
	UDataAsset* Asset = _DataAssetHandler::LoadDataAsset(Params, Code, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(Asset);
}
