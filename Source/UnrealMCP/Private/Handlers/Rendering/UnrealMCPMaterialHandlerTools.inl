// Split from UnrealMCPMaterialHandler.cpp. Method definitions for Tools; helpers live in the main translation unit.

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleListFunctionInputs(const TSharedPtr<FJsonObject>& Params) const
{
	FString LoadError;
	UObject* Asset = LoadObjectAsset(Params, LoadError);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError);
	}
	UMaterialFunction* Function = Cast<UMaterialFunction>(Asset);
	if (!Function)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotMaterialFunction"),
			FString::Printf(TEXT("Asset '%s' is not a Material Function"), *Asset->GetPathName()));
	}

	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}

	TArray<TSharedPtr<FJsonValue>> Inputs;
	int32 Total = 0;
	for (UMaterialExpression* Expression : Function->FunctionExpressions)
	{
		UMaterialExpressionFunctionInput* Input = Cast<UMaterialExpressionFunctionInput>(Expression);
		if (!Input || Input->InputName.IsNone())
		{
			continue;
		}
		if (Total >= Offset && (Limit == 0 || Inputs.Num() < Limit))
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Input->InputName.ToString());
			Row->SetStringField(TEXT("type"), _MaterialHandler::FunctionInputTypeName(Input->InputType));
			Row->SetNumberField(TEXT("sort_priority"), Input->SortPriority);
			Row->SetBoolField(TEXT("use_preview_value_as_default"), Input->bUsePreviewValueAsDefault != 0);
			TSharedPtr<FJsonObject> Preview = MakeShared<FJsonObject>();
			Preview->SetNumberField(TEXT("x"), Input->PreviewValue.X);
			Preview->SetNumberField(TEXT("y"), Input->PreviewValue.Y);
			Preview->SetNumberField(TEXT("z"), Input->PreviewValue.Z);
			Preview->SetNumberField(TEXT("w"), Input->PreviewValue.W);
			Row->SetObjectField(TEXT("preview_value"), Preview);
			Inputs.Add(MakeShared<FJsonValueObject>(Row));
		}
		++Total;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Function->GetName());
	Payload->SetStringField(TEXT("path"), Function->GetPathName());
	Payload->SetStringField(TEXT("description"), Function->Description);
	Payload->SetArrayField(TEXT("inputs"), Inputs);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Inputs.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Inputs.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

