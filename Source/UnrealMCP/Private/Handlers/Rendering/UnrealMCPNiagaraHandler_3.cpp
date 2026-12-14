#include "Handlers/Rendering/UnrealMCPNiagaraHandler.h"
#include "Handlers/Rendering/UnrealMCPNiagaraHandlerShared.h"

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

namespace _NiagaraHandler
{
void CollectEmitterScripts(UNiagaraEmitter* Emitter, TArray<UNiagaraScript*>& OutScripts){
		OutScripts.Reset();
		if (!Emitter)
		{
			return;
		}
		Emitter->ForEachScript([&OutScripts](UNiagaraScript* Script)
		{
			if (Script)
			{
				OutScripts.AddUnique(Script);
			}
		});
#if WITH_EDITORONLY_DATA
		if (Emitter->EmitterSpawnScriptProps.Script)
		{
			OutScripts.AddUnique(Emitter->EmitterSpawnScriptProps.Script);
		}
		if (Emitter->EmitterUpdateScriptProps.Script)
		{
			OutScripts.AddUnique(Emitter->EmitterUpdateScriptProps.Script);
		}
#endif
		for (UNiagaraSimulationStageBase* Stage : Emitter->GetSimulationStages())
		{
			if (Stage && Stage->Script)
			{
				OutScripts.AddUnique(Stage->Script);
			}
		}
	}

void CollectEmitterDataInterfaces(
		UNiagaraEmitter* Emitter,
		const FString& EmitterId,
		const FString& EmitterName,
		bool bIncludeModuleInputs,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget){
		if (!Emitter)
		{
			return;
		}
		CollectEditorParameterDataInterfaces(
			Emitter->GetEditorParameters(), TEXT("emitter"), EmitterId, EmitterName, Rows, Seen, Budget);
		TArray<UNiagaraScript*> Scripts;
		CollectEmitterScripts(Emitter, Scripts);
		for (UNiagaraScript* Script : Scripts)
		{
			if (!Budget.Consume())
			{
				return;
			}
			CollectStoreDataInterfaces(
				Script->RapidIterationParameters, TEXT("emitter"), EmitterId, EmitterName, Rows, Seen, Budget);
		}
		if (!bIncludeModuleInputs)
		{
			return;
		}

		TArray<FString> StageNames;
		for (const TCHAR* StageName : {TEXT("emitter_spawn"), TEXT("emitter_update"), TEXT("particle_spawn"), TEXT("particle_update")})
		{
			StageNames.Add(StageName);
		}
		TArray<UNiagaraScript*> StageScripts;
		StageScripts.SetNumZeroed(StageNames.Num());
		for (int32 Index = 0; Index < StageNames.Num(); ++Index)
		{
			FString Code;
			FString Error;
			UNiagaraScript* Script = nullptr;
			if (FindStageScript(
				Emitter, StageNames[Index], TSharedPtr<FJsonObject>(), Script, Code, Error))
			{
				StageScripts[Index] = Script;
			}
		}
		const TArray<FNiagaraEventScriptProperties>& Events = Emitter->GetEventHandlers();
		for (const FNiagaraEventScriptProperties& Event : Events)
		{
			if (Event.Script)
			{
				StageNames.Add(TEXT("event"));
				StageScripts.Add(Event.Script);
			}
		}
		for (UNiagaraSimulationStageBase* Stage : Emitter->GetSimulationStages())
		{
			if (Stage && Stage->Script)
			{
				StageNames.Add(TEXT("simulation_stage"));
				StageScripts.Add(Stage->Script);
			}
		}

		for (int32 StageIndex = 0; StageIndex < StageScripts.Num(); ++StageIndex)
		{
			UNiagaraScript* Script = StageScripts[StageIndex];
			if (!Script)
			{
				continue;
			}
			if (!Budget.Consume())
			{
				return;
			}
			UNiagaraGraph* Graph = nullptr;
			UNiagaraNodeOutput* Output = nullptr;
			TArray<UNiagaraNodeFunctionCall*> Modules;
			if (!CollectModules(Script, Graph, Output, Modules))
			{
				continue;
			}
			for (int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ++ModuleIndex)
			{
				UNiagaraNodeFunctionCall* Module = Modules[ModuleIndex];
				if (!Module)
				{
					continue;
				}
				if (!Budget.Consume())
				{
					return;
				}
				TArray<ResolvedInput> Inputs;
				CollectInputs(Emitter, Script, *Module, Inputs);
				for (const ResolvedInput& Input : Inputs)
				{
					if (!Budget.Consume())
					{
						return;
					}
					const UClass* DataClass = Input.Type.GetClass();
					if (!IsAssetDataClass(DataClass))
					{
						continue;
					}
					const FNiagaraParameterHandle Aliased = AliasedInputHandle(
						*Module,
						Input.DefaultPin
							? FNiagaraParameterHandle(Input.DefaultPin->PinName)
							: FNiagaraParameterHandle(*Input.Name));
					UEdGraphPin* OverridePin = FindOverridePin(*Module, Aliased);
					UNiagaraDataInterface* Data = LinkedDataInterface(Input.DefaultPin, OverridePin);
					if (!Data)
					{
						Data = DefaultDataInterface(*Module, Input.Name);
					}
					DataInterfaceRow Row = MakeDataInterfaceRow(
						Data,
						Input.Name,
						TEXT("module_input"),
						TEXT("emitter"),
						EmitterId,
						EmitterName,
						TEXT("module_input"));
					Row.DataClass = DataClass;
					Row.Stage = StageNames[StageIndex];
					Row.ModuleIndex = ModuleIndex;
					Row.ModuleName = Module->GetFunctionName();
					Row.Input = Input.Name;
					AddDataInterfaceRow(Rows, Seen, Row, false);
					if (Row.Data)
					{
						Seen.Add(Row.Data);
					}
				}
			}
		}
	}

void CollectPackageDataInterfaces(
		UObject* Asset,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget){
		UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
		if (!Package)
		{
			return;
		}
		ForEachObjectWithPackage(Package, [&Rows, &Seen, &Budget](UObject* Object)
		{
			if (!Budget.Consume())
			{
				return false;
			}
			if (!Object
				|| Object->HasAnyFlags(RF_Transient | RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				return true;
			}
			UNiagaraDataInterface* Data = Cast<UNiagaraDataInterface>(Object);
			if (Data && !Seen.Contains(Data))
			{
				AddDataInterfaceRow(
					Rows,
					Seen,
					MakeDataInterfaceRow(
						Data,
						Data->GetName(),
						TEXT("package"),
						TEXT("package"),
						FString(),
						FString(),
						TEXT("package")),
					true);
			}
			return true;
		}, true);
	}

void CollectDataInterfaceCandidates(
		UObject* Asset,
		const FString& ShortName,
		TArray<UNiagaraDataInterface*>& OutData,
		TArray<FString>& OutNames,
		TArray<FString>& OutSources,
		ScanBudget& Budget){
		TSet<UNiagaraDataInterface*> Seen;
		auto Consider = [&OutData, &OutNames, &OutSources, &Seen, &ShortName](
			UNiagaraDataInterface* Data,
			const FString& FullName,
			const TCHAR* Source)
		{
			const FString Name = ShortUserName(FullName);
			if (Name.IsEmpty())
			{
				return;
			}
			OutNames.AddUnique(Name);
			if (!Data || !Name.Equals(ShortName, ESearchCase::IgnoreCase))
			{
				return;
			}
			if (!Seen.Contains(Data))
			{
				Seen.Add(Data);
				OutData.Add(Data);
				OutSources.Add(Source);
			}
		};

		const auto CollectStore = [&Consider, &Budget](FNiagaraParameterStore& Store)
		{
			TArray<FNiagaraVariable> Variables;
			Store.GetParameters(Variables);
			for (const FNiagaraVariable& Variable : Variables)
			{
				if (!Budget.Consume())
				{
					return;
				}
				if (!Variable.GetType().IsValid() || !Variable.GetType().IsDataInterface())
				{
					continue;
				}
				Consider(Store.GetDataInterface(Variable), Variable.GetName().ToString(), TEXT("parameter_store"));
			}
		};
		const auto CollectAdapter = [&Consider, &Budget](UObject* Adapter)
		{
			ForEachEditorParameterDataInterface(
				Adapter,
				[&Consider](const FNiagaraVariable& Variable, UNiagaraDataInterface* Data)
				{
					Consider(Data, Variable.GetName().ToString(), TEXT("editor_parameter"));
				},
				&Budget);
		};

		if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
		{
			CollectStore(System->GetExposedParameters());
			CollectAdapter(System->GetEditorParameters());
		}
		else if (UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(Asset))
		{
			CollectAdapter(Emitter->GetEditorParameters());
			TArray<UNiagaraScript*> Scripts;
			CollectEmitterScripts(Emitter, Scripts);
			for (UNiagaraScript* Script : Scripts)
			{
				CollectStore(Script->RapidIterationParameters);
			}
		}

		UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
		if (Package)
		{
			ForEachObjectWithPackage(Package, [&Consider, &ShortName, &Budget](UObject* Object)
			{
				if (!Budget.Consume())
				{
					return false;
				}
				if (!Object || Object->HasAnyFlags(RF_Transient | RF_ClassDefaultObject | RF_ArchetypeObject))
				{
					return true;
				}
				if (UNiagaraDataInterface* Data = Cast<UNiagaraDataInterface>(Object))
				{
					if (Data->GetName().Equals(ShortName, ESearchCase::IgnoreCase))
					{
						Consider(Data, ShortName, TEXT("package"));
					}
				}
				return true;
			}, true);
		}
	}

bool NormalizeAssetPath(const FString& Input, FString& OutObjectPath, FString& OutPackagePath){
		FString Path = Input;
		Path.TrimStartAndEndInline();
		if (Path.IsEmpty() || Path.Contains(TEXT("*")) || Path.Contains(TEXT(":")))
		{
			return false;
		}
		if (Path.EndsWith(TEXT("_C")))
		{
			Path.LeftChopInline(2);
		}
		if (!Path.StartsWith(TEXT("/Game/")) && !Path.StartsWith(TEXT("/Engine/")))
		{
			return false;
		}
		const int32 DotIndex = Path.Find(TEXT("."), ESearchCase::CaseSensitive);
		if (DotIndex != INDEX_NONE)
		{
			OutObjectPath = Path;
			OutPackagePath = Path.Left(DotIndex);
		}
		else
		{
			OutPackagePath = Path;
			OutObjectPath = Path + TEXT(".") + FPackageName::GetShortName(Path);
		}
		return true;
	}

bool AssetPathMatches(
		const FString& Path,
		const FString& ObjectPath,
		const FString& PackagePath){
		return !Path.IsEmpty()
			&& (Path.Equals(ObjectPath, ESearchCase::CaseSensitive)
				|| Path.Equals(PackagePath, ESearchCase::CaseSensitive));
	}

int32 CountDataInterfaceReferences(
		UObject* Asset,
		const FString& SourceObjectPath,
		const FString& SourcePackagePath){
		UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
		if (!Package)
		{
			return 0;
		}
		int32 Count = 0;
		ForEachObjectWithPackage(Package, [&Count, &SourceObjectPath, &SourcePackagePath](UObject* Object)
		{
			UNiagaraDataInterface* Data = Cast<UNiagaraDataInterface>(Object);
			if (!Data)
			{
				return true;
			}
			TArray<const DataAssetProperty*> Properties;
			FindDataAssetProperties(Data->GetClass(), Properties);
			for (const DataAssetProperty* Property : Properties)
			{
				const FString Path = ReadAssetPropertyPath(Data, Property->Property);
				if (AssetPathMatches(Path, SourceObjectPath, SourcePackagePath))
				{
					++Count;
				}
			}
			return true;
		}, true);
		return Count;
	}
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create_system")) return HandleCreateSystem(Params);
	if (Method == TEXT("create_emitter")) return HandleCreateEmitter(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_emitters")) return HandleListEmitters(Params);
	if (Method == TEXT("add_emitter")) return HandleAddEmitter(Params);
	if (Method == TEXT("remove_emitter")) return HandleRemoveEmitter(Params);
	if (Method == TEXT("set_emitter")) return HandleSetEmitter(Params);
	if (Method == TEXT("compile")) return HandleCompile(Params);
	if (Method == TEXT("list_parameters")) return HandleListParameters(Params);
	if (Method == TEXT("add_parameter")) return HandleAddParameter(Params);
	if (Method == TEXT("set_parameter")) return HandleSetParameter(Params);
	if (Method == TEXT("remove_parameter")) return HandleRemoveParameter(Params);
	if (Method == TEXT("list_data_interfaces")) return HandleListDataInterfaces(Params);
	if (Method == TEXT("set_data_interface_asset")) return HandleSetDataInterfaceAsset(Params);
	if (Method == TEXT("repoint_asset")) return HandleRepointAsset(Params);
	if (Method == TEXT("list_modules")) return HandleListModules(Params);
	if (Method == TEXT("list_module_inputs")) return HandleListModuleInputs(Params);
	if (Method == TEXT("add_module")) return HandleAddModule(Params);
	if (Method == TEXT("remove_module")) return HandleRemoveModule(Params);
	if (Method == TEXT("set_module")) return HandleSetModule(Params);
	if (Method == TEXT("set_module_input")) return HandleSetModuleInput(Params);
	if (Method == TEXT("list_renderers")) return HandleListRenderers(Params);
	if (Method == TEXT("add_renderer")) return HandleAddRenderer(Params);
	if (Method == TEXT("remove_renderer")) return HandleRemoveRenderer(Params);
	if (Method == TEXT("set_renderer")) return HandleSetRenderer(Params);
	if (Method == TEXT("list_renderer_bindings")) return HandleListRendererBindings(Params);
	if (Method == TEXT("set_renderer_binding")) return HandleSetRendererBinding(Params);
	if (Method == TEXT("set_material_binding")) return HandleSetMaterialBinding(Params);
	if (Method == TEXT("remove_material_binding")) return HandleRemoveMaterialBinding(Params);
	if (Method == TEXT("link_module_input")) return HandleLinkModuleInput(Params);
	if (Method == TEXT("set_dynamic_input")) return HandleSetDynamicInput(Params);
	if (Method == TEXT("set_module_curve")) return HandleSetModuleCurve(Params);
	if (Method == TEXT("set_module_data")) return HandleSetModuleData(Params);
	if (Method == TEXT("list_events")) return HandleListEvents(Params);
	if (Method == TEXT("add_event")) return HandleAddEvent(Params);
	if (Method == TEXT("set_event")) return HandleSetEvent(Params);
	if (Method == TEXT("remove_event")) return HandleRemoveEvent(Params);
	if (Method == TEXT("list_simulation_stages")) return HandleListSimulationStages(Params);
	if (Method == TEXT("add_simulation_stage")) return HandleAddSimulationStage(Params);
	if (Method == TEXT("set_simulation_stage")) return HandleSetSimulationStage(Params);
	if (Method == TEXT("remove_simulation_stage")) return HandleRemoveSimulationStage(Params);
	if (Method == TEXT("script_get_info")) return HandleScriptGetInfo(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UObject* FUnrealMCPNiagaraHandler::LoadObjectAsset(const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		OutError = TEXT("Exact asset path is required");
		return nullptr;
	}
	return FUnrealMCPUtils::LoadAsset(Path, OutError);
}

UNiagaraSystem* FUnrealMCPNiagaraHandler::LoadSystem(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const
{
	UObject* Asset = LoadObjectAsset(Params, OutError);
	if (!Asset)
	{
		OutCode = TEXT("AssetNotFound");
		return nullptr;
	}
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System)
	{
		OutCode = Asset->IsA(UNiagaraEmitter::StaticClass()) ? TEXT("NotNiagaraSystem") : TEXT("NotNiagaraAsset");
		OutError = FString::Printf(TEXT("Asset '%s' is not a Niagara System"), *Asset->GetPathName());
		return nullptr;
	}
	return System;
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleScriptGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString LoadError;
	UObject* Asset = LoadObjectAsset(Params, LoadError);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError);
	}
	UNiagaraScript* Script = Cast<UNiagaraScript>(Asset);
	if (!Script)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotNiagaraScript"),
			FString::Printf(TEXT("Asset '%s' is not a Niagara Script"), *Asset->GetPathName()));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Script->GetName());
	Payload->SetStringField(TEXT("path"), Script->GetPathName());
	Payload->SetStringField(TEXT("class"), TEXT("NiagaraScript"));
	const UEnum* UsageEnum = StaticEnum<ENiagaraScriptUsage>();
	Payload->SetStringField(
		TEXT("usage"),
		UsageEnum ? UsageEnum->GetNameStringByValue(static_cast<int64>(Script->GetUsage())) : FString());
	Payload->SetStringField(TEXT("usage_id"), Script->GetUsageId().ToString());

	if (const FVersionedNiagaraScriptData* Data = Script->GetLatestScriptData())
	{
		Payload->SetStringField(TEXT("description"), Data->Description.ToString());
		Payload->SetNumberField(TEXT("module_usage_bitmask"), Data->ModuleUsageBitmask);
		Payload->SetBoolField(TEXT("deprecated"), Data->bDeprecated != 0);
		Payload->SetStringField(TEXT("deprecation_message"), Data->DeprecationMessage.ToString());
		Payload->SetBoolField(TEXT("experimental"), Data->bExperimental != 0);
		Payload->SetStringField(TEXT("experimental_message"), Data->ExperimentalMessage.ToString());
		Payload->SetBoolField(TEXT("suggested"), Data->bSuggested);
		Payload->SetStringField(TEXT("category"), Data->Category.ToString());
		Payload->SetStringField(TEXT("keywords"), Data->Keywords.ToString());
		const UEnum* VisibilityEnum = StaticEnum<ENiagaraScriptLibraryVisibility>();
		Payload->SetStringField(
			TEXT("library_visibility"),
			VisibilityEnum
				? VisibilityEnum->GetNameStringByValue(static_cast<int64>(Data->LibraryVisibility))
				: FString());
		Payload->SetNumberField(TEXT("version_major"), Data->Version.MajorVersion);
		Payload->SetNumberField(TEXT("version_minor"), Data->Version.MinorVersion);
		Payload->SetStringField(TEXT("version_guid"), Data->Version.VersionGuid.ToString());

		TArray<TSharedPtr<FJsonValue>> ProvidedDependencies;
		for (const FName& Dependency : Data->ProvidedDependencies)
		{
			ProvidedDependencies.Add(MakeShared<FJsonValueString>(Dependency.ToString()));
		}
		Payload->SetArrayField(TEXT("provided_dependencies"), ProvidedDependencies);
		Payload->SetNumberField(
			TEXT("provided_dependencies_total"), Data->ProvidedDependencies.Num());

		TSharedPtr<FJsonObject> MetaData = MakeShared<FJsonObject>();
		for (const TPair<FName, FString>& Entry : Data->ScriptMetaData)
		{
			MetaData->SetStringField(Entry.Key.ToString(), Entry.Value);
		}
		Payload->SetObjectField(TEXT("script_meta_data"), MetaData);
	}

