#include "Handlers/Assets/UnrealMCPStructHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/UserDefinedStruct.h"
#include "Kismet2/StructureEditorUtils.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#include "Utils/UnrealMCPUtils.h"

namespace _StructHandler
{
	struct PreparedField
	{
		FString Name;
		FEdGraphPinType PinType;
		FString DefaultValue;
		bool bHasDefault = false;
	};

	FString StructStatusToString(EUserDefinedStructureStatus Status)
	{
		switch (Status)
		{
		case UDSS_UpToDate: return TEXT("up_to_date");
		case UDSS_Dirty: return TEXT("dirty");
		case UDSS_Error: return TEXT("error");
		case UDSS_Duplicate: return TEXT("duplicate");
		default: return TEXT("unknown");
		}
	}

	TSharedPtr<FJsonObject> FieldToJson(const FStructVariableDescription& Var)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const FEdGraphPinType PinType = Var.ToPinType();
		Json->SetStringField(TEXT("name"), Var.FriendlyName);
		Json->SetStringField(TEXT("internal_name"), Var.VarName.ToString());
		Json->SetStringField(TEXT("guid"), Var.VarGuid.ToString(EGuidFormats::DigitsWithHyphens));
		Json->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(PinType));
		Json->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(PinType));
		if (PinType.ContainerType == EPinContainerType::Map)
		{
			Json->SetStringField(TEXT("value_type"), FUnrealMCPUtils::TerminalTypeToString(PinType.PinValueType));
		}
		Json->SetStringField(TEXT("default_value"), Var.DefaultValue);
		return Json;
	}

	TSharedPtr<FJsonObject> StructToPayload(UUserDefinedStruct* Struct)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Struct->GetPathName());
		Payload->SetStringField(TEXT("name"), Struct->GetName());
		Payload->SetStringField(TEXT("status"), StructStatusToString(Struct->Status));
		if (!Struct->ErrorMessage.IsEmpty())
		{
			Payload->SetStringField(TEXT("error_message"), Struct->ErrorMessage);
		}

		TArray<TSharedPtr<FJsonValue>> Fields;
		for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct))
		{
			Fields.Add(MakeShareable(new FJsonValueObject(FieldToJson(Var))));
		}
		Payload->SetArrayField(TEXT("fields"), Fields);
		Payload->SetNumberField(TEXT("fields_total"), Fields.Num());
		Payload->SetNumberField(TEXT("fields_count"), Fields.Num());
		return Payload;
	}

	bool IsSupportedContainer(const FString& Container)
	{
		if (Container.IsEmpty())
		{
			return true;
		}
		const FString Lower = Container.ToLower();
		return Lower == TEXT("none") || Lower == TEXT("array") || Lower == TEXT("set") || Lower == TEXT("map");
	}

	bool JsonScalarToExportText(const TSharedPtr<FJsonValue>& Value, FString& OutText, FString& OutError)
	{
		if (!Value.IsValid() || Value->IsNull())
		{
			OutText.Reset();
			return true;
		}
		if (Value->Type == EJson::String)
		{
			OutText = Value->AsString();
			return true;
		}
		if (Value->Type == EJson::Boolean)
		{
			OutText = Value->AsBool() ? TEXT("true") : TEXT("false");
			return true;
		}
		if (Value->Type == EJson::Number)
		{
			const double Number = Value->AsNumber();
			const double Rounded = FMath::RoundToDouble(Number);
			if (FMath::IsNearlyEqual(Number, Rounded))
			{
				OutText = FString::Printf(TEXT("%lld"), static_cast<int64>(Rounded));
			}
			else
			{
				OutText = FString::SanitizeFloat(Number);
			}
			return true;
		}

		OutError = TEXT("default_value must be a string, number, or bool. Struct and object defaults use Unreal export text.");
		return false;
	}

	bool PrepareField(const TSharedPtr<FJsonObject>& Object, PreparedField& OutField, FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = TEXT("Each field must be an object");
			return false;
		}

		OutField = PreparedField();
		OutField.Name = FUnrealMCPUtils::GetStringParam(Object, TEXT("name"));
		OutField.Name.TrimStartAndEndInline();
		if (OutField.Name.IsEmpty())
		{
			OutError = TEXT("Field name is required");
			return false;
		}

		const FString TypeName = FUnrealMCPUtils::GetStringParam(Object, TEXT("type"));
		if (TypeName.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Field '%s' is missing type"), *OutField.Name);
			return false;
		}

		const FString Container = FUnrealMCPUtils::GetStringParam(Object, TEXT("container"));
		if (!IsSupportedContainer(Container))
		{
			OutError = FString::Printf(TEXT("Field '%s' has unknown container '%s'"), *OutField.Name, *Container);
			return false;
		}

		const FString ValueType = FUnrealMCPUtils::GetStringParam(Object, TEXT("value_type"));
		if (Container.Equals(TEXT("map"), ESearchCase::IgnoreCase) && ValueType.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Field '%s' is a map and requires value_type"), *OutField.Name);
			return false;
		}

		if (!FUnrealMCPUtils::ParsePinType(TypeName, Container, ValueType, OutField.PinType, OutError))
		{
			return false;
		}

		if (Object->HasField(TEXT("default_value")))
		{
			OutField.bHasDefault = true;
			if (!JsonScalarToExportText(Object->TryGetField(TEXT("default_value")), OutField.DefaultValue, OutError))
			{
				return false;
			}
		}
		return true;
	}

	bool EnsureStructCompiled(UUserDefinedStruct* Struct, FString& OutError)
	{
		FStructureEditorUtils::CompileStructure(Struct);
		if (Struct->Status == UDSS_UpToDate)
		{
			return true;
		}
		OutError = Struct->ErrorMessage.IsEmpty()
			? TEXT("User defined struct failed to compile")
			: Struct->ErrorMessage;
		return false;
	}

	FString FieldNotFoundMessage(UUserDefinedStruct* Struct, const FString& Name);

	bool ApplyDefault(UUserDefinedStruct* Struct, const FGuid& Guid, const FString& FieldName, const FString& DefaultValue, FString& OutError)
	{
		const FStructVariableDescription* Desc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
		if (!Desc)
		{
			OutError = FieldNotFoundMessage(Struct, FieldName);
			return false;
		}
		if (Desc->DefaultValue == DefaultValue)
		{
			return true;
		}
		if (!FStructureEditorUtils::ChangeVariableDefaultValue(Struct, Guid, DefaultValue))
		{
			OutError = FString::Printf(
				TEXT("Default value '%s' is not valid for field '%s'. Use Unreal export text."),
				*DefaultValue,
				*FieldName);
			return false;
		}
		return true;
	}

	bool RenameField(UUserDefinedStruct* Struct, const FGuid& Guid, const FString& NewName, FString& OutError)
	{
		const FStructVariableDescription* Desc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
		if (!Desc)
		{
			OutError = TEXT("Struct field was not found");
			return false;
		}
		if (Desc->FriendlyName == NewName)
		{
			return true;
		}
		if (!FStructureEditorUtils::IsUniqueVariableFriendlyName(Struct, NewName))
		{
			OutError = FString::Printf(TEXT("Field name '%s' already exists"), *NewName);
			return false;
		}
		if (!FStructureEditorUtils::RenameVariable(Struct, Guid, NewName))
		{
			OutError = FString::Printf(TEXT("Failed to rename field to '%s'"), *NewName);
			return false;
		}
		return true;
	}

	bool ConfigureField(UUserDefinedStruct* Struct, const FGuid& Guid, const PreparedField& Field, FString& OutError)
	{
		FStructVariableDescription* Desc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
		if (!Desc)
		{
			OutError = TEXT("Struct field was not found");
			return false;
		}

		FString TypeError;
		if (!FStructureEditorUtils::CanHaveAMemberVariableOfType(Struct, Field.PinType, &TypeError))
		{
			OutError = TypeError.IsEmpty() ? TEXT("Field type is not allowed on a user defined struct") : TypeError;
			return false;
		}

		if (Desc->ToPinType() != Field.PinType)
		{
			if (!FStructureEditorUtils::ChangeVariableType(Struct, Guid, Field.PinType))
			{
				OutError = FString::Printf(TEXT("Failed to set the type of field '%s'"), *Field.Name);
				return false;
			}
		}

		if (!RenameField(Struct, Guid, Field.Name, OutError))
		{
			return false;
		}
		if (Field.bHasDefault && !ApplyDefault(Struct, Guid, Field.Name, Field.DefaultValue, OutError))
		{
			return false;
		}
		return true;
	}

	bool AddPreparedField(UUserDefinedStruct* Struct, const PreparedField& Field, FString& OutError)
	{
		if (!FStructureEditorUtils::IsUniqueVariableFriendlyName(Struct, Field.Name))
		{
			OutError = FString::Printf(TEXT("Field name '%s' already exists"), *Field.Name);
			return false;
		}

		FString TypeError;
		if (!FStructureEditorUtils::CanHaveAMemberVariableOfType(Struct, Field.PinType, &TypeError))
		{
			OutError = TypeError.IsEmpty() ? TEXT("Field type is not allowed on a user defined struct") : TypeError;
			return false;
		}

		const int32 CountBefore = FStructureEditorUtils::GetVarDesc(Struct).Num();
		if (!FStructureEditorUtils::AddVariable(Struct, Field.PinType)
			|| FStructureEditorUtils::GetVarDesc(Struct).Num() != CountBefore + 1)
		{
			OutError = FString::Printf(TEXT("Failed to add field '%s'"), *Field.Name);
			return false;
		}

		const FGuid Guid = FStructureEditorUtils::GetVarDesc(Struct).Last().VarGuid;
		if (!ConfigureField(Struct, Guid, Field, OutError))
		{
			FStructureEditorUtils::RemoveVariable(Struct, Guid);
			return false;
		}
		return true;
	}

	FString FieldNotFoundMessage(UUserDefinedStruct* Struct, const FString& Name)
	{
		TArray<FString> Names;
		for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct))
		{
			Names.Add(Var.FriendlyName.IsEmpty() ? Var.VarName.ToString() : Var.FriendlyName);
		}
		return FString::Printf(TEXT("Field '%s' was not found"), *Name)
			+ FUnrealMCPUtils::SuggestNames(Names, Name);
	}

	bool FindFieldGuid(
		UUserDefinedStruct* Struct,
		const FString& Name,
		FGuid& OutGuid,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr)
	{
		const TArray<FStructVariableDescription>& Vars = FStructureEditorUtils::GetVarDesc(Struct);
		FGuid ParsedGuid;
		if (FGuid::Parse(Name, ParsedGuid) && FStructureEditorUtils::GetVarDescByGuid(Struct, ParsedGuid))
		{
			OutGuid = ParsedGuid;
			return true;
		}

		const FStructVariableDescription* Exact = nullptr;
		TArray<FGuid> CaseInsensitive;
		for (const FStructVariableDescription& Var : Vars)
		{
			const FString InternalName = Var.VarName.ToString();
			if (Var.FriendlyName == Name || InternalName == Name)
			{
				if (Exact && Exact->VarGuid != Var.VarGuid)
				{
					OutError = FString::Printf(TEXT("Field '%s' is ambiguous"), *Name);
					return false;
				}
				Exact = &Var;
			}
			else if (Var.FriendlyName.Equals(Name, ESearchCase::IgnoreCase) || InternalName.Equals(Name, ESearchCase::IgnoreCase))
			{
				CaseInsensitive.Add(Var.VarGuid);
			}
		}

		if (Exact)
		{
			OutGuid = Exact->VarGuid;
			return true;
		}
		if (CaseInsensitive.Num() == 1)
		{
			OutGuid = CaseInsensitive[0];
			return true;
		}
		if (CaseInsensitive.Num() > 1)
		{
			OutError = FString::Printf(TEXT("Field '%s' is ambiguous"), *Name);
			return false;
		}

		if (OutCandidates)
		{
			TArray<FString> Names;
			for (const FStructVariableDescription& Var : Vars)
			{
				Names.Add(Var.FriendlyName.IsEmpty() ? Var.VarName.ToString() : Var.FriendlyName);
			}
			*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, Name);
		}
		OutError = FieldNotFoundMessage(Struct, Name);
		return false;
	}
}

