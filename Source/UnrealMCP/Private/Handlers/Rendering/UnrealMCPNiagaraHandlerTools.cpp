// Methods split out of UnrealMCPNiagaraHandler.cpp as an independent translation unit.
#include "Handlers/Rendering/UnrealMCPNiagaraHandler.h"

#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_Niagara.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraComponentRendererProperties.h"
#include "NiagaraCommon.h"
#include "NiagaraConstants.h"
#include "NiagaraDataInterface2DArrayTexture.h"
#include "NiagaraDataInterfaceAudioPlayer.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraDataInterfaceCubeTexture.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceSkeletalMesh.h"
#include "NiagaraDataInterfaceStaticMesh.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraDataInterfaceVector2DCurve.h"
#include "NiagaraDataInterfaceVector4Curve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraDataInterfaceVectorField.h"
#include "NiagaraDataInterfaceVolumeTexture.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraGraph.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraParameterStore.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "NiagaraVariant.h"
#include "Components/SceneComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2DArray.h"
#include "Engine/TextureCube.h"
#include "Engine/VolumeTexture.h"
#include "Misc/PackageName.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "VectorField/VectorField.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Handlers/Rendering/UnrealMCPNiagaraHandlerShared.h"

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleCreateSystem(const TSharedPtr<FJsonObject>& Params) const
{
	const FString TemplatePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("template"));
	const TArray<FString> EmitterPaths = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("emitters"));
	if (!TemplatePath.IsEmpty() && EmitterPaths.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("template and emitters cannot both be set"));
	}

	FString Error;
	UNiagaraSystem* TemplateSystem = nullptr;
	if (!TemplatePath.IsEmpty())
	{
		if (TemplatePath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Exact asset path is required"));
		}
		UObject* TemplateAsset = FUnrealMCPUtils::LoadAsset(TemplatePath, Error);
		TemplateSystem = Cast<UNiagaraSystem>(TemplateAsset);
		if (!TemplateSystem)
		{
			return FUnrealMCPResult::Error(
				TemplateAsset ? (TemplateAsset->IsA(UNiagaraEmitter::StaticClass()) ? TEXT("NotNiagaraSystem") : TEXT("NotNiagaraAsset")) : TEXT("AssetNotFound"),
				TemplateAsset ? FString::Printf(TEXT("Template '%s' is not a Niagara System"), *TemplateAsset->GetPathName()) : Error);
		}
	}

	TArray<UNiagaraEmitter*> Emitters;
	for (const FString& EmitterPath : EmitterPaths)
	{
		if (EmitterPath.IsEmpty() || EmitterPath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("emitters entries must be exact asset paths"));
		}
		UObject* EmitterAsset = FUnrealMCPUtils::LoadAsset(EmitterPath, Error);
		UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(EmitterAsset);
		if (!Emitter)
		{
			return FUnrealMCPResult::Error(
				EmitterAsset ? (EmitterAsset->IsA(UNiagaraSystem::StaticClass()) ? TEXT("NotNiagaraEmitter") : TEXT("NotNiagaraAsset")) : TEXT("AssetNotFound"),
				EmitterAsset ? FString::Printf(TEXT("Emitter '%s' is not a Niagara Emitter"), *EmitterAsset->GetPathName()) : Error);
		}
		Emitters.Add(Emitter);
	}

	FString Code;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UClass* FactoryClass = LoadClass<UFactory>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraSystemFactoryNew"));
	if (!FactoryClass)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Niagara System factory is not loaded"));
	}
	UNiagaraSystemFactoryNew* Factory = static_cast<UNiagaraSystemFactoryNew*>(NewObject<UFactory>(GetTransientPackage(), FactoryClass));
	Factory->SystemToCopy = TemplateSystem;
	Factory->EmittersToAddToNewSystem = Emitters;
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Factory->FactoryCreateNew(
		UNiagaraSystem::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!System)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Niagara System"));
	}
	FUnrealMCPUtils::RegisterCreatedAsset(System);
	return _NiagaraHandler::FinishNewSystem(System, Params, _NiagaraHandler::NiagaraInfoJson(System));
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleCreateEmitter(const TSharedPtr<FJsonObject>& Params) const
{
	const FString TemplatePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("template"));
	const bool bInherit = FUnrealMCPUtils::GetBoolParam(Params, TEXT("inherit"), false);
	if (bInherit && TemplatePath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("inherit requires template"));
	}

	FString Error;
	UNiagaraEmitter* TemplateEmitter = nullptr;
	if (!TemplatePath.IsEmpty())
	{
		if (TemplatePath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Exact asset path is required"));
		}
		UObject* TemplateAsset = FUnrealMCPUtils::LoadAsset(TemplatePath, Error);
		TemplateEmitter = Cast<UNiagaraEmitter>(TemplateAsset);
		if (!TemplateEmitter)
		{
			return FUnrealMCPResult::Error(
				TemplateAsset ? (TemplateAsset->IsA(UNiagaraSystem::StaticClass()) ? TEXT("NotNiagaraEmitter") : TEXT("NotNiagaraAsset")) : TEXT("AssetNotFound"),
				TemplateAsset ? FString::Printf(TEXT("Template '%s' is not a Niagara Emitter"), *TemplateAsset->GetPathName()) : Error);
		}
	}

	FString Code;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UNiagaraEmitterFactoryNew* Factory = NewObject<UNiagaraEmitterFactoryNew>();
	Factory->EmitterToCopy = TemplateEmitter;
	Factory->bUseInheritance = bInherit;
	Factory->bAddDefaultModulesAndRenderersToEmptyEmitter = TemplateEmitter == nullptr;
	UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(Factory->FactoryCreateNew(
		UNiagaraEmitter::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Emitter)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Niagara Emitter"));
	}
	FUnrealMCPUtils::RegisterCreatedAsset(Emitter);
	return FUnrealMCPUtils::FinishAssetWrite(
		Emitter, Params, _NiagaraHandler::NiagaraInfoJson(Emitter), true);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	if (!Asset->IsA(UNiagaraSystem::StaticClass()) && !Asset->IsA(UNiagaraEmitter::StaticClass()))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotNiagaraAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Niagara System or Niagara Emitter"), *Asset->GetPathName()));
	}
	return FUnrealMCPResult::Ok(_NiagaraHandler::NiagaraInfoJson(Asset));
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListEmitters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<TSharedPtr<FJsonValue>> Emitters;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		Emitters.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::EmitterHandleJson(Handle)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetArrayField(TEXT("emitters"), Emitters);
	Payload->SetNumberField(TEXT("count"), Emitters.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("emitters"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddEmitter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString EmitterPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("emitter"));
	if (EmitterPath.IsEmpty() || EmitterPath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("emitter must be an exact asset path"));
	}
	UObject* EmitterAsset = FUnrealMCPUtils::LoadAsset(EmitterPath, Error);
	UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(EmitterAsset);
	if (!Emitter)
	{
		return FUnrealMCPResult::Error(
			EmitterAsset ? (EmitterAsset->IsA(UNiagaraSystem::StaticClass()) ? TEXT("NotNiagaraEmitter") : TEXT("NotNiagaraAsset")) : TEXT("AssetNotFound"),
			EmitterAsset ? FString::Printf(TEXT("Emitter '%s' is not a Niagara Emitter"), *EmitterAsset->GetPathName()) : Error);
	}
	if (!System->GetEditorData())
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Niagara System is missing editor data"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	_NiagaraHandler::KillSystemInstances(System);
	const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, true);
	FNiagaraEmitterHandle* Handle = nullptr;
	for (int32 Index = 0; Index < System->GetNumEmitters(); ++Index)
	{
		if (System->GetEmitterHandle(Index).GetId() == HandleId)
		{
			Handle = &System->GetEmitterHandle(Index);
			break;
		}
	}
	if (!HandleId.IsValid() || !Handle)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add emitter"));
	}

	const FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (!RequestedName.IsEmpty())
	{
		Handle->SetName(FName(*RequestedName), *System);
	}
	_NiagaraHandler::SyncOverview(System);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetObjectField(TEXT("emitter"), _NiagaraHandler::EmitterHandleJson(*Handle));
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveEmitter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const _NiagaraHandler::EmitterRef Found = _NiagaraHandler::FindEmitter(System, Params);
	if (Found.Index == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(Found.Code, Found.Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FNiagaraEmitterHandle HandleCopy = System->GetEmitterHandle(Found.Index);
	const FGuid HandleId = HandleCopy.GetId();
	const FString HandleName = HandleCopy.GetName().ToString();
	_NiagaraHandler::KillSystemInstances(System);
	System->RemoveEmitterHandle(HandleCopy);
	_NiagaraHandler::RemoveEmitterGraphNodes(System, HandleId);
	_NiagaraHandler::SyncOverview(System);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetStringField(TEXT("id"), HandleId.ToString());
	Payload->SetStringField(TEXT("name"), HandleName);
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetEmitter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const _NiagaraHandler::EmitterRef Found = _NiagaraHandler::FindEmitter(System, Params);
	if (Found.Index == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(Found.Code, Found.Error);
	}

	const bool bHasName = Params->HasField(TEXT("new_name"));
	const bool bHasEnabled = Params->HasField(TEXT("enabled"));
	if (!bHasName && !bHasEnabled)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name or enabled is required"));
	}
	FString NewName;
	if (bHasName)
	{
		NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
		if (NewName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
		}
	}
	bool bEnabled = false;
	if (bHasEnabled && !Params->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enabled must be a bool"));
	}
	if (!System->GetEmitterHandle(Found.Index).GetInstance())
	{
		return FUnrealMCPResult::Error(TEXT("EmitterNotFound"), TEXT("Emitter instance is missing"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	_NiagaraHandler::KillSystemInstances(System);
	FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Found.Index);
	if (bHasEnabled)
	{
		Handle.SetIsEnabled(bEnabled, *System, false);
	}
	if (bHasName)
	{
		Handle.SetName(FName(*NewName), *System);
	}
	_NiagaraHandler::SyncOverview(System);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetObjectField(TEXT("emitter"), _NiagaraHandler::EmitterHandleJson(Handle));
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleCompile(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSharedPtr<FJsonObject> Forced = MakeShared<FJsonObject>();
	Forced->SetBoolField(TEXT("compile"), true);
	Forced->SetBoolField(TEXT("save"), FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true));
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	return _NiagaraHandler::FinishExisting(System, Forced, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListParameters(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	TArray<FNiagaraVariable> Parameters;
	Store.GetUserParameters(Parameters);
	Parameters.Sort([](const FNiagaraVariable& A, const FNiagaraVariable& B)
	{
		return A.GetName().LexicalLess(B.GetName());
	});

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
		TEXT("supported"),
		TEXT("value"),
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
	const int32 Total = Parameters.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;

	TArray<TSharedPtr<FJsonValue>> Items;
	Items.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Row = _NiagaraHandler::ParameterJson(Store, Parameters[Index]);
		Items.Add(MakeShared<FJsonValueObject>(FUnrealMCPUtils::ProjectObject(Row, Fields)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetArrayField(TEXT("parameters"), Items);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Items.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = _NiagaraHandler::ShortUserName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")));
	if (!_NiagaraHandler::ValidateUserName(Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FNiagaraTypeDefinition Type;
	if (!_NiagaraHandler::ResolveUserType(FUnrealMCPUtils::GetStringParam(Params, TEXT("type")), Type, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariable Existing;
	if (_NiagaraHandler::FindUserParameterCopy(Store, Name, Existing))
	{
		return FUnrealMCPResult::Error(TEXT("ParameterExists"), FString::Printf(TEXT("Parameter '%s' already exists"), *Name));
	}
	if (Type.IsDataInterface())
	{
		const TSharedPtr<FJsonValue> DataValue = Params->HasField(TEXT("value")) ? Params->TryGetField(TEXT("value")) : nullptr;
		FString AssetPath;
		if (DataValue.IsValid() && !DataValue->IsNull() && !DataValue->TryGetString(AssetPath))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("value must be an asset path for a data interface parameter"));
		}
		UObject* DataAsset = nullptr;
		if (!AssetPath.IsEmpty())
		{
			DataAsset = FUnrealMCPUtils::LoadAsset(AssetPath, Error);
			if (!DataAsset)
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
			}
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		FNiagaraVariable DataInterfaceVariable(Type, FName(*Name));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(DataInterfaceVariable);
		if (!Store.AddParameter(DataInterfaceVariable, true, true))
		{
			return FUnrealMCPResult::Error(TEXT("ParameterExists"), FString::Printf(TEXT("Parameter '%s' already exists"), *Name));
		}
		if (DataAsset)
		{
			FString ApplyCode;
			if (!_NiagaraHandler::ApplyDataAsset(
				Store.GetDataInterface(DataInterfaceVariable), DataAsset, FString(), ApplyCode, Error))
			{
				Store.RemoveParameter(DataInterfaceVariable);
				return FUnrealMCPResult::Error(
					ApplyCode.IsEmpty() ? TEXT("UnsupportedType") : ApplyCode, Error);
			}
		}
		FNiagaraVariable DataInterfaceDisplay(Type, FName(*Name));
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), System->GetPathName());
		Payload->SetObjectField(TEXT("parameter"), _NiagaraHandler::ParameterJson(Store, DataInterfaceDisplay));
		return _NiagaraHandler::FinishExisting(System, Params, Payload);
	}
	FNiagaraVariable DisplayVariable(Type, FName(*Name));
	const TSharedPtr<FJsonValue> Value = Params->HasField(TEXT("value")) ? Params->TryGetField(TEXT("value")) : nullptr;
	if (Value.IsValid() && !_NiagaraHandler::ApplyUserValue(Store, DisplayVariable, Value, Code, Error, false))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FNiagaraVariable Variable(Type, FName(*Name));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Variable);
	if (!Store.AddParameter(Variable, true, true))
	{
		return FUnrealMCPResult::Error(TEXT("ParameterExists"), FString::Printf(TEXT("Parameter '%s' already exists"), *Name));
	}
	if (Value.IsValid() && !_NiagaraHandler::ApplyUserValue(Store, DisplayVariable, Value, Code, Error, true))
	{
		Store.RemoveParameter(Variable);
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetObjectField(TEXT("parameter"), _NiagaraHandler::ParameterJson(Store, DisplayVariable));
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = _NiagaraHandler::ShortUserName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")));
	if (!_NiagaraHandler::ValidateUserName(Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariable Existing;
	if (!_NiagaraHandler::FindUserParameterCopy(Store, Name, Existing))
	{
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			_NiagaraHandler::ParameterNotFoundMessage(Name, Store),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(_NiagaraHandler::UserParameterNames(Store), Name)));
	}
	const _NiagaraHandler::UserParamType Type = _NiagaraHandler::ClassifyType(Existing.GetType());
	if (Type.Kind == _NiagaraHandler::UserParamKind::Unsupported)
	{
		return FUnrealMCPResult::Error(
			TEXT("UnsupportedType"),
			FString::Printf(TEXT("Parameter '%s' type '%s' cannot be written"), *Name, *Type.Name));
	}
	const TSharedPtr<FJsonValue> Value = Params->TryGetField(TEXT("value"));
	if (!_NiagaraHandler::ApplyUserValue(Store, Existing, Value, Code, Error, false))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_NiagaraHandler::ApplyUserValue(Store, Existing, Value, Code, Error, true))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetObjectField(TEXT("parameter"), _NiagaraHandler::ParameterJson(Store, Existing));
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveParameter(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UNiagaraSystem* System = LoadSystem(Params, Code, Error);
	if (!System)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = _NiagaraHandler::ShortUserName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")));
	if (!_NiagaraHandler::ValidateUserName(Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariable Existing;
	if (!_NiagaraHandler::FindUserParameterCopy(Store, Name, Existing))
	{
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			_NiagaraHandler::ParameterNotFoundMessage(Name, Store),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(_NiagaraHandler::UserParameterNames(Store), Name)));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(System, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Store.RemoveParameter(Existing))
	{
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			_NiagaraHandler::ParameterNotFoundMessage(Name, Store),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(_NiagaraHandler::UserParameterNames(Store), Name)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	return _NiagaraHandler::FinishExisting(System, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListModules(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}

	const FString RequestedStage = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	TArray<FString> StageNames;
	if (RequestedStage.IsEmpty())
	{
		if (_NiagaraHandler::StageSelectorPresent(Params, TEXT("event"), TEXT("event_id"))
			|| _NiagaraHandler::StageSelectorPresent(Params, TEXT("simulation_stage"), TEXT("simulation_stage_id")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("stage is required when event or simulation_stage is set"));
		}
		StageNames = {TEXT("emitter_spawn"), TEXT("emitter_update"), TEXT("particle_spawn"), TEXT("particle_update")};
	}
	else
	{
		StageNames.Add(RequestedStage);
	}

	int32 MaxModules = 500;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_modules"), 500, 1, 10000, MaxModules, ParamReadError0))
	{
		return ParamReadError0;
	}
	TArray<TSharedPtr<FJsonValue>> Stages;
	bool bAnyTruncated = false;
	for (const FString& StageName : StageNames)
	{
		UNiagaraScript* Script = nullptr;
		FString Code;
		FString Error;
		if (!_NiagaraHandler::FindStageScript(Target.Emitter, StageName, RequestedStage.IsEmpty() ? nullptr : Params, Script, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		UNiagaraGraph* Graph = nullptr;
		UNiagaraNodeOutput* Output = nullptr;
		TArray<UNiagaraNodeFunctionCall*> Modules;
		if (Script)
		{
			_NiagaraHandler::CollectModules(Script, Graph, Output, Modules);
		}
		const int32 ModulesTotal = Modules.Num();
		const int32 ModulesReturned = FMath::Min(ModulesTotal, MaxModules);
		const bool bStageTruncated = ModulesReturned < ModulesTotal;
		bAnyTruncated |= bStageTruncated;
		TArray<TSharedPtr<FJsonValue>> ModuleJson;
		for (int32 Index = 0; Index < ModulesReturned; ++Index)
		{
			if (Modules[Index])
			{
				ModuleJson.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::ModuleJson(*Modules[Index], Index)));
			}
		}
		TSharedPtr<FJsonObject> StageJson = MakeShared<FJsonObject>();
		StageJson->SetStringField(TEXT("stage"), StageName);
		if (StageName == TEXT("event"))
		{
			int32 EventIndex = INDEX_NONE;
			if (_NiagaraHandler::FindEventIndex(Target.Emitter, Params, EventIndex, Code, Error))
			{
				StageJson->SetNumberField(TEXT("event"), EventIndex);
				if (Script)
				{
					StageJson->SetStringField(TEXT("event_id"), Script->GetUsageId().ToString());
				}
			}
		}
		else if (StageName == TEXT("simulation_stage"))
		{
			int32 StageIndex = INDEX_NONE;
			if (_NiagaraHandler::FindSimulationStageIndex(Target.Emitter, Params, StageIndex, Code, Error))
			{
				StageJson->SetNumberField(TEXT("simulation_stage"), StageIndex);
				const TArray<UNiagaraSimulationStageBase*>& SimulationStages = Target.Emitter->GetSimulationStages();
				if (SimulationStages.IsValidIndex(StageIndex) && SimulationStages[StageIndex])
				{
					StageJson->SetStringField(TEXT("simulation_stage_id"), _NiagaraHandler::MergeId(SimulationStages[StageIndex]).ToString());
				}
			}
		}
		StageJson->SetArrayField(TEXT("modules"), ModuleJson);
		StageJson->SetNumberField(TEXT("modules_total"), ModulesTotal);
		StageJson->SetNumberField(TEXT("modules_returned"), ModuleJson.Num());
		StageJson->SetBoolField(TEXT("modules_truncated"), bStageTruncated);
		Stages.Add(MakeShared<FJsonValueObject>(StageJson));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetArrayField(TEXT("stages"), Stages);
	Payload->SetNumberField(TEXT("max_modules"), MaxModules);
	Payload->SetBoolField(TEXT("modules_truncated"), bAnyTruncated);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListModuleInputs(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString StageName = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	TArray<UNiagaraNodeFunctionCall*> Modules;
	if (!_NiagaraHandler::RequireStage(Target.Emitter, StageName, Params, Script, Graph, Output, Modules, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Modules.IsValidIndex(Index) || !Modules[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("ModuleNotFound"), TEXT("module"), TEXT("module_count"), Index, Modules.Num());
	}

	TArray<_NiagaraHandler::ResolvedInput> Inputs;
	_NiagaraHandler::CollectInputs(Target.Emitter, Script, *Modules[Index], Inputs);
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 Total = Inputs.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	TArray<TSharedPtr<FJsonValue>> InputJson;
	InputJson.Reserve(FMath::Max(0, End - Start));
	for (int32 InputIndex = Start; InputIndex < End; ++InputIndex)
	{
		InputJson.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::InputJson(Target.Emitter, Script, *Modules[Index], Inputs[InputIndex])));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	_NiagaraHandler::AddScriptStage(Payload, Target.Emitter, Script, StageName);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("name"), Modules[Index]->GetFunctionName());
	Payload->SetArrayField(TEXT("inputs"), InputJson);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), InputJson.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + InputJson.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddModule(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString StageName = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	const FString ScriptPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("script"));
	if (ScriptPath.IsEmpty() || ScriptPath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("script must be an exact asset path"));
	}
	FString Error;
	UObject* ScriptAsset = FUnrealMCPUtils::LoadAsset(ScriptPath, Error);
	UNiagaraScript* ModuleScript = Cast<UNiagaraScript>(ScriptAsset);
	if (!ModuleScript || ModuleScript->GetUsage() != ENiagaraScriptUsage::Module)
	{
		return FUnrealMCPResult::Error(
			ScriptAsset ? TEXT("NotNiagaraModule") : TEXT("AssetNotFound"),
			ScriptAsset ? FString::Printf(TEXT("Script '%s' is not a Niagara module"), *ScriptAsset->GetPathName()) : Error);
	}

	int32 Index = INDEX_NONE;
	bool bHasIndex = false;
	FString Code;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), false, Index, bHasIndex, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	TArray<UNiagaraNodeFunctionCall*> Modules;
	if (!_NiagaraHandler::RequireStage(Target.Emitter, StageName, Params, Script, Graph, Output, Modules, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bHasIndex && Index > Modules.Num())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index is out of range"));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Target.Emitter->Modify();
	Graph->Modify();
	FGraphNodeCreator<UNiagaraNodeFunctionCall> ModuleCreator(*Graph);
	UNiagaraNodeFunctionCall* Created = ModuleCreator.CreateNode(false);
	Created->FunctionScript = ModuleScript;
	Created->SelectedScriptVersion = FGuid();
	ModuleCreator.Finalize();
	const UEdGraphSchema_Niagara* NiagaraSchema = GetDefault<UEdGraphSchema_Niagara>();
	if (!_NiagaraHandler::ParameterMapInputPin(Created))
	{
		Created->CreatePin(EGPD_Input, NiagaraSchema->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetParameterMapDef()), TEXT("InputMap"));
	}
	if (!_NiagaraHandler::ParameterMapOutputPin(Created))
	{
		Created->CreatePin(EGPD_Output, NiagaraSchema->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetParameterMapDef()), TEXT("OutputMap"));
	}
	UEdGraphNode* NextNode = Output;
	if (bHasIndex && Modules.IsValidIndex(Index))
	{
		NextNode = Modules[Index];
	}
	UEdGraphPin* NextInput = _NiagaraHandler::ParameterMapInputPin(NextNode);
	UEdGraphPin* PreviousOutput = (NextInput && NextInput->LinkedTo.Num() == 1) ? NextInput->LinkedTo[0] : nullptr;
	UEdGraphPin* CreatedInput = _NiagaraHandler::ParameterMapInputPin(Created);
	UEdGraphPin* CreatedOutput = _NiagaraHandler::ParameterMapOutputPin(Created);
	if (!NextInput || !PreviousOutput || !CreatedInput || !CreatedOutput)
	{
		Graph->RemoveNode(Created);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add module"));
	}
	NextInput->BreakLinkTo(PreviousOutput);
	PreviousOutput->MakeLinkTo(CreatedInput);
	CreatedOutput->MakeLinkTo(NextInput);
	_NiagaraHandler::NotifyGraphNeedsRecompile(Graph);
	_NiagaraHandler::CollectModules(Script, Graph, Output, Modules);
	int32 NewIndex = Modules.IndexOfByPredicate([Created](const UNiagaraNodeFunctionCall* Node) { return Node == Created; });
	if (NewIndex == INDEX_NONE)
	{
		NewIndex = FMath::Clamp(bHasIndex ? Index : Modules.Num() - 1, 0, FMath::Max(Modules.Num() - 1, 0));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	_NiagaraHandler::AddScriptStage(Payload, Target.Emitter, Script, StageName);
	Payload->SetObjectField(TEXT("module"), _NiagaraHandler::ModuleJson(*Created, NewIndex));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveModule(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString StageName = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	TArray<UNiagaraNodeFunctionCall*> Modules;
	if (!_NiagaraHandler::RequireStage(Target.Emitter, StageName, Params, Script, Graph, Output, Modules, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Modules.IsValidIndex(Index) || !Modules[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("ModuleNotFound"), TEXT("module"), TEXT("module_count"), Index, Modules.Num());
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	UNiagaraNodeFunctionCall* ModuleNode = Modules[Index];
	const FString ModuleName = ModuleNode->GetFunctionName();
	UEdGraphPin* ModuleInput = _NiagaraHandler::ParameterMapInputPin(ModuleNode);
	UEdGraphPin* ModuleOutput = _NiagaraHandler::ParameterMapOutputPin(ModuleNode);
	UEdGraphPin* PreviousOutput = (ModuleInput && ModuleInput->LinkedTo.Num() == 1) ? ModuleInput->LinkedTo[0] : nullptr;
	if (!ModuleInput || !ModuleOutput || !PreviousOutput || ModuleOutput->LinkedTo.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Module could not be removed"));
	}
	TArray<UEdGraphPin*> NextInputs = ModuleOutput->LinkedTo;
	Target.Emitter->Modify();
	Graph->Modify();
	UEdGraphNode* PreviousNode = PreviousOutput->GetOwningNode();
	ModuleInput->BreakAllPinLinks();
	ModuleOutput->BreakAllPinLinks();
	for (UEdGraphPin* NextInput : NextInputs)
	{
		if (NextInput)
		{
			PreviousOutput->MakeLinkTo(NextInput);
		}
	}
	if (PreviousNode && PreviousNode->GetClass()->GetName() == TEXT("NiagaraNodeParameterMapSet"))
	{
		const FString Prefix = ModuleName + TEXT(".");
		TArray<UEdGraphPin*> PinsToRemove;
		for (UEdGraphPin* Pin : PreviousNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && Pin->PinName.ToString().StartsWith(Prefix))
			{
				PinsToRemove.Add(Pin);
			}
		}
		for (UEdGraphPin* Pin : PinsToRemove)
		{
			_NiagaraHandler::ClearPinLinks(Pin, Graph);
			PreviousNode->RemovePin(Pin);
		}
	}
	Graph->RemoveNode(ModuleNode);
	_NiagaraHandler::NotifyGraphNeedsRecompile(Graph);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	_NiagaraHandler::AddScriptStage(Payload, Target.Emitter, Script, StageName);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("name"), ModuleName);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetModule(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString StageName = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	bool bEnabled = false;
	if (!Params->HasField(TEXT("enabled")) || !Params->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enabled must be a bool"));
	}
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	TArray<UNiagaraNodeFunctionCall*> Modules;
	if (!_NiagaraHandler::RequireStage(Target.Emitter, StageName, Params, Script, Graph, Output, Modules, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Modules.IsValidIndex(Index) || !Modules[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("ModuleNotFound"), TEXT("module"), TEXT("module_count"), Index, Modules.Num());
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Target.Emitter->Modify();
	FNiagaraStackGraphUtilities::SetModuleIsEnabled(*Modules[Index], bEnabled);
	_NiagaraHandler::NotifyGraphNeedsRecompile(Graph);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	_NiagaraHandler::AddScriptStage(Payload, Target.Emitter, Script, StageName);
	Payload->SetObjectField(TEXT("module"), _NiagaraHandler::ModuleJson(*Modules[Index], Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetModuleInput(const TSharedPtr<FJsonObject>& Params) const
{
	TSharedPtr<FJsonObject> Selector = MakeShared<FJsonObject>();
	Selector->SetStringField(TEXT("path"), FUnrealMCPUtils::GetStringParam(Params, TEXT("path")));
	if (Params->HasField(TEXT("id")))
	{
		Selector->SetField(TEXT("id"), Params->TryGetField(TEXT("id")));
	}
	const FString EmitterName = FUnrealMCPUtils::GetStringParam(Params, TEXT("emitter_name"));
	if (!EmitterName.IsEmpty())
	{
		Selector->SetStringField(TEXT("name"), EmitterName);
	}
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Selector, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString StageName = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (InputName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (!Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	TArray<UNiagaraNodeFunctionCall*> Modules;
	if (!_NiagaraHandler::RequireStage(Target.Emitter, StageName, Params, Script, Graph, Output, Modules, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Modules.IsValidIndex(Index) || !Modules[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("ModuleNotFound"), TEXT("module"), TEXT("module_count"), Index, Modules.Num());
	}

	TArray<FString> Candidates;
	_NiagaraHandler::BoundInput Bound;
	if (!_NiagaraHandler::BindInput(Target.Emitter, Script, *Modules[Index], InputName, Bound, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("input"), InputName, Candidates));
	}
	UNiagaraNodeFunctionCall* ModuleNode = Bound.Node;
	const _NiagaraHandler::ResolvedInput Input = Bound.Input;
	const _NiagaraHandler::UserParamType ValueType = _NiagaraHandler::ClassifyType(Input.Type);
	if (ValueType.Kind == _NiagaraHandler::UserParamKind::Unsupported)
	{
		return FUnrealMCPResult::Error(
			TEXT("UnsupportedType"),
			FString::Printf(TEXT("Input '%s' type '%s' cannot be written"), *Bound.Name, *_NiagaraHandler::PublicTypeName(Input.Type, ValueType)));
	}

	FNiagaraVariable Local(Input.Type, NAME_None);
	if (!_NiagaraHandler::FillSupportedValue(Local, ValueType, Params->TryGetField(TEXT("value")), Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const bool bStaticSwitch = _NiagaraHandler::FindStaticSwitchPin(*ModuleNode, FName(*Input.Name)) != nullptr;
	const bool bRapid = !bStaticSwitch && _NiagaraHandler::IsRapidIterationType(Input.Type);
	FString PinDefault;
	const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
	if (!bRapid && !Schema->TryGetPinDefaultValueFromNiagaraVariable(Local, PinDefault))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedType"), FString::Printf(TEXT("Input '%s' value cannot be written"), *Bound.Name));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FNiagaraParameterHandle Aliased = _NiagaraHandler::AliasedInputHandle(
		*ModuleNode,
		Input.DefaultPin ? FNiagaraParameterHandle(Input.DefaultPin->PinName) : FNiagaraParameterHandle(*Input.Name));
	UEdGraphPin* Existing = _NiagaraHandler::FindOverridePin(*ModuleNode, Aliased);
	Target.Emitter->Modify();
	Script->Modify();
	if (bRapid)
	{
		if (Existing)
		{
			_NiagaraHandler::ClearPinLinks(Existing, Graph);
			if (UEdGraphNode* OwnerNode = Existing->GetOwningNode())
			{
				if (OwnerNode->GetClass()->GetName() != TEXT("NiagaraNodeFunctionCall"))
				{
					OwnerNode->Modify();
					OwnerNode->RemovePin(Existing);
				}
			}
		}
		FNiagaraVariable Rapid = _NiagaraHandler::CreateRapidIterationParameter(
			Target.Emitter->GetUniqueEmitterName(),
			Script->GetUsage(),
			Aliased.GetParameterHandleString(),
			Input.Type);
		Rapid.SetData(Local.GetData());
		Script->RapidIterationParameters.SetParameterData(Rapid.GetData(), Rapid, true);
	}
	else
	{
		if (Existing)
		{
			_NiagaraHandler::ClearPinLinks(Existing, Graph);
		}
		UEdGraphPin* Pin = Existing ? Existing : _NiagaraHandler::GetOrCreateOverridePin(*ModuleNode, Aliased, Input.Type);
		if (!Pin)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Input '%s' could not be written"), *Bound.Name));
		}
		Pin->Modify();
		Pin->DefaultValue = PinDefault;
		if (UNiagaraNode* OwnerNode = Cast<UNiagaraNode>(Pin->GetOwningNode()))
		{
			OwnerNode->MarkNodeRequiresSynchronization(TEXT("OverridePin Default Value Changed"), true);
		}
	}
	_NiagaraHandler::NotifyGraphNeedsRecompile(Graph);

	TArray<_NiagaraHandler::ResolvedInput> UpdatedInputs;
	_NiagaraHandler::CollectInputs(Target.Emitter, Script, *ModuleNode, UpdatedInputs);
	int32 UpdatedIndex = INDEX_NONE;
	TSharedPtr<FJsonObject> InputJson;
	if (_NiagaraHandler::FindResolvedInput(UpdatedInputs, Input.Name, UpdatedIndex, Code, Error))
	{
		InputJson = _NiagaraHandler::InputJson(Target.Emitter, Script, *ModuleNode, UpdatedInputs[UpdatedIndex], !Bound.Name.Contains(TEXT(".")));
		InputJson->SetStringField(TEXT("name"), Bound.Name);
	}
	else
	{
		InputJson = MakeShared<FJsonObject>();
		InputJson->SetStringField(TEXT("name"), Bound.Name);
		InputJson->SetStringField(TEXT("type"), ValueType.Name);
		InputJson->SetBoolField(TEXT("supported"), true);
		InputJson->SetStringField(TEXT("mode"), TEXT("local"));
		_NiagaraHandler::AddVariableValue(InputJson, ValueType, Local);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	_NiagaraHandler::AddScriptStage(Payload, Target.Emitter, Script, StageName);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetObjectField(TEXT("input"), InputJson);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListRenderers(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = Target.Emitter->GetRenderers();
	TArray<TSharedPtr<FJsonValue>> RendererJson;
	for (int32 Index = 0; Index < Renderers.Num(); ++Index)
	{
		if (Renderers[Index])
		{
			RendererJson.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::RendererJson(Renderers[Index], Index)));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetArrayField(TEXT("renderers"), RendererJson);
	Payload->SetNumberField(TEXT("count"), RendererJson.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("renderers"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddRenderer(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const FString TypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (TypeName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type is required"));
	}
	if (TypeName == TEXT("other"))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedRenderer"), FString::Printf(TEXT("Renderer type '%s' cannot be edited"), *TypeName));
	}
	if (TypeName != TEXT("sprite") && TypeName != TEXT("mesh") && TypeName != TEXT("ribbon") && TypeName != TEXT("light") && TypeName != TEXT("component"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type must be sprite, mesh, ribbon, light, or component"));
	}

	FString Code;
	FString Error;
	_NiagaraHandler::RendererPatch Patch;
	if (!_NiagaraHandler::ReadRendererPatch(Params, TypeName, false, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (TypeName == TEXT("component") && !_NiagaraHandler::ComponentPatchAllowed(nullptr, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	UNiagaraRendererProperties* Renderer = nullptr;
	if (TypeName == TEXT("sprite"))
	{
		Renderer = NewObject<UNiagaraSpriteRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	else if (TypeName == TEXT("mesh"))
	{
		Renderer = NewObject<UNiagaraMeshRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	else if (TypeName == TEXT("ribbon"))
	{
		Renderer = NewObject<UNiagaraRibbonRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	else if (TypeName == TEXT("light"))
	{
		Renderer = NewObject<UNiagaraLightRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	else
	{
		Renderer = NewObject<UNiagaraComponentRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	if (!Renderer)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create renderer"));
	}
	_NiagaraHandler::ApplyRendererPatch(Renderer, Patch);
	Target.Emitter->AddRenderer(Renderer);
	const int32 Index = Target.Emitter->GetRenderers().Find(Renderer);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("renderer"), _NiagaraHandler::RendererJson(Renderer, Index == INDEX_NONE ? Target.Emitter->GetRenderers().Num() - 1 : Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveRenderer(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = Target.Emitter->GetRenderers();
	if (!Renderers.IsValidIndex(Index) || !Renderers[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("RendererNotFound"), TEXT("renderer"), TEXT("renderer_count"), Index, Renderers.Num());
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	UNiagaraRendererProperties* Renderer = Renderers[Index];
	const FString TypeName = _NiagaraHandler::RendererTypeName(Renderer);
	Target.Emitter->RemoveRenderer(Renderer);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("type"), TypeName);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetRenderer(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	int32 Index = INDEX_NONE;
	bool bPresent = false;
	FString Code;
	FString Error;
	if (!_NiagaraHandler::ReadIndex(Params, TEXT("index"), true, Index, bPresent, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = Target.Emitter->GetRenderers();
	if (!Renderers.IsValidIndex(Index) || !Renderers[Index])
	{
		return _NiagaraHandler::IndexNotFoundError(
			TEXT("RendererNotFound"), TEXT("renderer"), TEXT("renderer_count"), Index, Renderers.Num());
	}
	UNiagaraRendererProperties* Renderer = Renderers[Index];
	const FString TypeName = _NiagaraHandler::RendererTypeName(Renderer);
	if (TypeName != TEXT("sprite") && TypeName != TEXT("mesh") && TypeName != TEXT("ribbon") && TypeName != TEXT("light") && TypeName != TEXT("component"))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedRenderer"), FString::Printf(TEXT("Renderer type '%s' cannot be edited"), *TypeName));
	}
	_NiagaraHandler::RendererPatch Patch;
	if (!_NiagaraHandler::ReadRendererPatch(Params, TypeName, true, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (UNiagaraComponentRendererProperties* Component = Cast<UNiagaraComponentRendererProperties>(Renderer))
	{
		if (!_NiagaraHandler::ComponentPatchAllowed(Component, Patch, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Target.Emitter->Modify();
	_NiagaraHandler::ApplyRendererPatch(Renderer, Patch);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("renderer"), _NiagaraHandler::RendererJson(Renderer, Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleLinkModuleInput(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FString StageName;
	int32 Index = INDEX_NONE;
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeFunctionCall* Module = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadModuleContext(Params, true, Target, StageName, Index, Script, Graph, Module, ErrorResult))
	{
		return ErrorResult;
	}
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString Parameter = FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter"));
	if (InputName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	FString Code;
	FString Error;
	TArray<FString> Candidates;
	_NiagaraHandler::BoundInput Bound;
	if (!_NiagaraHandler::BindInput(Target.Emitter, Script, *Module, InputName, Bound, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("input"), InputName, Candidates));
	}
	if (!_NiagaraHandler::ValidateLink(Target, Parameter, Bound.Input.Type, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	UEdGraphPin* OverridePin = _NiagaraHandler::PrepareOverridePin(*Bound.Node, Bound.Input, Graph);
	if (!OverridePin || !_NiagaraHandler::LinkOverride(OverridePin, Bound.Input.Type, Parameter, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error.IsEmpty() ? TEXT("Input could not be linked") : Error);
	}
	return _NiagaraHandler::FinishInputEdit(Target, Params, Script, Graph, Index, Bound);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetDynamicInput(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FString StageName;
	int32 Index = INDEX_NONE;
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeFunctionCall* Module = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadModuleContext(Params, true, Target, StageName, Index, Script, Graph, Module, ErrorResult))
	{
		return ErrorResult;
	}
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ScriptPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("script"));
	if (InputName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (ScriptPath.IsEmpty() || ScriptPath.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("script must be an exact asset path"));
	}
	FString Error;
	UObject* ScriptAsset = FUnrealMCPUtils::LoadAsset(ScriptPath, Error);
	UNiagaraScript* DynamicScript = Cast<UNiagaraScript>(ScriptAsset);
	if (!DynamicScript && !ScriptAsset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	FString Code;
	TArray<FString> Candidates;
	_NiagaraHandler::BoundInput Bound;
	if (!_NiagaraHandler::BindInput(Target.Emitter, Script, *Module, InputName, Bound, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("input"), InputName, Candidates));
	}
	if (!_NiagaraHandler::DynamicScriptMatches(DynamicScript, Bound.Input.Type, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	UEdGraphPin* OverridePin = _NiagaraHandler::PrepareOverridePin(*Bound.Node, Bound.Input, Graph);
	if (!OverridePin || !_NiagaraHandler::SetDynamicOverride(OverridePin, DynamicScript, Bound.Input.Type, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error.IsEmpty() ? TEXT("Dynamic input could not be set") : Error);
	}
	return _NiagaraHandler::FinishInputEdit(Target, Params, Script, Graph, Index, Bound);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetModuleCurve(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FString StageName;
	int32 Index = INDEX_NONE;
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeFunctionCall* Module = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadModuleContext(Params, true, Target, StageName, Index, Script, Graph, Module, ErrorResult))
	{
		return ErrorResult;
	}
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (InputName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	FString Code;
	FString Error;
	TArray<_NiagaraHandler::CurveWrite> Writes;
	if (!_NiagaraHandler::ParseCurveWrites(Params, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<FString> Candidates;
	_NiagaraHandler::BoundInput Bound;
	if (!_NiagaraHandler::BindInput(Target.Emitter, Script, *Module, InputName, Bound, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("input"), InputName, Candidates));
	}
	const UClass* DataClass = Bound.Input.Type.GetClass();
	if (!_NiagaraHandler::IsCurveClass(DataClass))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedType"), FString::Printf(TEXT("Input '%s' is not a curve"), *Bound.Name));
	}
	for (const _NiagaraHandler::CurveWrite& Write : Writes)
	{
		if (!_NiagaraHandler::CurveChannelAllowed(DataClass, Write.Name))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Channel '%s' was not found"), *Write.Name));
		}
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	UNiagaraDataInterface* Data = _NiagaraHandler::EnsureDataInterface(*Bound.Node, Bound.Input, Graph, _NiagaraHandler::DefaultDataInterface(*Bound.Node, Bound.Input.Name));
	if (!Data || !_NiagaraHandler::ApplyCurveWrites(Data, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("CreateFailed") : Code, Error.IsEmpty() ? TEXT("Curve could not be written") : Error);
	}
	return _NiagaraHandler::FinishInputEdit(Target, Params, Script, Graph, Index, Bound);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetModuleData(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FString StageName;
	int32 Index = INDEX_NONE;
	UNiagaraScript* Script = nullptr;
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeFunctionCall* Module = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadModuleContext(Params, true, Target, StageName, Index, Script, Graph, Module, ErrorResult))
	{
		return ErrorResult;
	}
	const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (InputName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (!Params->HasField(TEXT("asset")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("asset is required"));
	}
	const FString AssetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("asset"));
	FString Code;
	FString Error;
	UObject* Asset = nullptr;
	if (!AssetPath.IsEmpty())
	{
		if (AssetPath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("asset must be an exact asset path"));
		}
		Asset = FUnrealMCPUtils::LoadAsset(AssetPath, Error);
		if (!Asset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
	}
	TArray<FString> Candidates;
	_NiagaraHandler::BoundInput Bound;
	if (!_NiagaraHandler::BindInput(Target.Emitter, Script, *Module, InputName, Bound, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("input"), InputName, Candidates));
	}
	if (!_NiagaraHandler::IsAssetDataClass(Bound.Input.Type.GetClass()))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedType"), FString::Printf(TEXT("Input '%s' data interface cannot be written"), *Bound.Name));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	UNiagaraDataInterface* Data = _NiagaraHandler::EnsureDataInterface(*Bound.Node, Bound.Input, Graph, nullptr);
	const FString PropertyAlias = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (!Data || !_NiagaraHandler::ApplyDataAsset(Data, Asset, PropertyAlias, Code, Error))
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("CreateFailed") : Code, Error.IsEmpty() ? TEXT("Data interface could not be written") : Error);
	}
	return _NiagaraHandler::FinishInputEdit(Target, Params, Script, Graph, Index, Bound);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListEvents(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const TArray<FNiagaraEventScriptProperties>& Handlers = Target.Emitter->GetEventHandlers();
	TArray<TSharedPtr<FJsonValue>> Events;
	for (int32 Index = 0; Index < Handlers.Num(); ++Index)
	{
		Events.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::EventJson(Handlers[Index], Index)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetArrayField(TEXT("events"), Events);
	Payload->SetNumberField(TEXT("count"), Events.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("events"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	TArray<FString> Candidates;
	_NiagaraHandler::EventPatch Patch;
	if (!_NiagaraHandler::ParseEventPatch(Target, Params, Patch, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("input"),
				FUnrealMCPUtils::GetStringParam(Params, TEXT("source_emitter")),
				Candidates));
	}
	UNiagaraGraph* Graph = _NiagaraHandler::EmitterGraph(Target.Emitter);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Emitter graph is missing"));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Target.Emitter->Modify();
	FNiagaraEventScriptProperties Event;
	Event.Script = NewObject<UNiagaraScript>(Target.Emitter, MakeUniqueObjectName(Target.Emitter, UNiagaraScript::StaticClass(), TEXT("EventScript")), RF_Transactional);
	const FGuid UsageId = FGuid::NewGuid();
	Event.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
	Event.Script->SetUsageId(UsageId);
	Event.Script->SetLatestSource(Target.Emitter->GraphSource);
	Event.ExecutionMode = Patch.bExecution ? Patch.Execution : EScriptExecutionMode::EveryParticle;
	Event.SpawnNumber = Patch.bSpawn ? static_cast<uint32>(Patch.SpawnNumber) : 0;
	Event.MaxEventsPerFrame = Patch.bMax ? static_cast<uint32>(Patch.MaxEvents) : 0;
	Event.bRandomSpawnNumber = Patch.bRandom ? Patch.bRandomValue : false;
	Event.MinSpawnNumber = Patch.bMin ? static_cast<uint32>(Patch.MinSpawn) : 0;
	Event.SourceEmitterID = Patch.bSourceEmitter ? Patch.SourceEmitter : FGuid();
	Event.SourceEventName = FName(*(Patch.bSourceEvent ? Patch.SourceEvent : FString(TEXT("Collision"))));
	Target.Emitter->AddEventHandler(Event);
	if (!_NiagaraHandler::ResetScriptGraph(Graph, ENiagaraScriptUsage::ParticleEventScript, UsageId, Error))
	{
		Target.Emitter->RemoveEventHandlerByUsageId(UsageId);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}

	int32 Index = INDEX_NONE;
	const TArray<FNiagaraEventScriptProperties>& Handlers = Target.Emitter->GetEventHandlers();
	for (int32 HandlerIndex = 0; HandlerIndex < Handlers.Num(); ++HandlerIndex)
	{
		if (Handlers[HandlerIndex].Script && Handlers[HandlerIndex].Script->GetUsageId() == UsageId)
		{
			Index = HandlerIndex;
			break;
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("event"), _NiagaraHandler::EventJson(Index == INDEX_NONE ? Event : Handlers[Index], Index == INDEX_NONE ? Handlers.Num() - 1 : Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetEvent(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	TArray<FString> Candidates;
	_NiagaraHandler::EventPatch Patch;
	if (!_NiagaraHandler::ParseEventPatch(Target, Params, Patch, Code, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			Code,
			Error,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("input"),
				FUnrealMCPUtils::GetStringParam(Params, TEXT("source_emitter")),
				Candidates));
	}
	if (!Patch.HasAny())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one event property is required"));
	}
	int32 Index = INDEX_NONE;
	if (!_NiagaraHandler::FindEventIndex(Target.Emitter, Params, Index, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FGuid UsageId = Target.Emitter->GetEventHandlers()[Index].Script->GetUsageId();
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FNiagaraEventScriptProperties* Event = Target.Emitter->GetEventHandlerByIdUnsafe(UsageId);
	if (!Event)
	{
		return FUnrealMCPResult::Error(TEXT("EventNotFound"), TEXT("Event handler was not found"));
	}
	Target.Emitter->Modify();
	_NiagaraHandler::ApplyEventPatch(*Event, Patch);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("event"), _NiagaraHandler::EventJson(*Event, Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveEvent(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	int32 Index = INDEX_NONE;
	if (!_NiagaraHandler::FindEventIndex(Target.Emitter, Params, Index, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FNiagaraEventScriptProperties Event = Target.Emitter->GetEventHandlers()[Index];
	const FGuid UsageId = Event.Script ? Event.Script->GetUsageId() : FGuid();
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	_NiagaraHandler::RemoveScriptGraph(_NiagaraHandler::EmitterGraph(Target.Emitter), ENiagaraScriptUsage::ParticleEventScript, UsageId);
	Target.Emitter->RemoveEventHandlerByUsageId(UsageId);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("id"), UsageId.ToString());
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListSimulationStages(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	const TArray<UNiagaraSimulationStageBase*>& Stages = Target.Emitter->GetSimulationStages();
	TArray<TSharedPtr<FJsonValue>> Items;
	for (int32 Index = 0; Index < Stages.Num(); ++Index)
	{
		if (Stages[Index])
		{
			Items.Add(MakeShared<FJsonValueObject>(_NiagaraHandler::SimulationStageJson(Stages[Index], Index)));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetArrayField(TEXT("simulation_stages"), Items);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("simulation_stages"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleAddSimulationStage(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(_NiagaraHandler::EmitterSelector(Params), Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	_NiagaraHandler::StagePatch Patch;
	if (!_NiagaraHandler::ParseStagePatch(Params, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Patch.bData && !Patch.bIteration)
	{
		Patch.bIteration = true;
		Patch.Iteration = ENiagaraIterationSource::DataInterface;
	}
	UNiagaraGraph* Graph = _NiagaraHandler::EmitterGraph(Target.Emitter);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Emitter graph is missing"));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Target.Emitter->Modify();
	UNiagaraSimulationStageGeneric* Stage = NewObject<UNiagaraSimulationStageGeneric>(Target.Emitter, NAME_None, RF_Transactional);
	Stage->Script = NewObject<UNiagaraScript>(Stage, MakeUniqueObjectName(Stage, UNiagaraScript::StaticClass(), TEXT("SimulationStage")), RF_Transactional);
	Stage->Script->SetUsage(ENiagaraScriptUsage::ParticleSimulationStageScript);
	Stage->Script->SetUsageId(_NiagaraHandler::MergeId(Stage));
	Stage->Script->SetLatestSource(Target.Emitter->GraphSource);
	Target.Emitter->bSimulationStagesEnabled = true;
	Target.Emitter->AddSimulationStage(Stage);
	if (!_NiagaraHandler::ResetScriptGraph(Graph, ENiagaraScriptUsage::ParticleSimulationStageScript, Stage->Script->GetUsageId(), Error))
	{
		Target.Emitter->RemoveSimulationStage(Stage);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	if (Patch.HasAny() && !_NiagaraHandler::ApplyStagePatch(Target.Emitter, Stage, Patch, Code, Error))
	{
		_NiagaraHandler::RemoveScriptGraph(Graph, ENiagaraScriptUsage::ParticleSimulationStageScript, Stage->Script->GetUsageId());
		Target.Emitter->RemoveSimulationStage(Stage);
		return FUnrealMCPResult::Error(Code, Error);
	}
	const int32 Index = Target.Emitter->GetSimulationStages().Find(Stage);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("simulation_stage"), _NiagaraHandler::SimulationStageJson(Stage, Index == INDEX_NONE ? Target.Emitter->GetSimulationStages().Num() - 1 : Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetSimulationStage(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(_NiagaraHandler::EmitterSelector(Params), Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	_NiagaraHandler::StagePatch Patch;
	if (!_NiagaraHandler::ParseStagePatch(Params, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Patch.HasAny())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one simulation stage property is required"));
	}
	int32 Index = INDEX_NONE;
	if (!_NiagaraHandler::FindSimulationStageIndex(Target.Emitter, Params, Index, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraSimulationStageBase* Stage = Target.Emitter->GetSimulationStages()[Index];
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	if (!_NiagaraHandler::ApplyStagePatch(Target.Emitter, Stage, Patch, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetObjectField(TEXT("simulation_stage"), _NiagaraHandler::SimulationStageJson(Stage, Index));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveSimulationStage(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadTarget(Params, Target, ErrorResult))
	{
		return ErrorResult;
	}
	FString Code;
	FString Error;
	int32 Index = INDEX_NONE;
	if (!_NiagaraHandler::FindSimulationStageIndex(Target.Emitter, Params, Index, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UNiagaraSimulationStageBase* Stage = Target.Emitter->GetSimulationStages()[Index];
	const FGuid UsageId = Stage->Script ? Stage->Script->GetUsageId() : _NiagaraHandler::MergeId(Stage);
	const FString Id = _NiagaraHandler::MergeId(Stage).ToString();
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	_NiagaraHandler::RemoveScriptGraph(_NiagaraHandler::EmitterGraph(Target.Emitter), ENiagaraScriptUsage::ParticleSimulationStageScript, UsageId);
	Target.Emitter->RemoveSimulationStage(Stage);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("id"), Id);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListRendererBindings(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	int32 Index = INDEX_NONE;
	UNiagaraRendererProperties* Renderer = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadRenderer(Params, Target, Index, Renderer, ErrorResult))
	{
		return ErrorResult;
	}
	TArray<TSharedPtr<FJsonValue>> Bindings;
	_NiagaraHandler::AppendNamedBindings(Renderer, Bindings);
	TArray<TSharedPtr<FJsonValue>> Materials;
	if (TArray<FNiagaraMaterialAttributeBinding>* MaterialBindingList = _NiagaraHandler::MaterialBindings(Renderer))
	{
		for (const FNiagaraMaterialAttributeBinding& Binding : *MaterialBindingList)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("parameter"), Binding.MaterialParameterName.ToString());
			Json->SetStringField(TEXT("attribute"), Binding.NiagaraVariable.GetName().ToString());
			Json->SetStringField(TEXT("type"), _NiagaraHandler::MaterialTypeName(Binding.NiagaraVariable.GetType()));
			Materials.Add(MakeShared<FJsonValueObject>(Json));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("type"), _NiagaraHandler::RendererTypeName(Renderer));
	Payload->SetArrayField(TEXT("bindings"), Bindings);
	Payload->SetNumberField(TEXT("bindings_total"), Bindings.Num());
	Payload->SetBoolField(TEXT("bindings_truncated"), false);
	Payload->SetArrayField(TEXT("material_parameters"), Materials);
	Payload->SetNumberField(TEXT("material_parameters_total"), Materials.Num());
	Payload->SetBoolField(TEXT("material_parameters_truncated"), false);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetRendererBinding(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	int32 Index = INDEX_NONE;
	UNiagaraRendererProperties* Renderer = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadRenderer(Params, Target, Index, Renderer, ErrorResult))
	{
		return ErrorResult;
	}
	const FString BindingName = FUnrealMCPUtils::GetStringParam(Params, TEXT("binding"));
	const FString Attribute = FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute"));
	if (BindingName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("binding is required"));
	}
	if (Attribute.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attribute is required"));
	}
	FNiagaraVariableAttributeBinding* NamedBinding = _NiagaraHandler::NamedBinding(Renderer, BindingName);
	UNiagaraComponentRendererProperties* Component = NamedBinding ? nullptr : Cast<UNiagaraComponentRendererProperties>(Renderer);
	FProperty* ComponentProperty = nullptr;
	FNiagaraTypeDefinition PropertyType;
	int32 Found = INDEX_NONE;
	if (!NamedBinding)
	{
		if (!Component)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Binding '%s' was not found"), *BindingName));
		}
		if (!Component->TemplateComponent)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Component renderer has no template"));
		}
		ComponentProperty = Component->TemplateComponent->GetClass()->FindPropertyByName(FName(*BindingName));
		if (!ComponentProperty)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Binding '%s' was not found"), *BindingName));
		}
		PropertyType = UNiagaraComponentRendererProperties::ToNiagaraType(ComponentProperty);
		if (!PropertyType.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Property '%s' cannot be bound"), *BindingName));
		}
		int32 Count = 0;
		for (int32 BindingIndex = 0; BindingIndex < Component->PropertyBindings.Num(); ++BindingIndex)
		{
			if (Component->PropertyBindings[BindingIndex].PropertyName == FName(*BindingName))
			{
				Found = BindingIndex;
				++Count;
			}
		}
		if (Count > 1)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Binding '%s' is not unique"), *BindingName));
		}
	}
	FString Error;
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	Renderer->Modify();
	if (NamedBinding)
	{
		NamedBinding->SetValue(FName(*Attribute), Target.Emitter, Renderer->GetCurrentSourceMode());
	}
	else if (Found == INDEX_NONE)
	{
		FNiagaraComponentPropertyBinding Item;
		Item.PropertyName = FName(*BindingName);
		Item.PropertyType = PropertyType;
		Item.AttributeBinding.SetValue(FName(*Attribute), Target.Emitter, Renderer->GetCurrentSourceMode());
		Component->PropertyBindings.Add(Item);
	}
	else
	{
		Component->PropertyBindings[Found].PropertyType = PropertyType;
		Component->PropertyBindings[Found].AttributeBinding.SetValue(FName(*Attribute), Target.Emitter, Renderer->GetCurrentSourceMode());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("binding"), BindingName);
	Payload->SetStringField(TEXT("attribute"), Attribute);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetMaterialBinding(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	int32 Index = INDEX_NONE;
	UNiagaraRendererProperties* Renderer = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadRenderer(Params, Target, Index, Renderer, ErrorResult))
	{
		return ErrorResult;
	}
	TArray<FNiagaraMaterialAttributeBinding>* Materials = _NiagaraHandler::MaterialBindings(Renderer);
	if (!Materials)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Material bindings are only valid for sprite, mesh, and ribbon renderers"));
	}
	const FString Parameter = FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter"));
	const FString Attribute = FUnrealMCPUtils::GetStringParam(Params, TEXT("attribute"));
	const FString TypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (Parameter.IsEmpty() || Attribute.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parameter and attribute are required"));
	}
	FString Code;
	FString Error;
	FNiagaraTypeDefinition Type;
	if (!_NiagaraHandler::ResolveUserType(TypeName, Type, Code, Error) || !_NiagaraHandler::MaterialTypeAllowed(Type))
	{
		return FUnrealMCPResult::Error(
			Code.IsEmpty() ? TEXT("UnsupportedType") : Code,
			Error.IsEmpty() ? FString::Printf(TEXT("Unsupported parameter type '%s'"), *TypeName) : Error);
	}
	int32 Found = INDEX_NONE;
	int32 Count = 0;
	for (int32 BindingIndex = 0; BindingIndex < Materials->Num(); ++BindingIndex)
	{
		if ((*Materials)[BindingIndex].MaterialParameterName == FName(*Parameter))
		{
			Found = BindingIndex;
			++Count;
		}
	}
	if (Count > 1)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Parameter '%s' is not unique"), *Parameter));
	}
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	Renderer->Modify();
	FNiagaraMaterialAttributeBinding* Binding = nullptr;
	if (Found == INDEX_NONE)
	{
		Materials->AddDefaulted();
		Binding = &Materials->Last();
	}
	else
	{
		Binding = &(*Materials)[Found];
	}
	Binding->MaterialParameterName = FName(*Parameter);
	Binding->NiagaraVariable = FNiagaraVariableBase(Type, FName(*Attribute));
	Binding->CacheValues(Target.Emitter);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("parameter"), Parameter);
	Payload->SetStringField(TEXT("attribute"), Attribute);
	Payload->SetStringField(TEXT("type"), _NiagaraHandler::MaterialTypeName(Type));
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRemoveMaterialBinding(const TSharedPtr<FJsonObject>& Params) const
{
	_NiagaraHandler::EmitterTarget Target;
	int32 Index = INDEX_NONE;
	UNiagaraRendererProperties* Renderer = nullptr;
	FUnrealMCPResult ErrorResult;
	if (!_NiagaraHandler::LoadRenderer(Params, Target, Index, Renderer, ErrorResult))
	{
		return ErrorResult;
	}
	TArray<FNiagaraMaterialAttributeBinding>* Materials = _NiagaraHandler::MaterialBindings(Renderer);
	if (!Materials)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Material bindings are only valid for sprite, mesh, and ribbon renderers"));
	}
	const FString Parameter = FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter"));
	if (Parameter.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parameter is required"));
	}
	int32 Found = INDEX_NONE;
	int32 Count = 0;
	for (int32 BindingIndex = 0; BindingIndex < Materials->Num(); ++BindingIndex)
	{
		if ((*Materials)[BindingIndex].MaterialParameterName == FName(*Parameter))
		{
			Found = BindingIndex;
			++Count;
		}
	}
	if (Count == 0)
	{
		TArray<FString> Names;
		Names.Reserve(Materials->Num());
		for (const FNiagaraMaterialAttributeBinding& Binding : *Materials)
		{
			Names.Add(Binding.MaterialParameterName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			FString::Printf(TEXT("Parameter '%s' was not found"), *Parameter)
				+ FUnrealMCPUtils::SuggestNames(Names, Parameter),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"),
				Parameter,
				FUnrealMCPUtils::SuggestNameMatches(Names, Parameter)));
	}
	if (Count > 1)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Parameter '%s' is not unique"), *Parameter));
	}
	FString Error;
	if (!_NiagaraHandler::BeginTargetEdit(Target, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Target.Emitter->Modify();
	Renderer->Modify();
	Materials->RemoveAt(Found);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_NiagaraHandler::AddTargetIdentity(Payload, Target);
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetStringField(TEXT("parameter"), Parameter);
	return _NiagaraHandler::FinishTarget(Target, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleListDataInterfaces(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	UNiagaraEmitter* EmitterAsset = Cast<UNiagaraEmitter>(Asset);
	if (!System && !EmitterAsset)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotNiagaraAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Niagara System or Niagara Emitter"), *Asset->GetPathName()));
	}

	const FString KindFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"));
	if (!KindFilter.IsEmpty()
		&& KindFilter != TEXT("all")
		&& KindFilter != TEXT("user_parameter")
		&& KindFilter != TEXT("module_input")
		&& KindFilter != TEXT("package"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("kind must be all, user_parameter, module_input, or package"));
	}
	const bool bIncludeModuleInputs = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_module_inputs"), true);
	const FString IdText = FUnrealMCPUtils::GetStringParam(Params, TEXT("id"));
	const FString NameText = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const bool bWantAllKinds = KindFilter.IsEmpty() || KindFilter == TEXT("all");
	const bool bWantUserParameters = bWantAllKinds || KindFilter == TEXT("user_parameter");
	const bool bWantModuleInputs = bWantAllKinds || KindFilter == TEXT("module_input");
	const bool bWantPackageRows = bWantAllKinds || KindFilter == TEXT("package");
	const double StartedAt = FPlatformTime::Seconds();
	int32 MaxObjects = 20000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_objects"), 20000, 1, 200000, MaxObjects, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxSeconds = 5.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.001, 30.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	_NiagaraHandler::ScanBudget Budget(MaxObjects, MaxSeconds);

	TArray<_NiagaraHandler::DataInterfaceRow> Rows;
	TSet<UNiagaraDataInterface*> Seen;
	TArray<TPair<UNiagaraEmitter*, TPair<FString, FString>>> Emitters;
	if (System)
	{
		if (!IdText.IsEmpty() || !NameText.IsEmpty())
		{
			const _NiagaraHandler::EmitterRef Found = _NiagaraHandler::FindEmitter(System, Params);
			if (Found.Index == INDEX_NONE)
			{
				return FUnrealMCPResult::Error(Found.Code, Found.Error, Found.Details);
			}
			const FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Found.Index);
			Emitters.Emplace(
				Handle.GetInstance(),
				TPair<FString, FString>(Handle.GetId().ToString(), Handle.GetName().ToString()));
		}
		else
		{
			for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
			{
				const FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Index);
				if (Handle.GetInstance())
				{
					Emitters.Emplace(
						Handle.GetInstance(),
						TPair<FString, FString>(Handle.GetId().ToString(), Handle.GetName().ToString()));
				}
			}
			if (bWantUserParameters)
			{
				_NiagaraHandler::CollectStoreDataInterfaces(
					System->GetExposedParameters(), TEXT("system"), FString(), FString(), Rows, Seen, Budget);
				_NiagaraHandler::CollectEditorParameterDataInterfaces(
					System->GetEditorParameters(), TEXT("system"), FString(), FString(), Rows, Seen, Budget);
			}
		}
	}
	else
	{
		if (!IdText.IsEmpty() || !NameText.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("id and name are only valid for a Niagara System"));
		}
		Emitters.Emplace(EmitterAsset, TPair<FString, FString>());
	}

	if (bWantUserParameters || bWantModuleInputs)
	{
		for (const TPair<UNiagaraEmitter*, TPair<FString, FString>>& Entry : Emitters)
		{
			_NiagaraHandler::CollectEmitterDataInterfaces(
				Entry.Key,
				Entry.Value.Key,
				Entry.Value.Value,
				bIncludeModuleInputs && bWantModuleInputs,
				Rows,
				Seen,
				Budget);
		}
	}
	if (bWantPackageRows)
	{
		_NiagaraHandler::CollectPackageDataInterfaces(Asset, Rows, Seen, Budget);
	}

	if (!KindFilter.IsEmpty() && KindFilter != TEXT("all"))
	{
		Rows = Rows.FilterByPredicate([&KindFilter](const _NiagaraHandler::DataInterfaceRow& Row)
		{
			return Row.Kind == KindFilter;
		});
	}
	Rows.Sort([](const _NiagaraHandler::DataInterfaceRow& A, const _NiagaraHandler::DataInterfaceRow& B)
	{
		if (A.EmitterName != B.EmitterName)
		{
			return A.EmitterName < B.EmitterName;
		}
		if (A.Kind != B.Kind)
		{
			return A.Kind < B.Kind;
		}
		if (A.Stage != B.Stage)
		{
			return A.Stage < B.Stage;
		}
		if (A.ModuleIndex != B.ModuleIndex)
		{
			return A.ModuleIndex < B.ModuleIndex;
		}
		return A.Name < B.Name;
	});

	static const TArray<FString> RowFields = {
		TEXT("name"),
		TEXT("parameter"),
		TEXT("type"),
		TEXT("di_class"),
		TEXT("kind"),
		TEXT("scope"),
		TEXT("emitter_id"),
		TEXT("emitter_name"),
		TEXT("stage"),
		TEXT("module_index"),
		TEXT("module_name"),
		TEXT("input"),
		TEXT("outer"),
		TEXT("asset"),
		TEXT("assets"),
		TEXT("asset_class"),
		TEXT("source"),
		TEXT("supported"),
	};
	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet Fields;
	if (bHasFields)
	{
		FString FieldsError;
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), RowFields, Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
	}
	else
	{
		static const TArray<FString> CompactFields = {
			TEXT("name"),
			TEXT("type"),
			TEXT("kind"),
			TEXT("emitter_name"),
			TEXT("asset"),
			TEXT("assets"),
			TEXT("source"),
			TEXT("supported"),
		};
		Fields.bAll = false;
		for (const FString& Field : CompactFields)
		{
			Fields.Fields.Add(Field);
		}
	}

	const int32 Total = Rows.Num();
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	const int32 PageEnd = Limit <= 0 ? Total : FMath::Min(EffectiveOffset + Limit, Total);
	TArray<TSharedPtr<FJsonValue>> Items;
	Items.Reserve(FMath::Max(0, PageEnd - EffectiveOffset));
	for (int32 Index = EffectiveOffset; Index < PageEnd; ++Index)
	{
		TSharedPtr<FJsonObject> Json = _NiagaraHandler::DataInterfaceRowJson(Rows[Index]);
		Items.Add(MakeShared<FJsonValueObject>(FUnrealMCPUtils::ProjectObject(Json, Fields)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetNumberField(TEXT("emitters_scanned"), Emitters.Num());
	Payload->SetNumberField(TEXT("scanned_objects"), Budget.Scanned);
	Payload->SetBoolField(TEXT("scan_truncated"), Budget.bStopped);
	Payload->SetBoolField(TEXT("total_exact"), !Budget.bStopped);
	Payload->SetStringField(TEXT("stopped_reason"), Budget.Reason);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartedAt) * 1000.0);
	Payload->SetArrayField(TEXT("data_interfaces"), Items);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Items.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}