// Split from UnrealMCPMaterialHandler.cpp. Method definitions only; helpers stay in the main translation unit.

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UMaterial* Material = Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Material)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Material"));
	}
	FUnrealMCPUtils::RegisterCreatedAsset(Material);
	return _MaterialHandler::FinishNew(Material, Params, _MaterialHandler::InfoJson(Material));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleCreateInstance(const TSharedPtr<FJsonObject>& Params) const
{
	const FString ParentPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	if (ParentPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent is required"));
	}

	FString Error;
	UObject* ParentAsset = FUnrealMCPUtils::LoadAsset(ParentPath, Error);
	UMaterialInterface* Parent = Cast<UMaterialInterface>(ParentAsset);
	if (!Parent || (!Parent->IsA(UMaterial::StaticClass()) && !Parent->IsA(UMaterialInstanceConstant::StaticClass())))
	{
		return FUnrealMCPResult::Error(
			ParentAsset ? TEXT("NotMaterial") : TEXT("AssetNotFound"),
			ParentAsset ? FString::Printf(TEXT("Parent '%s' is not a Material or Material Instance Constant"), *ParentAsset->GetPathName()) : Error);
	}

	FString Code;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
	Factory->InitialParent = Parent;
	UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Factory->FactoryCreateNew(
		UMaterialInstanceConstant::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Instance)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Material Instance"));
	}
	if (Instance->Parent != Parent)
	{
		UMaterialEditingLibrary::SetMaterialInstanceParent(Instance, Parent);
	}
	FUnrealMCPUtils::RegisterCreatedAsset(Instance);
	return _MaterialHandler::FinishNew(Instance, Params, _MaterialHandler::InfoJson(Instance));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleCreateFunction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UMaterialFunctionFactoryNew* Factory = NewObject<UMaterialFunctionFactoryNew>();
	UMaterialFunction* Function = Cast<UMaterialFunction>(Factory->FactoryCreateNew(
		UMaterialFunction::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Function)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Material Function"));
	}
	FUnrealMCPUtils::RegisterCreatedAsset(Function);
	return _MaterialHandler::FinishNew(Function, Params, _MaterialHandler::InfoJson(Function));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	if (!Asset->IsA(UMaterial::StaticClass()) && !Asset->IsA(UMaterialInstanceConstant::StaticClass()) && !Asset->IsA(UMaterialFunction::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotMaterial"),
			FString::Printf(TEXT("Asset '%s' is not a Material, Material Instance Constant, or Material Function"), *Asset->GetPathName()));
	}
	return FUnrealMCPResult::Ok(_MaterialHandler::InfoJson(Asset));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UMaterial* Material = Cast<UMaterial>(Asset);
	UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Asset);
	if (!Material && !Instance)
	{
		return FUnrealMCPResult::Error(TEXT("NotMaterial"), FString::Printf(TEXT("Asset '%s' is not a Material"), *Asset->GetPathName()));
	}
	FString DisallowedKey;
	if (Instance && _MaterialHandler::DisallowedInstanceSetting(Params, DisallowedKey))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("Material instance settings do not accept '%s'"), *DisallowedKey));
	}

	TSet<FString> Clears;
	if (!_MaterialHandler::ReadClears(Params, Instance != nullptr, Clears, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_MaterialHandler::PhysEdit Phys;
	if (!_MaterialHandler::ReadPhysEdit(Params, Phys, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_MaterialHandler::CommonEdit Common;
	if (!_MaterialHandler::ReadCommonEdit(Params, Instance != nullptr, Clears, Common, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_MaterialHandler::MaterialSettings Settings;
	if (Material && !_MaterialHandler::ReadMaterialSettings(Params, Material, Settings, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_MaterialHandler::BaseEdit Base;
	if (Instance && !_MaterialHandler::ReadBaseEdit(Params, Clears, Base, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Phys.HasAny() && !Common.HasAny() && !Settings.bAny && !Base.HasAny())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("No material settings were provided"));
	}
	if (Settings.bShading
		&& !_MaterialHandler::ShadingModelSupported(static_cast<EMaterialShadingModel>(Settings.Shading)))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("shading_model is not supported by this material"));
	}
	FUnrealMCPCheckoutGuard CheckoutGuard;
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (Material)
	{
		// Settings are the only part that can still fail, so apply them before touching anything else.
		if (!_MaterialHandler::ApplyMaterialSettings(Material, Settings, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		_MaterialHandler::ApplyPhysEdit(Material->PhysMaterial, Material->PhysMaterialMask, Material->PhysicalMaterialMap, Phys);
		_MaterialHandler::ApplyCommonEdit(Material, nullptr, Common);
		Material->PreEditChange(nullptr);
		Material->PostEditChange();
	}
	else
	{
		_MaterialHandler::ApplyPhysEdit(Instance->PhysMaterial, Instance->PhysMaterialMask, Instance->PhysicalMaterialMap, Phys);
		_MaterialHandler::ApplyCommonEdit(Instance, Instance, Common);
		_MaterialHandler::ApplyBaseEdit(Instance, Base);
		Instance->PreEditChange(nullptr);
		Instance->PostEditChange();
	}
	FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Asset, Params, _MaterialHandler::InfoJson(Asset));
	if (Result.bOk)
	{
		CheckoutGuard.Commit();
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetFunctionSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UMaterialFunction* Function = Cast<UMaterialFunction>(Asset);
	if (!Function)
	{
		return FUnrealMCPResult::Error(TEXT("NotMaterialFunction"), FString::Printf(TEXT("Asset '%s' is not a Material Function"), *Asset->GetPathName()));
	}

	bool bDescription = false;
	FString Description;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("description"), bDescription, Description, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bExpose = false;
	bool bExposeValue = false;
	bool bPrefix = false;
	bool bPrefixValue = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("expose_to_library"), bExpose, bExposeValue, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("prefix_parameter_names"), bPrefix, bPrefixValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Categories = nullptr;
	const bool bHasCategories = Params->HasField(TEXT("library_categories"));
	if (bHasCategories && (!Params->TryGetArrayField(TEXT("library_categories"), Categories) || !Categories))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("library_categories must be an array of strings"));
	}
	TArray<FString> CategoryNames;
	if (bHasCategories)
	{
		for (const TSharedPtr<FJsonValue>& Category : *Categories)
		{
			if (!Category.IsValid() || Category->Type != EJson::String)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("library_categories must be an array of strings"));
			}
			CategoryNames.Add(Category->AsString());
		}
	}
	if (!bDescription && !bExpose && !bPrefix && !bHasCategories)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("No function settings were provided"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Function, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bDescription)
	{
		Function->Description = Description;
	}
	if (bExpose)
	{
		Function->bExposeToLibrary = bExposeValue;
	}
	if (bPrefix)
	{
		Function->bPrefixParameterNames = bPrefixValue;
	}
	if (bHasCategories)
	{
		Function->LibraryCategoriesText.Reset();
		for (const FString& Category : CategoryNames)
		{
			Function->LibraryCategoriesText.Add(FText::FromString(Category));
		}
	}
	Function->PreEditChange(nullptr);
	Function->PostEditChange();
	return _MaterialHandler::FinishExisting(Function, Params, _MaterialHandler::InfoJson(Function));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleRecompile(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	if (!Asset->IsA(UMaterial::StaticClass()) && !Asset->IsA(UMaterialInstanceConstant::StaticClass()) && !Asset->IsA(UMaterialFunction::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotMaterial"),
			FString::Printf(TEXT("Asset '%s' is not a Material, Material Instance Constant, or Material Function"), *Asset->GetPathName()));
	}

	UPackage* Package = Asset->GetOutermost();
	const bool bWasDirty = Package && Package->IsDirty();
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	const FString InfoBefore = FUnrealMCPUtils::JsonToString(_MaterialHandler::InfoJson(Asset));
	_MaterialHandler::CompileAsset(Asset, true);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::InfoJson(Asset);
	const bool bChanged = bWasDirty || FUnrealMCPUtils::JsonToString(Payload) != InfoBefore;
	_MaterialHandler::AppendCompileErrors(Payload, Asset, true);
	Payload->SetBoolField(TEXT("changed"), bChanged);
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), false);
	if (!bChanged)
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
		}
		Payload->SetBoolField(TEXT("dirty"), Package && Package->IsDirty());
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutAndSave(Asset, bSave, Error))
	{
		return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
	}
	Payload->SetBoolField(TEXT("saved"), bSave);
	Payload->SetBoolField(TEXT("dirty"), Package && Package->IsDirty());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleListParameters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	static const TArray<FString> ParameterFields = {
		TEXT("name"),
		TEXT("type"),
		TEXT("value"),
		TEXT("overridden"),
		TEXT("source"),
		TEXT("group"),
		TEXT("description"),
		TEXT("sort_priority"),
		TEXT("expression_id"),
		TEXT("slider_min"),
		TEXT("slider_max"),
		TEXT("channel_mask"),
	};
	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (bHasFields)
	{
		if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("fields"), ParameterFields, Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
	}
	else
	{
		Fields.bAll = false;
		Fields.Fields.Add(TEXT("name"));
		Fields.Fields.Add(TEXT("type"));
		Fields.Fields.Add(TEXT("value"));
	}
	int32 Total = 0;
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ParameterListJson(
		Material, Offset, Limit, &Total, &Fields);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	const int32 PageCount = FMath::Max(0, FMath::Min(Total - EffectiveOffset, Limit > 0 ? Limit : Total));
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), PageCount);
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + PageCount < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetScalar(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::Scalar, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const float Value = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("value"), 0.0));
	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		Instance->SetScalarParameterValueEditorOnly(Info, Value);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetScalarParameterValueEditorOnly(Name, Value))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::Scalar, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::Scalar, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetVector(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FLinearColor Value;
	if (!_MaterialHandler::ReadLinearColor(Params, Value, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::Vector, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		Instance->SetVectorParameterValueEditorOnly(Info, Value);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetVectorParameterValueEditorOnly(Name, Value))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::Vector, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::Vector, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetTexture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString TexturePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("value"));
	if (TexturePath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value texture path is required"));
	}
	UObject* TextureAsset = FUnrealMCPUtils::LoadAsset(TexturePath, Error);
	UTexture* Texture = Cast<UTexture>(TextureAsset);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(
			TextureAsset ? TEXT("InvalidTexture") : TEXT("AssetNotFound"),
			TextureAsset ? FString::Printf(TEXT("Asset '%s' is not a Texture"), *TextureAsset->GetPathName()) : Error);
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::Texture, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		Instance->SetTextureParameterValueEditorOnly(Info, Texture);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetTextureParameterValueEditorOnly(Name, Texture))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::Texture, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::Texture, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetStaticSwitch(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::StaticSwitch, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	const bool bValue = FUnrealMCPUtils::GetBoolParam(Params, TEXT("value"), false);
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		bool bCurrent = false;
		FGuid ExpressionGuid = Guid;
		Instance->GetStaticSwitchParameterValue(FHashedMaterialParameterInfo(Info), bCurrent, ExpressionGuid, false, true);
		FStaticParameterSet Parameters = Instance->GetStaticParameters();
		bool bFound = false;
		for (FStaticSwitchParameter& Parameter : Parameters.StaticSwitchParameters)
		{
			if (Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter)
			{
				Parameter.Value = bValue;
				Parameter.bOverride = true;
				Parameter.ExpressionGUID = ExpressionGuid;
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			Parameters.StaticSwitchParameters.Add(FStaticSwitchParameter(Info, bValue, true, ExpressionGuid));
		}
		Instance->UpdateStaticPermutation(Parameters);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		bool bCurrent = false;
		FGuid ExpressionGuid = Guid;
		Base->GetStaticSwitchParameterDefaultValue(FHashedMaterialParameterInfo(Info), bCurrent, ExpressionGuid);
		if (!Base->SetStaticSwitchParameterValueEditorOnly(Name, bValue, ExpressionGuid))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::StaticSwitch, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::StaticSwitch, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetStaticComponentMask(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const TSharedPtr<FJsonObject> Value = FUnrealMCPUtils::GetObjectParam(Params, TEXT("value"));
	if (!Params->HasField(TEXT("value")) || !Value.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value must be an object with r, g, b, or a"));
	}
	bool bHasR = false;
	bool bHasG = false;
	bool bHasB = false;
	bool bHasA = false;
	bool bRValue = false;
	bool bGValue = false;
	bool bBValue = false;
	bool bAValue = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Value, TEXT("r"), bHasR, bRValue, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Value, TEXT("g"), bHasG, bGValue, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Value, TEXT("b"), bHasB, bBValue, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Value, TEXT("a"), bHasA, bAValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasR && !bHasG && !bHasB && !bHasA)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value requires at least one of r, g, b, a"));
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::StaticComponentMask, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	bool bR = false;
	bool bG = false;
	bool bB = false;
	bool bA = false;
	FGuid ExpressionGuid = Guid;
	Material->GetStaticComponentMaskParameterValue(FHashedMaterialParameterInfo(Info), bR, bG, bB, bA, ExpressionGuid, false, true);
	if (bHasR)
	{
		bR = bRValue;
	}
	if (bHasG)
	{
		bG = bGValue;
	}
	if (bHasB)
	{
		bB = bBValue;
	}
	if (bHasA)
	{
		bA = bAValue;
	}

	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		FStaticParameterSet Parameters = Instance->GetStaticParameters();
		bool bFound = false;
		for (FStaticComponentMaskParameter& Parameter : Parameters.StaticComponentMaskParameters)
		{
			if (Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter)
			{
				Parameter.R = bR;
				Parameter.G = bG;
				Parameter.B = bB;
				Parameter.A = bA;
				Parameter.bOverride = true;
				Parameter.ExpressionGUID = ExpressionGuid;
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			Parameters.StaticComponentMaskParameters.Add(FStaticComponentMaskParameter(Info, bR, bG, bB, bA, true, ExpressionGuid));
		}
		Instance->UpdateStaticPermutation(Parameters);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetStaticComponentMaskParameterValueEditorOnly(Name, bR, bG, bB, bA, ExpressionGuid))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::StaticComponentMask, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::StaticComponentMask, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetFont(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString FontPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("font"));
	if (FontPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("font is required"));
	}
	bool bPage = false;
	int32 Page = 0;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("page"), bPage, Page, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Page < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("page must be >= 0"));
	}
	UObject* FontAsset = FUnrealMCPUtils::LoadAsset(FontPath, Error);
	UFont* Font = Cast<UFont>(FontAsset);
	if (!Font)
	{
		return FUnrealMCPResult::Error(
			FontAsset ? TEXT("NotFont") : TEXT("AssetNotFound"),
			FontAsset ? FString::Printf(TEXT("Asset '%s' is not a Font"), *FontAsset->GetPathName()) : Error);
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::Font, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		Instance->SetFontParameterValueEditorOnly(Info, Font, Page);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetFontParameterValueEditorOnly(Name, Font, Page))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::Font, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::Font, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetRuntimeVirtualTexture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString TexturePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("value"));
	if (TexturePath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value runtime virtual texture path is required"));
	}
	UObject* TextureAsset = FUnrealMCPUtils::LoadAsset(TexturePath, Error);
	URuntimeVirtualTexture* Texture = Cast<URuntimeVirtualTexture>(TextureAsset);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(
			TextureAsset ? TEXT("NotRuntimeVirtualTexture") : TEXT("AssetNotFound"),
			TextureAsset ? FString::Printf(TEXT("Asset '%s' is not a Runtime Virtual Texture"), *TextureAsset->GetPathName()) : Error);
	}
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameter(Material, Name, _MaterialHandler::ParameterKind::RuntimeVirtualTexture, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Material))
	{
		Instance->SetRuntimeVirtualTextureParameterValueEditorOnly(Info, Texture);
	}
	else if (UMaterial* Base = Cast<UMaterial>(Material))
	{
		if (!Base->SetRuntimeVirtualTextureParameterValueEditorOnly(Name, Texture))
		{
			return _MaterialHandler::ParameterDefinedElsewhereError(Base, _MaterialHandler::ParameterKind::RuntimeVirtualTexture, Name);
		}
	}
	return _MaterialHandler::FinishExisting(Material, Params, _MaterialHandler::ParameterJson(Material, _MaterialHandler::ParameterKind::RuntimeVirtualTexture, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleGetStatistics(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInterface* Material = LoadMaterialInterface(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FMaterialStatistics Stats = UMaterialEditingLibrary::GetStatistics(Material);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Material->GetPathName());
	Payload->SetNumberField(TEXT("vertex_shader_instructions"), Stats.NumVertexShaderInstructions);
	Payload->SetNumberField(TEXT("pixel_shader_instructions"), Stats.NumPixelShaderInstructions);
	Payload->SetNumberField(TEXT("samplers"), Stats.NumSamplers);
	Payload->SetNumberField(TEXT("vertex_texture_samples"), Stats.NumVertexTextureSamples);
	Payload->SetNumberField(TEXT("pixel_texture_samples"), Stats.NumPixelTextureSamples);
	Payload->SetNumberField(TEXT("virtual_texture_samples"), Stats.NumVirtualTextureSamples);
	Payload->SetNumberField(TEXT("uv_scalars"), Stats.NumUVScalars);
	Payload->SetNumberField(TEXT("interpolator_scalars"), Stats.NumInterpolatorScalars);
	TArray<UTexture*> Textures;
	Material->GetUsedTextures(Textures, EMaterialQualityLevel::Num, true, ERHIFeatureLevel::SM5, true);
	TArray<TSharedPtr<FJsonValue>> TexturePaths;
	TSet<FString> SeenTextures;
	for (UTexture* Texture : Textures)
	{
		if (!Texture)
		{
			continue;
		}
		const FString Path = Texture->GetPathName();
		if (SeenTextures.Contains(Path))
		{
			continue;
		}
		SeenTextures.Add(Path);
		TexturePaths.Add(MakeShared<FJsonValueString>(Path));
	}
	Payload->SetArrayField(TEXT("textures"), TexturePaths);
	_MaterialHandler::AppendCompileErrors(Payload, Material, true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleClearParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInstanceConstant* Instance = LoadInstance(Params, Code, Error);
	if (!Instance)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FName Name = _MaterialHandler::RequiredName(Params, Error);
	if (Name.IsNone())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_MaterialHandler::ParameterKind Kind = _MaterialHandler::ParameterKind::Scalar;
	FMaterialParameterInfo Info;
	FGuid Guid;
	TArray<FString> Candidates;
	if (!_MaterialHandler::FindGlobalParameterAnyKind(Instance, Name, Kind, Info, Guid, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("parameter"), Name.ToString(), Candidates));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Instance, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (Kind == _MaterialHandler::ParameterKind::Scalar)
	{
		Instance->ScalarParameterValues.RemoveAll([Name](const FScalarParameterValue& Parameter)
		{
			return Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter;
		});
	}
	else if (Kind == _MaterialHandler::ParameterKind::Vector)
	{
		Instance->VectorParameterValues.RemoveAll([Name](const FVectorParameterValue& Parameter)
		{
			return Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter;
		});
	}
	else if (Kind == _MaterialHandler::ParameterKind::Texture)
	{
		Instance->TextureParameterValues.RemoveAll([Name](const FTextureParameterValue& Parameter)
		{
			return Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter;
		});
	}
	else if (Kind == _MaterialHandler::ParameterKind::StaticComponentMask)
	{
		_MaterialHandler::ClearStaticComponentMaskOverride(Instance, Name);
	}
	else if (Kind == _MaterialHandler::ParameterKind::Font)
	{
		Instance->FontParameterValues.RemoveAll([Name](const FFontParameterValue& Parameter)
		{
			return Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter;
		});
	}
	else if (Kind == _MaterialHandler::ParameterKind::RuntimeVirtualTexture)
	{
		Instance->RuntimeVirtualTextureParameterValues.RemoveAll([Name](const FRuntimeVirtualTextureParameterValue& Parameter)
		{
			return Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter;
		});
	}
	else
	{
		_MaterialHandler::ClearStaticSwitchOverride(Instance, Name);
	}
	return _MaterialHandler::FinishExisting(Instance, Params, _MaterialHandler::ParameterJson(Instance, Kind, Info, Guid));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleClearParameters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInstanceConstant* Instance = LoadInstance(Params, Code, Error);
	if (!Instance)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Instance, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UMaterialEditingLibrary::ClearAllMaterialInstanceParameters(Instance);
	_MaterialHandler::ClearAllStaticSwitchOverrides(Instance);
	return _MaterialHandler::FinishExisting(Instance, Params, _MaterialHandler::InfoJson(Instance));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetParent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterialInstanceConstant* Instance = LoadInstance(Params, Code, Error);
	if (!Instance)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString ParentPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	if (ParentPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent is required"));
	}
	UObject* ParentAsset = FUnrealMCPUtils::LoadAsset(ParentPath, Error);
	UMaterialInterface* Parent = Cast<UMaterialInterface>(ParentAsset);
	if (!Parent || (!Parent->IsA(UMaterial::StaticClass()) && !Parent->IsA(UMaterialInstanceConstant::StaticClass())))
	{
		return FUnrealMCPResult::Error(
			ParentAsset ? TEXT("NotMaterial") : TEXT("AssetNotFound"),
			ParentAsset ? FString::Printf(TEXT("Parent '%s' is not a Material or Material Instance Constant"), *ParentAsset->GetPathName()) : Error);
	}
	for (UMaterialInterface* Walk = Parent; Walk; )
	{
		if (Walk == Instance)
		{
			return FUnrealMCPResult::Error(TEXT("CircularParent"), TEXT("Parent chain would include this Material Instance"));
		}
		if (UMaterialInstance* ParentInstance = Cast<UMaterialInstance>(Walk))
		{
			Walk = ParentInstance->Parent;
		}
		else
		{
			break;
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Instance, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UMaterialEditingLibrary::SetMaterialInstanceParent(Instance, Parent);
	return _MaterialHandler::FinishExisting(Instance, Params, _MaterialHandler::InfoJson(Instance));
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleListExpressions(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<UMaterialExpression*> Listed;
	if (const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function))
	{
		for (UMaterialExpression* Expression : *List)
		{
			if (Expression)
			{
				Listed.Add(Expression);
			}
		}
	}
	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 200, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 End = Limit > 0 ? FMath::Min(Listed.Num(), Offset + Limit) : Listed.Num();

	TArray<TSharedPtr<FJsonValue>> Expressions;
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Expressions.Add(MakeShared<FJsonValueObject>(_MaterialHandler::ExpressionToJson(Listed[Index], false)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetArrayField(TEXT("expressions"), Expressions);
	Payload->SetNumberField(TEXT("total"), Listed.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Expressions.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Listed.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleGetExpression(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function);
	TSharedPtr<FJsonObject> Details;
	UMaterialExpression* Expression = _MaterialHandler::FindExpression(List ? *List : TArray<UMaterialExpression*>(), FUnrealMCPUtils::GetStringParam(Params, TEXT("expression")), Error, &Details);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, Details);
	}
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ExpressionToJson(Expression, true);
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleAddExpression(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UClass* ExpressionClass = _MaterialHandler::ResolveExpressionClass(FUnrealMCPUtils::GetStringParam(Params, TEXT("class")), Error);
	if (!ExpressionClass)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error);
	}

	UObject* SelectedAsset = nullptr;
	const FString AssetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("asset"));
	if (!AssetPath.IsEmpty())
	{
		const bool bTexture = ExpressionClass->IsChildOf(UMaterialExpressionTextureBase::StaticClass());
		const bool bFunctionCall = ExpressionClass->IsChildOf(UMaterialExpressionMaterialFunctionCall::StaticClass());
		const bool bCollection = ExpressionClass->IsChildOf(UMaterialExpressionCollectionParameter::StaticClass());
		if (!bTexture && !bFunctionCall && !bCollection)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("This expression class does not take an asset"));
		}
		SelectedAsset = FUnrealMCPUtils::LoadAsset(AssetPath, Error);
		if (!SelectedAsset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
		if (bTexture && !SelectedAsset->IsA(UTexture::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidTexture"), FString::Printf(TEXT("Asset '%s' is not a Texture"), *SelectedAsset->GetPathName()));
		}
		if (bFunctionCall && !SelectedAsset->IsA(UMaterialFunction::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("NotMaterialFunction"), FString::Printf(TEXT("Asset '%s' is not a Material Function"), *SelectedAsset->GetPathName()));
		}
		if (bCollection && !SelectedAsset->IsA(UMaterialParameterCollection::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidAsset"), FString::Printf(TEXT("Asset '%s' is not a Material Parameter Collection"), *SelectedAsset->GetPathName()));
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const int32 X = FUnrealMCPUtils::GetIntParam(Params, TEXT("x"), 0);
	const int32 Y = FUnrealMCPUtils::GetIntParam(Params, TEXT("y"), 0);
	UMaterialExpression* Expression = UMaterialEditingLibrary::CreateMaterialExpressionEx(Material, Function, ExpressionClass, SelectedAsset, X, Y);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create material expression"));
	}
	_MaterialHandler::RefreshOpenGraph(Material, Function);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ExpressionToJson(Expression, false);
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	return _MaterialHandler::FinishExisting(Asset, Params, Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleRemoveExpression(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Id = FUnrealMCPUtils::GetStringParam(Params, TEXT("expression"));
	const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function);
	TSharedPtr<FJsonObject> Details;
	UMaterialExpression* Expression = _MaterialHandler::FindExpression(List ? *List : TArray<UMaterialExpression*>(), Id, Error, &Details);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, Details);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (Material)
	{
		UMaterialEditingLibrary::DeleteMaterialExpression(Material, Expression);
	}
	else
	{
		UMaterialEditingLibrary::DeleteMaterialExpressionInFunction(Function, Expression);
	}
	_MaterialHandler::RefreshOpenGraph(Material, Function);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("expression"), Id);
	return _MaterialHandler::FinishExisting(Asset, Params, Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleSetExpression(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function);
	TSharedPtr<FJsonObject> Details;
	UMaterialExpression* Expression = _MaterialHandler::FindExpression(List ? *List : TArray<UMaterialExpression*>(), FUnrealMCPUtils::GetStringParam(Params, TEXT("expression")), Error, &Details);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, Details);
	}

	const bool bX = Params->HasField(TEXT("x"));
	const bool bY = Params->HasField(TEXT("y"));
	const bool bDesc = Params->HasField(TEXT("desc"));
	const TSharedPtr<FJsonObject> Properties = FUnrealMCPUtils::GetObjectParam(Params, TEXT("properties"));
	if (Params->HasField(TEXT("properties")) && !Properties.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("properties must be an object"));
	}
	if (!bX && !bY && !bDesc && !Properties.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("No expression changes were provided"));
	}
	if (Properties.IsValid())
	{
		for (const auto& Pair : Properties->Values)
		{
			FProperty* Property = Expression->GetClass()->FindPropertyByName(*Pair.Key);
			if (!Property)
			{
				TArray<FString> PropertyNames;
				for (TFieldIterator<FProperty> It(Expression->GetClass()); It; ++It)
				{
					PropertyNames.Add(It->GetName());
				}
				return FUnrealMCPResult::Error(
					TEXT("UnknownProperty"),
					FString::Printf(TEXT("Property '%s' not found on %s"), *Pair.Key, *Expression->GetClass()->GetName())
						+ FUnrealMCPUtils::SuggestNames(PropertyNames, Pair.Key, 5),
					FUnrealMCPUtils::NotFoundDetails(
						TEXT("property"),
						Pair.Key,
						FUnrealMCPUtils::SuggestNameMatches(PropertyNames, Pair.Key, 5)));
			}
			if (_MaterialHandler::IsBlockedExpressionProperty(Expression, Property))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("Property '%s' cannot be set. Position uses x and y, description uses desc, and connections use material_connect."), *Pair.Key));
			}
		}
	}

	FUnrealMCPCheckoutGuard CheckoutGuard;
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Expression->Modify();
	if (bX)
	{
		Expression->MaterialExpressionEditorX = FUnrealMCPUtils::GetIntParam(Params, TEXT("x"), Expression->MaterialExpressionEditorX);
	}
	if (bY)
	{
		Expression->MaterialExpressionEditorY = FUnrealMCPUtils::GetIntParam(Params, TEXT("y"), Expression->MaterialExpressionEditorY);
	}
	if (bDesc)
	{
		Expression->Desc = FUnrealMCPUtils::GetStringParam(Params, TEXT("desc"));
	}
	if (Properties.IsValid() && !FUnrealMCPUtils::SetObjectPropertiesFromJson(Expression, Properties, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidValue"), Error);
	}
	Expression->PostEditChange();
	_MaterialHandler::RefreshOpenGraph(Material, Function);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ExpressionToJson(Expression, true);
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Asset, Params, Payload);
	if (Result.bOk)
	{
		CheckoutGuard.Commit();
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleConnect(const TSharedPtr<FJsonObject>& Params) const
{
	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	FString Error;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function);
	const TArray<UMaterialExpression*> Empty;
	const TArray<UMaterialExpression*>& Expressions = List ? *List : Empty;
	TSharedPtr<FJsonObject> FromDetails;
	UMaterialExpression* FromExpression = _MaterialHandler::FindExpression(Expressions, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_expression")), Error, &FromDetails);
	if (!FromExpression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, FromDetails);
	}
	TSharedPtr<FJsonObject> ToDetails;
	UMaterialExpression* ToExpression = _MaterialHandler::FindExpression(Expressions, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_expression")), Error, &ToDetails);
	if (!ToExpression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, ToDetails);
	}
	FUnrealMCPCheckoutGuard CheckoutGuard;
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString FromOutput = FUnrealMCPUtils::GetStringParam(Params, TEXT("from_output"));
	const FString ToInput = FUnrealMCPUtils::GetStringParam(Params, TEXT("to_input"));
	if (!UMaterialEditingLibrary::ConnectMaterialExpressions(FromExpression, FromOutput, ToExpression, ToInput))
	{
		return FUnrealMCPResult::Error(
			TEXT("ConnectFailed"),
			FString::Printf(TEXT("Failed to connect '%s' output '%s' to '%s' input '%s'"), *_MaterialHandler::ExpressionId(FromExpression), *FromOutput, *_MaterialHandler::ExpressionId(ToExpression), *ToInput));
	}
	_MaterialHandler::RefreshOpenGraph(Material, Function);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ExpressionToJson(ToExpression, false);
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Asset, Params, Payload);
	if (Result.bOk)
	{
		CheckoutGuard.Commit();
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleConnectProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterial* Material = LoadMaterial(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Details;
	UMaterialExpression* Expression = _MaterialHandler::FindExpression(Material->Expressions, FUnrealMCPUtils::GetStringParam(Params, TEXT("expression")), Error, &Details);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, Details);
	}
	EMaterialProperty Property = MP_BaseColor;
	if (!_MaterialHandler::ParsePropertyPin(FUnrealMCPUtils::GetStringParam(Params, TEXT("property")), Property, Error))
	{
		return FUnrealMCPResult::Error(TEXT("UnknownProperty"), Error);
	}
	FUnrealMCPCheckoutGuard CheckoutGuard;
	if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString Output = FUnrealMCPUtils::GetStringParam(Params, TEXT("output"));
	if (!UMaterialEditingLibrary::ConnectMaterialProperty(Expression, Output, Property))
	{
		return FUnrealMCPResult::Error(
			TEXT("ConnectFailed"),
			FString::Printf(TEXT("Failed to connect '%s' output '%s' to %s"), *_MaterialHandler::ExpressionId(Expression), *Output, *_MaterialHandler::PropertyPinName(Property)));
	}
	_MaterialHandler::RefreshOpenGraph(Material, nullptr);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::PropertyInputJson(Material, Property);
	Payload->SetStringField(TEXT("path"), Material->GetPathName());
	FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Material, Params, Payload);
	if (Result.bOk)
	{
		CheckoutGuard.Commit();
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleDisconnect(const TSharedPtr<FJsonObject>& Params) const
{
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	const FString ExpressionIdText = FUnrealMCPUtils::GetStringParam(Params, TEXT("expression"));
	if (!PropertyName.IsEmpty() && !ExpressionIdText.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pass an expression input or a material property, not both"));
	}
	if (PropertyName.IsEmpty() && ExpressionIdText.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("expression or property is required"));
	}

	FString Code;
	FString Error;
	if (!PropertyName.IsEmpty())
	{
		FUnrealMCPCheckoutGuard CheckoutGuard;
		UMaterial* Material = LoadMaterial(Params, Code, Error);
		if (!Material)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		EMaterialProperty Property = MP_BaseColor;
		if (!_MaterialHandler::ParsePropertyPin(PropertyName, Property, Error))
		{
			return FUnrealMCPResult::Error(TEXT("UnknownProperty"), Error);
		}
		FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
		if (!Input)
		{
			return FUnrealMCPResult::Error(TEXT("UnknownProperty"), FString::Printf(TEXT("Material property '%s' has no input"), *PropertyName));
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(Material, Error, &CheckoutGuard))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		Input->Expression = nullptr;
		Input->OutputIndex = 0;
		_MaterialHandler::RefreshOpenGraph(Material, nullptr);
		TSharedPtr<FJsonObject> Payload = _MaterialHandler::PropertyInputJson(Material, Property);
		Payload->SetStringField(TEXT("path"), Material->GetPathName());
		FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Material, Params, Payload);
		if (Result.bOk)
		{
			CheckoutGuard.Commit();
		}
		return Result;
	}

	UMaterial* Material = nullptr;
	UMaterialFunction* Function = nullptr;
	UObject* Asset = nullptr;
	if (!LoadGraphOwner(Params, Material, Function, Asset, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UMaterialExpression*>* List = _MaterialHandler::ExpressionList(Material, Function);
	TSharedPtr<FJsonObject> Details;
	UMaterialExpression* Expression = _MaterialHandler::FindExpression(List ? *List : TArray<UMaterialExpression*>(), ExpressionIdText, Error, &Details);
	if (!Expression)
	{
		return FUnrealMCPResult::Error(TEXT("ExpressionNotFound"), Error, Details);
	}
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("input"));
	FUnrealMCPCheckoutGuard CheckoutGuard;
	FExpressionInput* Input = nullptr;
	const TArray<FExpressionInput*> Inputs = Expression->GetInputs();
	if (InputName.IsEmpty())
	{
		Input = Inputs.Num() > 0 ? Inputs[0] : nullptr;
	}
	else
	{
		for (int32 Index = 0; Index < Inputs.Num(); ++Index)
		{
			if (_MaterialHandler::InputPinName(Expression, Index).ToString().Equals(InputName, ESearchCase::IgnoreCase))
			{
				Input = Inputs[Index];
				break;
			}
		}
	}
	if (!Input)
	{
		return FUnrealMCPResult::Error(TEXT("UnknownProperty"), FString::Printf(TEXT("Input '%s' was not found"), *InputName));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Input->Expression = nullptr;
	Input->OutputIndex = 0;
	_MaterialHandler::RefreshOpenGraph(Material, Function);
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::ExpressionToJson(Expression, false);
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	FUnrealMCPResult Result = _MaterialHandler::FinishExisting(Asset, Params, Payload);
	if (Result.bOk)
	{
		CheckoutGuard.Commit();
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleListPropertyInputs(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UMaterial* Material = LoadMaterial(Params, Code, Error);
	if (!Material)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	TSharedPtr<FJsonObject> Payload = _MaterialHandler::PropertyInputListJson(Material);
	const TArray<TSharedPtr<FJsonValue>>* All = nullptr;
	int32 Total = 0;
	if (Payload->TryGetArrayField(TEXT("inputs"), All) && All)
	{
		const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(*All, Offset, Limit, &Total);
		Payload->SetArrayField(TEXT("inputs"), Page);
		const int32 EffectiveOffset = FMath::Min(Offset, Total);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Page.Num());
		Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMaterialHandler::HandleGetFunctionInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString LoadError;
	UObject* Asset = LoadObjectAsset(Params, LoadError);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError);
	}
	UMaterialFunction* Function = Cast<UMaterialFunction>(Asset);
	if (!Function)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotMaterialFunction"),
			FString::Printf(TEXT("Asset '%s' is not a Material Function"), *Asset->GetPathName()));
	}

	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 100;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, 2000, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 ExpressionTotal = Function->FunctionExpressions.Num();
	const int32 Limit = RawLimit <= 0
		? ExpressionTotal
		: FMath::Clamp(RawLimit, 1, 500);
	const int32 Start = FMath::Clamp(Offset, 0, ExpressionTotal);
	const int32 End = FMath::Min(ExpressionTotal, Start + Limit);

	TArray<TSharedPtr<FJsonValue>> Expressions;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const UMaterialExpression* Expression = Function->FunctionExpressions[Index];
		if (!Expression)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Expression->GetName());
		Row->SetStringField(
			TEXT("class"),
			Expression->GetClass() ? Expression->GetClass()->GetName() : FString());