FUnrealMCPResult FUnrealMCPStructHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get")) return HandleGet(Params);
	if (Method == TEXT("add_field")) return HandleAddField(Params);
	if (Method == TEXT("remove_field")) return HandleRemoveField(Params);
	if (Method == TEXT("set_field")) return HandleSetField(Params);
		return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UUserDefinedStruct* FUnrealMCPStructHandler::LoadStruct(const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		OutError = TEXT("Exact struct asset path is required");
		return nullptr;
	}
	return FUnrealMCPUtils::LoadAssetOfClass<UUserDefinedStruct>(Path, OutError);
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	const TArray<TSharedPtr<FJsonValue>>* FieldValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("fields"), FieldValues) || FieldValues == nullptr || FieldValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fields must be a non-empty array"));
	}

	FString Error;
	TArray<_StructHandler::PreparedField> Prepared;
	TSet<FString> Names;
	Prepared.Reserve(FieldValues->Num());
	for (const TSharedPtr<FJsonValue>& FieldValue : *FieldValues)
	{
		if (!FieldValue.IsValid() || FieldValue->Type != EJson::Object)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Each field must be an object"));
		}

		_StructHandler::PreparedField Field;
		if (!_StructHandler::PrepareField(FieldValue->AsObject(), Field, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
		}
		if (Names.Contains(Field.Name))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Duplicate field name '%s'"), *Field.Name));
		}
		Names.Add(Field.Name);
		Prepared.Add(Field);
	}

	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}
	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("AlreadyExists"), FString::Printf(TEXT("Package already exists: %s"), *Parsed.PackageName));
	}
	if (!FStructureEditorUtils::UserDefinedStructEnabled())
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("User defined structs are disabled"));
	}

	UPackage* Package = CreatePackage(*Parsed.PackageName);
	if (!Package)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create package"));
	}

	UUserDefinedStruct* Struct = FStructureEditorUtils::CreateUserDefinedStruct(
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional);
	if (!Struct || FStructureEditorUtils::GetVarDesc(Struct).Num() < 1)
	{
		FUnrealMCPUtils::DiscardNewAsset(Struct);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("FStructureEditorUtils::CreateUserDefinedStruct failed"));
	}

	const FGuid FirstGuid = FStructureEditorUtils::GetVarDesc(Struct)[0].VarGuid;
	if (!_StructHandler::ConfigureField(Struct, FirstGuid, Prepared[0], Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Struct);
		return FUnrealMCPResult::Error(TEXT("AddFieldFailed"), Error);
	}

	for (int32 Index = 1; Index < Prepared.Num(); ++Index)
	{
		if (!_StructHandler::AddPreparedField(Struct, Prepared[Index], Error))
		{
			FUnrealMCPUtils::DiscardNewAsset(Struct);
			return FUnrealMCPResult::Error(TEXT("AddFieldFailed"), Error);
		}
	}

	if (!_StructHandler::EnsureStructCompiled(Struct, Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Struct);
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}

	FAssetRegistryModule::AssetCreated(Struct);
	return FUnrealMCPUtils::FinishAssetWrite(Struct, Params, _StructHandler::StructToPayload(Struct), true);
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleGet(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedStruct* Struct = LoadStruct(Params, Error);
	if (!Struct)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	return FUnrealMCPResult::Ok(_StructHandler::StructToPayload(Struct));
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleAddField(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedStruct* Struct = LoadStruct(Params, Error);
	if (!Struct)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}

	_StructHandler::PreparedField Field;
	if (!_StructHandler::PrepareField(Params, Field, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Struct->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_StructHandler::AddPreparedField(Struct, Field, Error))
	{
		return FUnrealMCPResult::Error(TEXT("AddFieldFailed"), Error);
	}
	if (!_StructHandler::EnsureStructCompiled(Struct, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Struct, Params, _StructHandler::StructToPayload(Struct));
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleRemoveField(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedStruct* Struct = LoadStruct(Params, Error);
	if (!Struct)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (FStructureEditorUtils::GetVarDesc(Struct).Num() <= 1)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFieldFailed"), TEXT("A user defined struct cannot be empty"));
	}

	FGuid Guid;
	TArray<FString> Candidates;
	if (!_StructHandler::FindFieldGuid(Struct, Name, Guid, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			TEXT("FieldNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("field"), Name, Candidates));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Struct->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FStructureEditorUtils::RemoveVariable(Struct, Guid))
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFieldFailed"), FString::Printf(TEXT("Failed to remove field '%s'"), *Name));
	}
	if (!_StructHandler::EnsureStructCompiled(Struct, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Struct, Params, _StructHandler::StructToPayload(Struct));
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleSetField(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedStruct* Struct = LoadStruct(Params, Error);
	if (!Struct)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	NewName.TrimStartAndEndInline();
	const FString TypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	const bool bHasDefault = Params->HasField(TEXT("default_value"));
	if (NewName.IsEmpty() && TypeName.IsEmpty() && !bHasDefault)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name, type, or default_value is required"));
	}

	FGuid Guid;
	TArray<FString> Candidates;
	if (!_StructHandler::FindFieldGuid(Struct, Name, Guid, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			TEXT("FieldNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("field"), Name, Candidates));
	}

	_StructHandler::PreparedField TypeChange;
	const bool bChangeType = !TypeName.IsEmpty();
	if (bChangeType)
	{
		TSharedPtr<FJsonObject> TypeObject = MakeShared<FJsonObject>();
		TypeObject->SetStringField(TEXT("name"), NewName.IsEmpty() ? Name : NewName);
		TypeObject->SetStringField(TEXT("type"), TypeName);
		TypeObject->SetStringField(TEXT("container"), FUnrealMCPUtils::GetStringParam(Params, TEXT("container")));
		TypeObject->SetStringField(TEXT("value_type"), FUnrealMCPUtils::GetStringParam(Params, TEXT("value_type")));
		if (!_StructHandler::PrepareField(TypeObject, TypeChange, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
		}
		FString TypeError;
		if (!FStructureEditorUtils::CanHaveAMemberVariableOfType(Struct, TypeChange.PinType, &TypeError))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidType"),
				TypeError.IsEmpty() ? TEXT("Field type is not allowed on a user defined struct") : TypeError);
		}
	}

	if (!NewName.IsEmpty())
	{
		const FStructVariableDescription* Desc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
		if (Desc && Desc->FriendlyName != NewName && !FStructureEditorUtils::IsUniqueVariableFriendlyName(Struct, NewName))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Field name '%s' already exists"), *NewName));
		}
	}

	FString DefaultValue;
	if (bHasDefault && !_StructHandler::JsonScalarToExportText(Params->TryGetField(TEXT("default_value")), DefaultValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Struct->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bChangeType)
	{
		const FStructVariableDescription* Desc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
		if (Desc && Desc->ToPinType() != TypeChange.PinType)
		{
			if (!FStructureEditorUtils::ChangeVariableType(Struct, Guid, TypeChange.PinType))
			{
				return FUnrealMCPResult::Error(TEXT("SetFieldFailed"), FString::Printf(TEXT("Failed to change the type of field '%s'"), *Name));
			}
		}
	}

	if (!NewName.IsEmpty() && !_StructHandler::RenameField(Struct, Guid, NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("SetFieldFailed"), Error);
	}

	const FString DefaultFieldName = NewName.IsEmpty() ? Name : NewName;
	if (bHasDefault && !_StructHandler::ApplyDefault(Struct, Guid, DefaultFieldName, DefaultValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("SetFieldFailed"), Error);
	}

	if (!_StructHandler::EnsureStructCompiled(Struct, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Struct, Params, _StructHandler::StructToPayload(Struct));
}

FUnrealMCPResult FUnrealMCPStructHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedStruct* Struct = LoadStruct(Params, Error);
	if (!Struct)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(Struct);
}