#if WITH_EDITORONLY_DATA
	const UEnum* CompileStatusEnum = StaticEnum<ENiagaraScriptCompileStatus>();
	Payload->SetStringField(
		TEXT("compile_status"),
		CompileStatusEnum
			? CompileStatusEnum->GetNameStringByValue(
				static_cast<int64>(Script->GetLastCompileStatus()))
			: FString());
#endif

	TArray<FNiagaraVariable> Parameters;
	Script->RapidIterationParameters.GetParameters(Parameters);
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 200;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 200, 0, 1000, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0 ? 1000 : RawLimit;

	auto AddVariables = [&Payload, Offset, Limit](
		const TArray<FNiagaraVariable>& Variables,
		const TCHAR* Field,
		const TCHAR* TotalField,
		bool bPageWithOffset)
	{
		const int32 Total = Variables.Num();
		const int32 Start = bPageWithOffset ? FMath::Clamp(Offset, 0, Total) : 0;
		const int32 End = FMath::Min(Total, Start + Limit);
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 Index = Start; Index < End; ++Index)
		{
			const FNiagaraVariable& Variable = Variables[Index];
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Variable.GetName().ToString());
			Row->SetStringField(TEXT("type"), Variable.GetType().GetName());
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(Field, Rows);
		Payload->SetNumberField(TotalField, Total);
		const bool bTruncated = End < Total;
		Payload->SetBoolField(
			*FString::Printf(TEXT("%s_truncated"), Field),
			bTruncated);
		return bTruncated;
	};

	bool bAnyTruncated = AddVariables(
		Parameters, TEXT("rapid_iteration_parameters"), TEXT("rapid_iteration_parameters_total"), true);
	const FNiagaraVMExecutableData& VM = Script->GetVMExecutableData();
	bAnyTruncated |= AddVariables(VM.Parameters.Parameters, TEXT("parameters"), TEXT("parameters_total"), true);
	bAnyTruncated |= AddVariables(
		VM.InternalParameters.Parameters, TEXT("internal_parameters"), TEXT("internal_parameters_total"), false);
	bAnyTruncated |= AddVariables(VM.Attributes, TEXT("attributes"), TEXT("attributes_total"), false);

	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(
		TEXT("count"), (Payload->GetArrayField(TEXT("rapid_iteration_parameters"))).Num());
	Payload->SetBoolField(TEXT("truncated"), bAnyTruncated);
	return FUnrealMCPResult::Ok(Payload);
}