#if WITH_EDITORONLY_DATA
		Row->SetStringField(TEXT("description"), Expression->Desc);
		Row->SetNumberField(TEXT("x"), Expression->MaterialExpressionEditorX);
		Row->SetNumberField(TEXT("y"), Expression->MaterialExpressionEditorY);
#endif
		Expressions.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TSharedPtr<FJsonValue>> Inputs;
	TArray<TSharedPtr<FJsonValue>> Outputs;
	int32 InputTotal = 0;
	int32 OutputTotal = 0;
	const int32 MaxInputs = 2000;
	for (UMaterialExpression* Expression : Function->FunctionExpressions)
	{
		if (const UMaterialExpressionFunctionInput* Input =
				Cast<UMaterialExpressionFunctionInput>(Expression))
		{
			if (Input->InputName.IsNone())
			{
				continue;
			}
			++InputTotal;
			if (Inputs.Num() >= MaxInputs)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Input->InputName.ToString());
			Row->SetStringField(TEXT("type"), _MaterialHandler::FunctionInputTypeName(Input->InputType));
			Row->SetNumberField(TEXT("sort_priority"), Input->SortPriority);
			Row->SetBoolField(TEXT("use_preview_value_as_default"), Input->bUsePreviewValueAsDefault != 0);
			TSharedPtr<FJsonObject> Preview = MakeShared<FJsonObject>();
			Preview->SetNumberField(TEXT("x"), Input->PreviewValue.X);
			Preview->SetNumberField(TEXT("y"), Input->PreviewValue.Y);
			Preview->SetNumberField(TEXT("z"), Input->PreviewValue.Z);
			Preview->SetNumberField(TEXT("w"), Input->PreviewValue.W);
			Row->SetObjectField(TEXT("preview_value"), Preview);
			Inputs.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		if (const UMaterialExpressionFunctionOutput* Output =
				Cast<UMaterialExpressionFunctionOutput>(Expression))
		{
			if (Output->OutputName.IsNone())
			{
				continue;
			}
			++OutputTotal;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Output->OutputName.ToString());
			Row->SetNumberField(TEXT("sort_priority"), Output->SortPriority);
			Row->SetStringField(TEXT("description"), Output->Description);
			Outputs.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	TArray<UMaterialFunctionInterface*> Dependencies;
	Function->GetDependentFunctions(Dependencies);
	TArray<TSharedPtr<FJsonValue>> DependentFunctions;
	for (const UMaterialFunctionInterface* Dependency : Dependencies)
	{
		if (Dependency && DependentFunctions.Num() < 50)
		{
			DependentFunctions.Add(
				MakeShared<FJsonValueString>(Dependency->GetPathName()));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Categories;
	for (const FText& Category : Function->LibraryCategoriesText)
	{
		Categories.Add(MakeShared<FJsonValueString>(Category.ToString()));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Function->GetName());
	Payload->SetStringField(TEXT("path"), Function->GetPathName());
	Payload->SetStringField(TEXT("description"), Function->Description);
	Payload->SetStringField(
		TEXT("usage"), _MaterialHandler::FunctionUsageName(Function->GetMaterialFunctionUsage()));
	Payload->SetBoolField(TEXT("expose_to_library"), Function->bExposeToLibrary != 0);
	Payload->SetArrayField(TEXT("library_categories"), Categories);
	Payload->SetNumberField(TEXT("expression_count"), ExpressionTotal);
	Payload->SetArrayField(TEXT("expressions"), Expressions);
	Payload->SetNumberField(TEXT("expressions_offset"), Offset);
	Payload->SetNumberField(TEXT("expressions_limit"), Limit);
	Payload->SetNumberField(TEXT("expressions_count"), Expressions.Num());
	Payload->SetBoolField(TEXT("expressions_truncated"), End < ExpressionTotal);
	Payload->SetArrayField(TEXT("inputs"), Inputs);
	Payload->SetNumberField(TEXT("inputs_total"), InputTotal);
	Payload->SetBoolField(TEXT("inputs_truncated"), InputTotal > Inputs.Num());
	Payload->SetArrayField(TEXT("outputs"), Outputs);
	Payload->SetNumberField(TEXT("outputs_total"), OutputTotal);
	Payload->SetArrayField(TEXT("dependent_functions"), DependentFunctions);
	Payload->SetNumberField(TEXT("dependent_functions_total"), Dependencies.Num());
	Payload->SetBoolField(TEXT("dependent_functions_truncated"), Dependencies.Num() > DependentFunctions.Num());
	return FUnrealMCPResult::Ok(Payload);
}