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
void KillSystemInstances(const UNiagaraSystem* System){
		if (!System)
		{
			return;
		}
		for (TObjectIterator<UNiagaraComponent> It; It; ++It)
		{
			if (It->GetAsset() != System)
			{
				continue;
			}
			UWorld* ComponentWorld = It->GetWorld();
			if (ComponentWorld
				&& (ComponentWorld->WorldType == EWorldType::PIE || ComponentWorld->WorldType == EWorldType::Game))
			{
				// Editing an asset must not stop instances owned by a running play session.
				continue;
			}
			It->DestroyInstance();
		}
	}

void SyncOverview(UNiagaraSystem* System){
		if (!System)
		{
			return;
		}
		if (UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData()))
		{
			EditorData->SynchronizeOverviewGraphWithSystem(*System);
		}
	}

void RemoveEmitterGraphNodes(UNiagaraSystem* System, const FGuid& HandleId){
		UNiagaraScript* SpawnScript = System ? System->GetSystemSpawnScript() : nullptr;
		UNiagaraScriptSource* Source = SpawnScript ? Cast<UNiagaraScriptSource>(SpawnScript->GetLatestSource()) : nullptr;
		UEdGraph* Graph = Source ? Source->NodeGraph : nullptr;
		if (!Graph)
		{
			return;
		}

		Graph->Modify();
		TArray<UEdGraphNode*> NodesToRemove;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node || Node->GetClass()->GetName() != TEXT("NiagaraNodeEmitter"))
			{
				continue;
			}
			FStructProperty* IdProperty = CastField<FStructProperty>(Node->GetClass()->FindPropertyByName(TEXT("EmitterHandleId")));
			const FGuid* NodeId = (IdProperty && IdProperty->Struct == TBaseStructure<FGuid>::Get())
				? IdProperty->ContainerPtrToValuePtr<FGuid>(Node)
				: nullptr;
			if (NodeId && *NodeId == HandleId)
			{
				NodesToRemove.Add(Node);
			}
		}

		for (UEdGraphNode* Node : NodesToRemove)
		{
			UEdGraphPin* InputPin = nullptr;
			UEdGraphPin* OutputPin = nullptr;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin)
				{
					continue;
				}
				if (Pin->Direction == EGPD_Input && !InputPin)
				{
					InputPin = Pin;
				}
				else if (Pin->Direction == EGPD_Output && !OutputPin)
				{
					OutputPin = Pin;
				}
			}
			UEdGraphPin* InputLinked = (InputPin && InputPin->LinkedTo.Num() == 1) ? InputPin->LinkedTo[0] : nullptr;
			UEdGraphPin* OutputLinked = (OutputPin && OutputPin->LinkedTo.Num() == 1) ? OutputPin->LinkedTo[0] : nullptr;
			Node->Modify();
			Node->DestroyNode();
			if (InputLinked && OutputLinked)
			{
				InputLinked->MakeLinkTo(OutputLinked);
			}
		}
		Graph->NotifyGraphChanged();
	}

FString SourceEmitterPath(const FNiagaraEmitterHandle& Handle){
		UNiagaraEmitter* Instance = Handle.GetInstance();
		UNiagaraEmitter* Parent = Instance ? Instance->GetParent() : nullptr;
		if (Parent && Parent->IsAsset())
		{
			return Parent->GetPathName();
		}
		return FString();
	}

TSharedPtr<FJsonObject> EmitterHandleJson(const FNiagaraEmitterHandle& Handle){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("id"), Handle.GetId().ToString());
		Json->SetStringField(TEXT("name"), Handle.GetName().ToString());
		Json->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		Json->SetStringField(TEXT("source"), SourceEmitterPath(Handle));
		return Json;
	}

void AddSystemState(const TSharedPtr<FJsonObject>& Payload, const UNiagaraSystem* System){
		Payload->SetBoolField(TEXT("valid"), System && System->IsValid());
		Payload->SetBoolField(TEXT("ready"), System && System->IsReadyToRun());
	}

TSharedPtr<FJsonObject> NiagaraInfoJson(UObject* Asset){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Asset->GetPathName());
		Payload->SetStringField(TEXT("name"), Asset->GetName());
		if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
		{
			TArray<FNiagaraVariable> UserParameters;
			System->GetExposedParameters().GetUserParameters(UserParameters);
			Payload->SetStringField(TEXT("type"), TEXT("system"));
			Payload->SetNumberField(TEXT("emitter_count"), System->GetNumEmitters());
			Payload->SetNumberField(TEXT("parameter_count"), UserParameters.Num());
			UNiagaraEffectType* EffectType = System->GetEffectType();
			Payload->SetStringField(TEXT("effect_type"), EffectType ? EffectType->GetPathName() : FString());
			AddSystemState(Payload, System);
			return Payload;
		}

		UNiagaraEmitter* Emitter = CastChecked<UNiagaraEmitter>(Asset);
		UNiagaraEmitter* Parent = Emitter->GetParent();
		Payload->SetStringField(TEXT("type"), TEXT("emitter"));
		Payload->SetStringField(TEXT("parent"), (Parent && Parent->IsAsset()) ? Parent->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("sim_target"),
			Emitter->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("gpu") : TEXT("cpu"));
		Payload->SetStringField(TEXT("unique_name"), Emitter->GetUniqueEmitterName());
		Payload->SetNumberField(TEXT("renderer_count"), Emitter->GetRenderers().Num());
		return Payload;
	}

void CompileSystem(UNiagaraSystem* System, bool bCompile, bool bRequest){
		if (!System || !bCompile)
		{
			return;
		}
		if (bRequest)
		{
			System->RequestCompile(true);
		}
		System->WaitForCompilationComplete();
	}

FUnrealMCPResult FinishNewSystem(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload){
		if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
		{
			CompileSystem(System, FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true), false);
			AddSystemState(Payload, System);
		}
		return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, true);
	}

FUnrealMCPResult FinishExisting(UNiagaraSystem* System, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload){
		CompileSystem(System, FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true), true);
		AddSystemState(Payload, System);
		return FUnrealMCPUtils::FinishAssetWrite(System, Params, Payload);
	}

FString ShortUserName(const FString& Name){
		return Name.StartsWith(TEXT("User.")) ? Name.RightChop(5) : Name;
	}

TArray<FString> UserParameterNames(const FNiagaraUserRedirectionParameterStore& Store){
		TArray<FNiagaraVariable> Parameters;
		Store.GetUserParameters(Parameters);
		TArray<FString> Names;
		Names.Reserve(Parameters.Num());
		for (const FNiagaraVariable& Parameter : Parameters)
		{
			Names.Add(ShortUserName(Parameter.GetName().ToString()));
		}
		return Names;
	}

FString ParameterNotFoundMessage(
		const FString& Name,
		const FNiagaraUserRedirectionParameterStore& Store){
		return FString::Printf(TEXT("Parameter '%s' was not found"), *Name)
			+ FUnrealMCPUtils::SuggestNames(UserParameterNames(Store), Name);
	}

bool ValidateUserName(const FString& Name, FString& OutCode, FString& OutError){
		if (Name.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("name is required");
			return false;
		}
		if (Name.Contains(TEXT(".")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("name must not contain a namespace");
			return false;
		}
		const FString FullName = TEXT("User.") + Name;
		if (FullName.Len() >= FNiagaraConstants::MaxParameterLength)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("name cannot exceed %d characters"), FNiagaraConstants::MaxParameterLength - 5);
			return false;
		}
		return true;
	}

UserParamType ClassifyType(const FNiagaraTypeDefinition& Type){
		UserParamType Result;
		if (!Type.IsValid() || Type.IsDataInterface() || (Type.GetStruct() && Type.IsUObject()))
		{
			Result.Name = Type.IsValid() ? Type.GetName() : TEXT("invalid");
			return Result;
		}
		if (Type == FNiagaraTypeDefinition::GetBoolDef() && Type.GetSize() == sizeof(FNiagaraBool))
		{
			Result.Kind = UserParamKind::Bool;
			Result.Name = TEXT("bool");
		}
		else if (Type == FNiagaraTypeDefinition::GetIntDef() && Type.GetSize() == sizeof(int32))
		{
			Result.Kind = UserParamKind::Int;
			Result.Name = TEXT("int");
		}
		else if (Type == FNiagaraTypeDefinition::GetFloatDef() && Type.GetSize() == sizeof(float))
		{
			Result.Kind = UserParamKind::Float;
			Result.Name = TEXT("float");
		}
		else if (Type == FNiagaraTypeDefinition::GetVec2Def() && Type.GetSize() == sizeof(FVector2D))
		{
			Result.Kind = UserParamKind::Vec2;
			Result.Name = TEXT("vec2");
		}
		else if (Type == FNiagaraTypeDefinition::GetVec3Def() && Type.GetSize() == sizeof(FVector))
		{
			Result.Kind = UserParamKind::Vec3;
			Result.Name = TEXT("vec3");
		}
		else if (Type == FNiagaraTypeDefinition::GetVec4Def() && Type.GetSize() == sizeof(FVector4))
		{
			Result.Kind = UserParamKind::Vec4;
			Result.Name = TEXT("vec4");
		}
		else if (Type == FNiagaraTypeDefinition::GetColorDef() && Type.GetSize() == sizeof(FLinearColor))
		{
			Result.Kind = UserParamKind::Color;
			Result.Name = TEXT("color");
		}
		else if (Type == FNiagaraTypeDefinition::GetQuatDef() && Type.GetSize() == sizeof(FQuat))
		{
			Result.Kind = UserParamKind::Quat;
			Result.Name = TEXT("quat");
		}
		else if (Type.IsEnum() && Type.GetEnum() && Type.GetSize() == sizeof(int32))
		{
			Result.Kind = UserParamKind::Enum;
			Result.Enum = Type.GetEnum();
			Result.Name = Result.Enum->GetPathName();
		}
		else
		{
			Result.Name = Type.GetName();
		}
		return Result;
	}

bool ResolveUserType(const FString& TypeName, FNiagaraTypeDefinition& OutType, FString& OutCode, FString& OutError){
		if (TypeName.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("type is required");
			return false;
		}
		if (TypeName == TEXT("bool"))
		{
			OutType = FNiagaraTypeDefinition::GetBoolDef();
		}
		else if (TypeName == TEXT("int"))
		{
			OutType = FNiagaraTypeDefinition::GetIntDef();
		}
		else if (TypeName == TEXT("float"))
		{
			OutType = FNiagaraTypeDefinition::GetFloatDef();
		}
		else if (TypeName == TEXT("vec2"))
		{
			OutType = FNiagaraTypeDefinition::GetVec2Def();
		}
		else if (TypeName == TEXT("vec3"))
		{
			OutType = FNiagaraTypeDefinition::GetVec3Def();
		}
		else if (TypeName == TEXT("vec4"))
		{
			OutType = FNiagaraTypeDefinition::GetVec4Def();
		}
		else if (TypeName == TEXT("color"))
		{
			OutType = FNiagaraTypeDefinition::GetColorDef();
		}
		else if (TypeName == TEXT("quat"))
		{
			OutType = FNiagaraTypeDefinition::GetQuatDef();
		}
		else if (TypeName == TEXT("vector_field"))
		{
			OutType = FNiagaraTypeDefinition(UNiagaraDataInterfaceVectorField::StaticClass());
		}
		else if (TypeName == TEXT("audio"))
		{
			OutType = FNiagaraTypeDefinition(UNiagaraDataInterfaceAudioPlayer::StaticClass());
		}
		else
		{
			FString ClassError;
			UClass* DataInterfaceClass = FUnrealMCPUtils::ResolveClass(TypeName, ClassError);
			if (DataInterfaceClass && DataInterfaceClass->IsChildOf(UNiagaraDataInterface::StaticClass()))
			{
				OutType = FNiagaraTypeDefinition(DataInterfaceClass);
			}
			else
			{
				FString EnumError;
				UEnum* Enum = FUnrealMCPUtils::ResolveEnum(TypeName, EnumError);
				if (!Enum)
				{
					OutCode = TEXT("UnsupportedType");
					OutError = FString::Printf(TEXT("Unsupported parameter type '%s'"), *TypeName);
					return false;
				}
				OutType = FNiagaraTypeDefinition(Enum);
			}
		}
		const bool bDataInterface = OutType.IsValid() && OutType.IsDataInterface();
		if (!bDataInterface && ClassifyType(OutType).Kind == UserParamKind::Unsupported)
		{
			OutCode = TEXT("UnsupportedType");
			OutError = FString::Printf(TEXT("Unsupported parameter type '%s'"), *TypeName);
			return false;
		}
		return true;
	}

bool FindUserParameterCopy(const FNiagaraUserRedirectionParameterStore& Store, const FString& Name, FNiagaraVariable& OutVariable){
		TArray<FNiagaraVariable> Parameters;
		Store.GetUserParameters(Parameters);
		for (const FNiagaraVariable& Parameter : Parameters)
		{
			if (ShortUserName(Parameter.GetName().ToString()) == Name)
			{
				OutVariable = Parameter;
				return true;
			}
		}
		return false;
	}

TSharedPtr<FJsonObject> Vector4Json(float X, float Y, float Z, float W){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), X);
		Json->SetNumberField(TEXT("y"), Y);
		Json->SetNumberField(TEXT("z"), Z);
		Json->SetNumberField(TEXT("w"), W);
		return Json;
	}

TSharedPtr<FJsonObject> ParameterJson(const FNiagaraUserRedirectionParameterStore& Store, const FNiagaraVariable& Variable){
		const FString Name = ShortUserName(Variable.GetName().ToString());
		const UserParamType Type = ClassifyType(Variable.GetType());
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Name);
		Json->SetStringField(TEXT("type"), Type.Name);
		Json->SetBoolField(TEXT("supported"), Type.Kind != UserParamKind::Unsupported);
		if (Type.Kind == UserParamKind::Unsupported || Store.IndexOf(Variable) == INDEX_NONE)
		{
			return Json;
		}

		switch (Type.Kind)
		{
		case UserParamKind::Bool:
			Json->SetBoolField(TEXT("value"), Store.GetParameterValue<FNiagaraBool>(Variable).GetValue());
			break;
		case UserParamKind::Int:
			Json->SetNumberField(TEXT("value"), Store.GetParameterValue<int32>(Variable));
			break;
		case UserParamKind::Float:
			Json->SetNumberField(TEXT("value"), Store.GetParameterValue<float>(Variable));
			break;
		case UserParamKind::Vec2:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::Vector2ToJson(Store.GetParameterValue<FVector2D>(Variable)));
			break;
		case UserParamKind::Vec3:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::VectorToJson(Store.GetParameterValue<FVector>(Variable)));
			break;
		case UserParamKind::Vec4:
		{
			const FVector4 Value = Store.GetParameterValue<FVector4>(Variable);
			Json->SetObjectField(TEXT("value"), Vector4Json(Value.X, Value.Y, Value.Z, Value.W));
			break;
		}
		case UserParamKind::Color:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::ColorToJson(Store.GetParameterValue<FLinearColor>(Variable)));
			break;
		case UserParamKind::Quat:
		{
			const FQuat Value = Store.GetParameterValue<FQuat>(Variable);
			Json->SetObjectField(TEXT("value"), Vector4Json(Value.X, Value.Y, Value.Z, Value.W));
			break;
		}
		case UserParamKind::Enum:
		{
			const int32 Value = Store.GetParameterValue<int32>(Variable);
			if (Type.Enum && Type.Enum->IsValidEnumValue(Value))
			{
				Json->SetStringField(TEXT("value"), Type.Enum->GetNameStringByValue(Value));
			}
			else
			{
				Json->SetNumberField(TEXT("value"), Value);
			}
			break;
		}
		default:
			break;
		}
		return Json;
	}

bool ReadFiniteNumber(const TSharedPtr<FJsonValue>& Value, double& OutNumber, FString& OutError){
		if (!Value.IsValid() || !Value->TryGetNumber(OutNumber) || !FMath::IsFinite(OutNumber))
		{
			OutError = TEXT("value must be a finite number");
			return false;
		}
		return true;
	}

bool ReadIntValue(const TSharedPtr<FJsonValue>& Value, int32& OutValue, FString& OutError){
		double Number = 0.0;
		if (!ReadFiniteNumber(Value, Number, OutError))
		{
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded) || Rounded < static_cast<double>(MIN_int32) || Rounded > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("value must be a 32-bit integer");
			return false;
		}
		OutValue = static_cast<int32>(Rounded);
		return true;
	}

bool ReadComponent(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool bRequired, float DefaultValue, float& OutValue, FString& OutError){
		if (!Object->HasField(Key))
		{
			if (!bRequired)
			{
				OutValue = DefaultValue;
				return true;
			}
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}
		double Number = 0.0;
		if (!Object->TryGetNumberField(Key, Number) || !FMath::IsFinite(Number))
		{
			OutError = FString::Printf(TEXT("%s must be a finite number"), Key);
			return false;
		}
		OutValue = static_cast<float>(Number);
		return true;
	}

bool ReadVectorObject(const TSharedPtr<FJsonValue>& Value, const TArray<const TCHAR*>& Keys, TArray<float>& OutValues, FString& OutError){
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			OutError = TEXT("value must be an object");
			return false;
		}
		OutValues.Reset();
		for (const TCHAR* Key : Keys)
		{
			float Component = 0.f;
			if (!ReadComponent(*Object, Key, true, 0.f, Component, OutError))
			{
				return false;
			}
			OutValues.Add(Component);
		}
		return true;
	}

bool ApplyUserValue(
		FNiagaraUserRedirectionParameterStore& Store,
		const FNiagaraVariable& Variable,
		const TSharedPtr<FJsonValue>& Value,
		FString& OutCode,
		FString& OutError,
		bool bWrite){
		const UserParamType Type = ClassifyType(Variable.GetType());
		if (Type.Kind == UserParamKind::Unsupported)
		{
			OutCode = TEXT("UnsupportedType");
			OutError = FString::Printf(TEXT("Parameter '%s' type '%s' cannot be written"), *Variable.GetName().ToString(), *Type.Name);
			return false;
		}
		if (!Value.IsValid() || Value->IsNull())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("value is required");
			return false;
		}

		if (!bWrite)
		{
			switch (Type.Kind)
			{
			case UserParamKind::Bool:
			{
				bool bBool = false;
				if (!Value->TryGetBool(bBool))
				{
					OutCode = TEXT("TypeMismatch");
					OutError = TEXT("value must be a bool");
					return false;
				}
				return true;
			}
			case UserParamKind::Int:
			{
				int32 IntValue = 0;
				if (!ReadIntValue(Value, IntValue, OutError))
				{
					OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
					return false;
				}
				return true;
			}
			case UserParamKind::Float:
			{
				double Number = 0.0;
				if (!ReadFiniteNumber(Value, Number, OutError))
				{
					OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
					return false;
				}
				return true;
			}
			case UserParamKind::Vec2:
			{
				TArray<float> Components;
				if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y")}, Components, OutError))
				{
					OutCode = TEXT("InvalidRequest");
					return false;
				}
				return true;
			}
			case UserParamKind::Vec3:
			{
				TArray<float> Components;
				if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z")}, Components, OutError))
				{
					OutCode = TEXT("InvalidRequest");
					return false;
				}
				return true;
			}
			case UserParamKind::Vec4:
			case UserParamKind::Quat:
			{
				TArray<float> Components;
				if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")}, Components, OutError))
				{
					OutCode = TEXT("InvalidRequest");
					return false;
				}
				return true;
			}
			case UserParamKind::Color:
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!Value->TryGetObject(Object) || !Object || !Object->IsValid())
				{
					OutCode = TEXT("TypeMismatch");
					OutError = TEXT("value must be an object");
					return false;
				}
				float R = 0.f;
				float G = 0.f;
				float B = 0.f;
				float A = 1.f;
				if (!ReadComponent(*Object, TEXT("r"), true, 0.f, R, OutError)
					|| !ReadComponent(*Object, TEXT("g"), true, 0.f, G, OutError)
					|| !ReadComponent(*Object, TEXT("b"), true, 0.f, B, OutError)
					|| !ReadComponent(*Object, TEXT("a"), false, 1.f, A, OutError))
				{
					OutCode = TEXT("InvalidRequest");
					return false;
				}
				return true;
			}
			case UserParamKind::Enum:
			{
				int32 EnumValue = 0;
				if (Value->Type == EJson::String)
				{
					if (Type.Enum->GetValueByName(FName(*Value->AsString())) == INDEX_NONE)
					{
						OutCode = TEXT("InvalidRequest");
						OutError = FString::Printf(TEXT("Unknown enum value '%s'"), *Value->AsString());
						return false;
					}
					return true;
				}
				if (!ReadIntValue(Value, EnumValue, OutError))
				{
					OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
					return false;
				}
				if (!Type.Enum->IsValidEnumValue(EnumValue))
				{
					OutCode = TEXT("InvalidRequest");
					OutError = FString::Printf(TEXT("Unknown enum value %d"), EnumValue);
					return false;
				}
				return true;
			}
			default:
				OutCode = TEXT("UnsupportedType");
				OutError = TEXT("Unsupported parameter type");
				return false;
			}
		}

		bool bWritten = false;
		switch (Type.Kind)
		{
		case UserParamKind::Bool:
		{
			bool bBool = false;
			Value->TryGetBool(bBool);
			bWritten = Store.SetParameterValue(FNiagaraBool(bBool), Variable, false);
			break;
		}
		case UserParamKind::Int:
		{
			int32 IntValue = 0;
			ReadIntValue(Value, IntValue, OutError);
			bWritten = Store.SetParameterValue(IntValue, Variable, false);
			break;
		}
		case UserParamKind::Float:
		{
			double Number = 0.0;
			ReadFiniteNumber(Value, Number, OutError);
			bWritten = Store.SetParameterValue(static_cast<float>(Number), Variable, false);
			break;
		}
		case UserParamKind::Vec2:
		{
			TArray<float> Components;
			ReadVectorObject(Value, {TEXT("x"), TEXT("y")}, Components, OutError);
			bWritten = Store.SetParameterValue(FVector2D(Components[0], Components[1]), Variable, false);
			break;
		}
		case UserParamKind::Vec3:
		{
			TArray<float> Components;
			ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z")}, Components, OutError);
			bWritten = Store.SetParameterValue(FVector(Components[0], Components[1], Components[2]), Variable, false);
			break;
		}
		case UserParamKind::Vec4:
		{
			TArray<float> Components;
			ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")}, Components, OutError);
			bWritten = Store.SetParameterValue(FVector4(Components[0], Components[1], Components[2], Components[3]), Variable, false);
			break;
		}
		case UserParamKind::Color:
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			Value->TryGetObject(Object);
			float R = 0.f;
			float G = 0.f;
			float B = 0.f;
			float A = 1.f;
			ReadComponent(*Object, TEXT("r"), true, 0.f, R, OutError);
			ReadComponent(*Object, TEXT("g"), true, 0.f, G, OutError);
			ReadComponent(*Object, TEXT("b"), true, 0.f, B, OutError);
			ReadComponent(*Object, TEXT("a"), false, 1.f, A, OutError);
			bWritten = Store.SetParameterValue(FLinearColor(R, G, B, A), Variable, false);
			break;
		}
		case UserParamKind::Quat:
		{
			TArray<float> Components;
			ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")}, Components, OutError);
			bWritten = Store.SetParameterValue(FQuat(Components[0], Components[1], Components[2], Components[3]), Variable, false);
			break;
		}
		case UserParamKind::Enum:
		{
			int32 EnumValue = 0;
			if (Value->Type == EJson::String)
			{
				EnumValue = static_cast<int32>(Type.Enum->GetValueByName(FName(*Value->AsString())));
			}
			else
			{
				ReadIntValue(Value, EnumValue, OutError);
			}
			bWritten = Store.SetParameterValue(EnumValue, Variable, false);
			break;
		}
		default:
			OutCode = TEXT("UnsupportedType");
			OutError = TEXT("Unsupported parameter type");
			return false;
		}

		if (!bWritten)
		{
			OutCode = TEXT("ParameterNotFound");
			OutError = FString::Printf(TEXT("Parameter '%s' was not stored"), *ShortUserName(Variable.GetName().ToString()));
			return false;
		}
		return true;
	}

EmitterRef FindEmitter(UNiagaraSystem* System, const TSharedPtr<FJsonObject>& Params){
		EmitterRef Result;
		const FString IdText = FUnrealMCPUtils::GetStringParam(Params, TEXT("id"));
		const FString NameText = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (IdText.IsEmpty() && NameText.IsEmpty())
		{
			Result.Code = TEXT("InvalidRequest");
			Result.Error = TEXT("id or name is required");
			return Result;
		}

		FGuid Id;
		if (!IdText.IsEmpty() && !FGuid::Parse(IdText, Id))
		{
			Result.Code = TEXT("InvalidRequest");
			Result.Error = FString::Printf(TEXT("Invalid emitter id '%s'"), *IdText);
			return Result;
		}

		int32 ById = INDEX_NONE;
		int32 ByName = INDEX_NONE;
		int32 NameCount = 0;
		const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();
		TArray<FString> EmitterNames;
		EmitterNames.Reserve(Handles.Num());
		for (int32 Index = 0; Index < Handles.Num(); ++Index)
		{
			EmitterNames.Add(Handles[Index].GetName().ToString());
			if (!IdText.IsEmpty() && Handles[Index].GetId() == Id)
			{
				ById = Index;
			}
			if (!NameText.IsEmpty() && Handles[Index].GetName() == FName(*NameText))
			{
				ByName = Index;
				++NameCount;
			}
		}
		if (!NameText.IsEmpty() && NameCount > 1)
		{
			Result.Code = TEXT("InvalidRequest");
			Result.Error = FString::Printf(TEXT("Emitter name '%s' is not unique"), *NameText);
			return Result;
		}
		if (!IdText.IsEmpty() && ById == INDEX_NONE)
		{
			Result.Code = TEXT("EmitterNotFound");
			Result.Error = FString::Printf(TEXT("Emitter id '%s' was not found"), *IdText);
			return Result;
		}
		if (!NameText.IsEmpty() && ByName == INDEX_NONE)
		{
			Result.Code = TEXT("EmitterNotFound");
			Result.Error = FString::Printf(TEXT("Emitter '%s' was not found"), *NameText)
				+ FUnrealMCPUtils::SuggestNames(EmitterNames, NameText);
			Result.Details = FUnrealMCPUtils::NotFoundDetails(
				TEXT("emitter"), NameText, FUnrealMCPUtils::SuggestNameMatches(EmitterNames, NameText));
			return Result;
		}
		if (!IdText.IsEmpty() && !NameText.IsEmpty() && ById != ByName)
		{
			Result.Code = TEXT("InvalidRequest");
			Result.Error = TEXT("id and name refer to different emitters");
			return Result;
		}
		Result.Index = !IdText.IsEmpty() ? ById : ByName;
		return Result;
	}

EmitterTarget ResolveEmitterTarget(UObject* Asset, const TSharedPtr<FJsonObject>& Params){
		EmitterTarget Result;
		if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
		{
			const EmitterRef Found = FindEmitter(System, Params);
			if (Found.Index == INDEX_NONE)
			{
				Result.Code = Found.Code;
				Result.Error = Found.Error;
				Result.Details = Found.Details;
				return Result;
			}
			UNiagaraEmitter* Emitter = System->GetEmitterHandle(Found.Index).GetInstance();
			if (!Emitter)
			{
				Result.Code = TEXT("EmitterNotFound");
				Result.Error = TEXT("Emitter instance is missing");
				return Result;
			}
			Result.System = System;
			Result.Emitter = Emitter;
			Result.HandleIndex = Found.Index;
			return Result;
		}
		if (UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(Asset))
		{
			if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("id")).IsEmpty() || !FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).IsEmpty())
			{
				Result.Code = TEXT("InvalidRequest");
				Result.Error = TEXT("id and name are only valid for a Niagara System");
				return Result;
			}
			Result.Emitter = Emitter;
			return Result;
		}
		Result.Code = TEXT("NotNiagaraAsset");
		Result.Error = FString::Printf(TEXT("Asset '%s' is not a Niagara System or Niagara Emitter"), *Asset->GetPathName());
		return Result;
	}

void AddTargetIdentity(const TSharedPtr<FJsonObject>& Payload, const EmitterTarget& Target){
		UObject* Asset = Target.System ? static_cast<UObject*>(Target.System) : static_cast<UObject*>(Target.Emitter);
		Payload->SetStringField(TEXT("path"), Asset->GetPathName());
		if (Target.System)
		{
			const FNiagaraEmitterHandle& Handle = Target.System->GetEmitterHandle(Target.HandleIndex);
			Payload->SetStringField(TEXT("emitter_id"), Handle.GetId().ToString());
			Payload->SetStringField(TEXT("emitter_name"), Handle.GetName().ToString());
		}
	}

bool BeginTargetEdit(const EmitterTarget& Target, FString& OutError){
		UObject* Asset = Target.System ? static_cast<UObject*>(Target.System) : static_cast<UObject*>(Target.Emitter);
		if (!FUnrealMCPUtils::CheckoutForEdit(Asset, OutError))
		{
			return false;
		}
		if (Target.System)
		{
			KillSystemInstances(Target.System);
		}
		return true;
	}

FUnrealMCPResult FinishTarget(const EmitterTarget& Target, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload){
		if (Target.System)
		{
			return FinishExisting(Target.System, Params, Payload);
		}
		return FUnrealMCPUtils::FinishAssetWrite(Target.Emitter, Params, Payload);
	}

bool ReadIndex(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, int32& OutIndex, bool& bPresent, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			if (bRequired)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("%s is required"), Key);
				return false;
			}
			bPresent = false;
			OutIndex = INDEX_NONE;
			return true;
		}
		bPresent = true;
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(Key);
		double Number = 0.0;
		if (!Value.IsValid() || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be an integer"), Key);
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded) || Rounded < 0.0 || Rounded > static_cast<double>(MAX_int32))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a non-negative integer"), Key);
			return false;
		}
		OutIndex = static_cast<int32>(Rounded);
		return true;
	}

bool StageSelectorPresent(const TSharedPtr<FJsonObject>& Params, const TCHAR* IndexKey, const TCHAR* IdKey){
		return Params.IsValid() && (Params->HasField(IndexKey) || Params->HasField(IdKey));
	}

bool ReadGuidField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FGuid& OutGuid, bool& bPresent, FString& OutCode, FString& OutError){
		bPresent = Params.IsValid() && Params->HasField(Key);
		if (!bPresent)
		{
			return true;
		}
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, Key);
		if (!FGuid::Parse(Text, OutGuid))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a guid"), Key);
			return false;
		}
		return true;
	}

bool FindEventIndex(const UNiagaraEmitter* Emitter, const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutCode, FString& OutError){
		OutIndex = INDEX_NONE;
		const TArray<FNiagaraEventScriptProperties>& Handlers = Emitter->GetEventHandlers();
		int32 Index = INDEX_NONE;
		bool bIndex = false;
		if (!ReadIndex(Params, TEXT("event"), false, Index, bIndex, OutCode, OutError))
		{
			return false;
		}
		FGuid Id;
		bool bId = false;
		if (!ReadGuidField(Params, TEXT("event_id"), Id, bId, OutCode, OutError))
		{
			return false;
		}
		if (!bIndex && !bId)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("event or event_id is required");
			return false;
		}
		int32 ById = INDEX_NONE;
		if (bId)
		{
			for (int32 HandlerIndex = 0; HandlerIndex < Handlers.Num(); ++HandlerIndex)
			{
				if (Handlers[HandlerIndex].Script && Handlers[HandlerIndex].Script->GetUsageId() == Id)
				{
					ById = HandlerIndex;
					break;
				}
			}
			if (ById == INDEX_NONE)
			{
				OutCode = TEXT("EventNotFound");
				OutError = FString::Printf(TEXT("Event id '%s' was not found"), *Id.ToString());
				return false;
			}
		}
		if (bIndex)
		{
			if (!Handlers.IsValidIndex(Index) || !Handlers[Index].Script)
			{
				OutCode = TEXT("EventNotFound");
				OutError = FString::Printf(TEXT("Event %d was not found"), Index);
				return false;
			}
			if (bId && ById != Index)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("event and event_id refer to different event handlers");
				return false;
			}
			OutIndex = Index;
			return true;
		}
		OutIndex = ById;
		return true;
	}

FGuid MergeId(const UObject* Object){
		FGuid Id;
		const FStructProperty* Property = Object ? CastField<FStructProperty>(Object->GetClass()->FindPropertyByName(TEXT("MergeId"))) : nullptr;
		if (Property && Property->Struct == TBaseStructure<FGuid>::Get())
		{
			Id = *Property->ContainerPtrToValuePtr<FGuid>(Object);
		}
		return Id;
	}

bool FindSimulationStageIndex(UNiagaraEmitter* Emitter, const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutCode, FString& OutError){
		OutIndex = INDEX_NONE;
		const TArray<UNiagaraSimulationStageBase*>& Stages = Emitter->GetSimulationStages();
		int32 Index = INDEX_NONE;
		bool bIndex = false;
		if (!ReadIndex(Params, TEXT("simulation_stage"), false, Index, bIndex, OutCode, OutError))
		{
			return false;
		}
		FGuid Id;
		bool bId = false;
		if (!ReadGuidField(Params, TEXT("simulation_stage_id"), Id, bId, OutCode, OutError))
		{
			return false;
		}
		if (!bIndex && !bId)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("simulation_stage or simulation_stage_id is required");
			return false;
		}
		int32 ById = INDEX_NONE;
		if (bId)
		{
			for (int32 StageIndex = 0; StageIndex < Stages.Num(); ++StageIndex)
			{
				if (Stages[StageIndex] && MergeId(Stages[StageIndex]) == Id)
				{
					ById = StageIndex;
					break;
				}
			}
			if (ById == INDEX_NONE)
			{
				OutCode = TEXT("SimulationStageNotFound");
				OutError = FString::Printf(TEXT("Simulation stage id '%s' was not found"), *Id.ToString());
				return false;
			}
		}
		if (bIndex)
		{
			if (!Stages.IsValidIndex(Index) || !Stages[Index])
			{
				OutCode = TEXT("SimulationStageNotFound");
				OutError = FString::Printf(TEXT("Simulation stage %d was not found"), Index);
				return false;
			}
			if (bId && ById != Index)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("simulation_stage and simulation_stage_id refer to different simulation stages");
				return false;
			}
			OutIndex = Index;
			return true;
		}
		OutIndex = ById;
		return true;
	}

bool FindStageScript(UNiagaraEmitter* Emitter, const FString& StageName, const TSharedPtr<FJsonObject>& Params, UNiagaraScript*& OutScript, FString& OutCode, FString& OutError){
		OutScript = nullptr;
		if (StageName.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("stage is required");
			return false;
		}
		const bool bEventFields = StageSelectorPresent(Params, TEXT("event"), TEXT("event_id"));
		const bool bSimFields = StageSelectorPresent(Params, TEXT("simulation_stage"), TEXT("simulation_stage_id"));
		const bool bFixedStage = StageName == TEXT("emitter_spawn") || StageName == TEXT("emitter_update") || StageName == TEXT("particle_spawn") || StageName == TEXT("particle_update");
		if (bFixedStage)
		{
			if (bEventFields || bSimFields)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("event and simulation_stage are only valid when stage is event or simulation_stage");
				return false;
			}
			if (StageName == TEXT("emitter_spawn"))
			{
				OutScript = Emitter->EmitterSpawnScriptProps.Script;
			}
			else if (StageName == TEXT("emitter_update"))
			{
				OutScript = Emitter->EmitterUpdateScriptProps.Script;
			}
			else if (StageName == TEXT("particle_spawn"))
			{
				OutScript = Emitter->SpawnScriptProps.Script;
			}
			else
			{
				OutScript = Emitter->UpdateScriptProps.Script;
			}
			return true;
		}
		if (StageName == TEXT("event"))
		{
			if (bSimFields)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("simulation_stage is only valid when stage is simulation_stage");
				return false;
			}
			int32 Index = INDEX_NONE;
			if (!FindEventIndex(Emitter, Params, Index, OutCode, OutError))
			{
				return false;
			}
			OutScript = Emitter->GetEventHandlers()[Index].Script;
			if (!OutScript)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("Event handler has no script");
				return false;
			}
			return true;
		}
		if (StageName == TEXT("simulation_stage"))
		{
			if (bEventFields)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("event is only valid when stage is event");
				return false;
			}
			int32 Index = INDEX_NONE;
			if (!FindSimulationStageIndex(Emitter, Params, Index, OutCode, OutError))
			{
				return false;
			}
			OutScript = Emitter->GetSimulationStages()[Index] ? Emitter->GetSimulationStages()[Index]->Script : nullptr;
			if (!OutScript)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("Simulation stage has no script");
				return false;
			}
			return true;
		}
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("stage must be emitter_spawn, emitter_update, particle_spawn, particle_update, event, or simulation_stage");
		return false;
	}

UEdGraphPin* ParameterMapPin(UEdGraphNode* Node, EEdGraphPinDirection Direction){
		if (!Node)
		{
			return nullptr;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
			{
				return Pin;
			}
		}
		return nullptr;
	}

UEdGraphPin* ParameterMapInputPin(UEdGraphNode* Node){
		return ParameterMapPin(Node, EGPD_Input);
	}

UEdGraphPin* ParameterMapOutputPin(UEdGraphNode* Node){
		return ParameterMapPin(Node, EGPD_Output);
	}

bool IsRapidIterationType(const FNiagaraTypeDefinition& Type){
		return Type.IsValid()
			&& Type != FNiagaraTypeDefinition::GetBoolDef()
			&& !Type.IsEnum()
			&& Type != FNiagaraTypeDefinition::GetParameterMapDef()
			&& !Type.IsUObject();
	}

FNiagaraVariable CreateRapidIterationParameter(const FString& UniqueEmitterName, ENiagaraScriptUsage Usage, const FName& AliasedInputName, const FNiagaraTypeDefinition& InputType){
		const FNiagaraVariable InputVariable(InputType, AliasedInputName);
		const bool bSystemScript = Usage == ENiagaraScriptUsage::SystemSpawnScript || Usage == ENiagaraScriptUsage::SystemUpdateScript;
		return FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(InputVariable, bSystemScript ? nullptr : *UniqueEmitterName, Usage);
	}

void NotifyGraphNeedsRecompile(UEdGraph* Graph){
		if (!Graph)
		{
			return;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UNiagaraNode* NiagaraNode = Cast<UNiagaraNode>(Node))
			{
				NiagaraNode->MarkNodeRequiresSynchronization(TEXT("UnrealMCP"), true);
				return;
			}
		}
	}

UNiagaraNodeOutput* FindOutputNode(UNiagaraGraph* Graph, const UNiagaraScript* Script){
		if (!Graph || !Script)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			UNiagaraNodeOutput* Output = Cast<UNiagaraNodeOutput>(Node);
			if (Output && Output->GetUsage() == Script->GetUsage() && Output->GetUsageId() == Script->GetUsageId())
			{
				return Output;
			}
		}
		return nullptr;
	}

void GetOrderedModuleNodes(UNiagaraNodeOutput* Output, TArray<UNiagaraNodeFunctionCall*>& OutModules){
		OutModules.Reset();
		UEdGraphNode* Previous = Output;
		while (Previous)
		{
			UEdGraphPin* InputPin = ParameterMapInputPin(Previous);
			if (!InputPin || InputPin->LinkedTo.Num() != 1 || !InputPin->LinkedTo[0])
			{
				break;
			}
			UEdGraphNode* Current = InputPin->LinkedTo[0]->GetOwningNode();
			if (UNiagaraNodeFunctionCall* Module = Cast<UNiagaraNodeFunctionCall>(Current))
			{
				OutModules.Insert(Module, 0);
			}
			Previous = Current;
		}
	}

UEdGraphNode* OverrideNode(UNiagaraNodeFunctionCall& ModuleNode){
		UEdGraphPin* MapInput = ParameterMapInputPin(&ModuleNode);
		if (!MapInput || MapInput->LinkedTo.Num() != 1 || !MapInput->LinkedTo[0])
		{
			return nullptr;
		}
		UEdGraphNode* Node = MapInput->LinkedTo[0]->GetOwningNode();
		return (Node && Node->GetClass()->GetName() == TEXT("NiagaraNodeParameterMapSet")) ? Node : nullptr;
	}

UEdGraphPin* FindStaticSwitchPin(UNiagaraNodeFunctionCall& ModuleNode, const FName& Name){
		UNiagaraGraph* CalledGraph = ModuleNode.GetCalledGraph();
		if (!CalledGraph)
		{
			return nullptr;
		}
		for (const FNiagaraVariable& SwitchInput : CalledGraph->FindStaticSwitchInputs(false))
		{
			if (SwitchInput.GetName() != Name)
			{
				continue;
			}
			for (UEdGraphPin* Pin : ModuleNode.Pins)
			{
				if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Name)
				{
					return Pin;
				}
			}
		}
		return nullptr;
	}

UEdGraphPin* FindOverridePin(UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& Aliased){
		if (UEdGraphPin* SwitchPin = FindStaticSwitchPin(ModuleNode, Aliased.GetName()))
		{
			return SwitchPin;
		}
		if (UEdGraphNode* ResolvedOverrideNode = OverrideNode(ModuleNode))
		{
			for (UEdGraphPin* Pin : ResolvedOverrideNode->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Aliased.GetParameterHandleString())
				{
					return Pin;
				}
			}
		}
		return nullptr;
	}

void ClearPinLinks(UEdGraphPin* Pin, UEdGraph* Graph){
		if (!Pin || !Graph)
		{
			return;
		}
		TArray<UEdGraphNode*> LinkedNodes;
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked && Linked->GetOwningNode())
			{
				LinkedNodes.Add(Linked->GetOwningNode());
			}
		}
		Pin->BreakAllPinLinks();
		for (UEdGraphNode* Node : LinkedNodes)
		{
			bool bStillLinked = false;
			for (UEdGraphPin* NodePin : Node->Pins)
			{
				if (NodePin && NodePin->LinkedTo.Num() > 0)
				{
					bStillLinked = true;
					break;
				}
			}
			if (!bStillLinked && Node->GetClass()->GetName() != TEXT("NiagaraNodeOutput") && Node->GetClass()->GetName() != TEXT("NiagaraNodeInput"))
			{
				Graph->RemoveNode(Node);
			}
		}
	}

UEdGraphNode* GetOrCreateOverrideNode(UNiagaraNodeFunctionCall& ModuleNode){
		if (UEdGraphNode* Existing = OverrideNode(ModuleNode))
		{
			return Existing;
		}
		UClass* MapSetClass = LoadObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
		UEdGraph* Graph = ModuleNode.GetGraph();
		UEdGraphPin* ModuleInput = ParameterMapInputPin(&ModuleNode);
		if (!MapSetClass || !Graph || !ModuleInput || ModuleInput->LinkedTo.Num() != 1 || !ModuleInput->LinkedTo[0])
		{
			return nullptr;
		}
		Graph->Modify();
		UEdGraphNode* OverrideNode = NewObject<UEdGraphNode>(Graph, MapSetClass, NAME_None, RF_Transactional);
		Graph->AddNode(OverrideNode, false, false);
		OverrideNode->CreateNewGuid();
		OverrideNode->PostPlacedNewNode();
		OverrideNode->AllocateDefaultPins();
		UEdGraphPin* OverrideInput = ParameterMapInputPin(OverrideNode);
		UEdGraphPin* OverrideOutput = ParameterMapOutputPin(OverrideNode);
		UEdGraphPin* PreviousOutput = ModuleInput->LinkedTo[0];
		if (!OverrideInput || !OverrideOutput || !PreviousOutput)
		{
			Graph->RemoveNode(OverrideNode);
			return nullptr;
		}
		ModuleInput->BreakLinkTo(PreviousOutput);
		PreviousOutput->MakeLinkTo(OverrideInput);
		OverrideOutput->MakeLinkTo(ModuleInput);
		return OverrideNode;
	}

UEdGraphPin* GetOrCreateOverridePin(UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& Aliased, const FNiagaraTypeDefinition& Type){
		if (UEdGraphPin* Existing = FindOverridePin(ModuleNode, Aliased))
		{
			return Existing;
		}
		UEdGraphNode* OverrideNode = GetOrCreateOverrideNode(ModuleNode);
		if (!OverrideNode)
		{
			return nullptr;
		}
		const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
		int32 InputCount = 0;
		for (UEdGraphPin* Pin : OverrideNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input)
			{
				++InputCount;
			}
		}
		return OverrideNode->CreatePin(
			EGPD_Input,
			Schema->TypeDefinitionToPinType(Type),
			Aliased.GetParameterHandleString(),
			FMath::Max(InputCount - 1, 0));
	}

bool CollectModules(UNiagaraScript* Script, UNiagaraGraph*& OutGraph, UNiagaraNodeOutput*& OutOutput, TArray<UNiagaraNodeFunctionCall*>& OutModules){
		OutGraph = nullptr;
		OutOutput = nullptr;
		OutModules.Reset();
		UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
		OutGraph = Source ? Cast<UNiagaraGraph>(Source->NodeGraph) : nullptr;
		if (!OutGraph)
		{
			return false;
		}
		OutOutput = FindOutputNode(OutGraph, Script);
		if (!OutOutput)
		{
			return false;
		}
		GetOrderedModuleNodes(OutOutput, OutModules);
		return ParameterMapInputPin(OutOutput) != nullptr;
	}

bool RequireStage(
		UNiagaraEmitter* Emitter,
		const FString& StageName,
		const TSharedPtr<FJsonObject>& Params,
		UNiagaraScript*& OutScript,
		UNiagaraGraph*& OutGraph,
		UNiagaraNodeOutput*& OutOutput,
		TArray<UNiagaraNodeFunctionCall*>& OutModules,
		FString& OutCode,
		FString& OutError){
		if (!FindStageScript(Emitter, StageName, Params, OutScript, OutCode, OutError))
		{
			return false;
		}
		if (!OutScript)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Stage '%s' has no script"), *StageName);
			return false;
		}
		if (!CollectModules(OutScript, OutGraph, OutOutput, OutModules))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Stage '%s' has no output node"), *StageName);
			return false;
		}
		return true;
	}

FString ModuleScriptPath(const UNiagaraNodeFunctionCall& ModuleNode){
		if (ModuleNode.FunctionScript)
		{
			return ModuleNode.FunctionScript->GetPathName();
		}
		return ModuleNode.FunctionScriptAssetObjectPath.IsNone() ? FString() : ModuleNode.FunctionScriptAssetObjectPath.ToString();
	}

TSharedPtr<FJsonObject> ModuleJson(UNiagaraNodeFunctionCall& ModuleNode, int32 Index){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("name"), ModuleNode.GetFunctionName());
		Json->SetStringField(TEXT("script"), ModuleScriptPath(ModuleNode));
		Json->SetBoolField(TEXT("enabled"), ModuleNode.IsNodeEnabled());
		return Json;
	}

FString InputShortName(const UEdGraphPin* Pin){
		return Pin ? FNiagaraParameterHandle(Pin->PinName).GetName().ToString() : FString();
	}

FNiagaraParameterHandle AliasedInputHandle(const UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& ModuleHandle){
		const FNiagaraParameterHandle Normalized = ModuleHandle.IsModuleHandle()
			? ModuleHandle
			: FNiagaraParameterHandle::CreateModuleParameterHandle(ModuleHandle.GetName());
		return FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(Normalized, &ModuleNode);
	}

InputMode ClassifyInputMode(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type){
		if (OverridePin == nullptr && DefaultPin && DefaultPin->LinkedTo.Num() == 0 && !Type.IsDataInterface() && IsRapidIterationType(Type))
		{
			return InputMode::Local;
		}
		const UEdGraphPin* ValuePin = OverridePin ? OverridePin : DefaultPin;
		if (!ValuePin || ValuePin->LinkedTo.Num() == 0)
		{
			return Type.IsDataInterface() ? InputMode::Data : InputMode::Local;
		}
		if (ValuePin->LinkedTo.Num() == 1 && ValuePin->LinkedTo[0] && ValuePin->LinkedTo[0]->GetOwningNode())
		{
			const FString ClassName = ValuePin->LinkedTo[0]->GetOwningNode()->GetClass()->GetName();
			if (ClassName == TEXT("NiagaraNodeParameterMapGet"))
			{
				return InputMode::Linked;
			}
			if (ClassName == TEXT("NiagaraNodeInput"))
			{
				return InputMode::Data;
			}
		}
		return InputMode::Dynamic;
	}

const TCHAR* InputModeName(InputMode Mode){
		switch (Mode)
		{
		case InputMode::Linked:
			return TEXT("linked");
		case InputMode::Dynamic:
			return TEXT("dynamic");
		case InputMode::Data:
			return TEXT("data");
		default:
			return TEXT("local");
		}
	}

void AddVariableValue(const TSharedPtr<FJsonObject>& Json, const UserParamType& Type, const FNiagaraVariable& Variable){
		if (!Variable.IsDataAllocated())
		{
			return;
		}
		switch (Type.Kind)
		{
		case UserParamKind::Bool:
			Json->SetBoolField(TEXT("value"), Variable.GetValue<FNiagaraBool>().GetValue());
			break;
		case UserParamKind::Int:
			Json->SetNumberField(TEXT("value"), Variable.GetValue<int32>());
			break;
		case UserParamKind::Float:
			Json->SetNumberField(TEXT("value"), Variable.GetValue<float>());
			break;
		case UserParamKind::Vec2:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::Vector2ToJson(Variable.GetValue<FVector2D>()));
			break;
		case UserParamKind::Vec3:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::VectorToJson(Variable.GetValue<FVector>()));
			break;
		case UserParamKind::Vec4:
		{
			const FVector4 Value = Variable.GetValue<FVector4>();
			Json->SetObjectField(TEXT("value"), Vector4Json(Value.X, Value.Y, Value.Z, Value.W));
			break;
		}
		case UserParamKind::Color:
			Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::ColorToJson(Variable.GetValue<FLinearColor>()));
			break;
		case UserParamKind::Quat:
		{
			const FQuat Value = Variable.GetValue<FQuat>();
			Json->SetObjectField(TEXT("value"), Vector4Json(Value.X, Value.Y, Value.Z, Value.W));
			break;
		}
		case UserParamKind::Enum:
		{
			const int32 Value = Variable.GetValue<int32>();
			if (Type.Enum && Type.Enum->IsValidEnumValue(Value))
			{
				Json->SetStringField(TEXT("value"), Type.Enum->GetNameStringByValue(Value));
			}
			else
			{
				Json->SetNumberField(TEXT("value"), Value);
			}
			break;
		}
		default:
			break;
		}
	}

bool TryReadLocalInput(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type, FNiagaraVariable& OutVariable){
		const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
		if (OverridePin == nullptr && DefaultPin && DefaultPin->LinkedTo.Num() == 0 && IsRapidIterationType(Type))
		{
			const FNiagaraParameterHandle Aliased = AliasedInputHandle(ModuleNode, FNiagaraParameterHandle(DefaultPin->PinName));
			const FNiagaraVariable Rapid = CreateRapidIterationParameter(
				Emitter->GetUniqueEmitterName(),
				Script->GetUsage(),
				Aliased.GetParameterHandleString(),
				Type);
			if (const uint8* Data = Script->RapidIterationParameters.GetParameterData(Rapid))
			{
				OutVariable = FNiagaraVariable(Type, NAME_None);
				OutVariable.SetData(Data);
				return true;
			}
		}
		const UEdGraphPin* ValuePin = OverridePin ? OverridePin : DefaultPin;
		if (!ValuePin)
		{
			return false;
		}
		OutVariable = Schema->PinToNiagaraVariable(ValuePin, true);
		return OutVariable.IsDataAllocated();
	}

void CollectInputs(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, TArray<ResolvedInput>& OutInputs){
		OutInputs.Reset();
		TSet<FString> ListedNames;
		if (UNiagaraGraph* CalledGraph = ModuleNode.GetCalledGraph())
		{
			for (UEdGraphNode* Node : CalledGraph->Nodes)
			{
				if (!Node || Node->GetClass()->GetName() != TEXT("NiagaraNodeParameterMapGet"))
				{
					continue;
				}
				for (UEdGraphPin* Pin : Node->Pins)
				{
					if (!Pin || Pin->Direction != EGPD_Output || Pin->LinkedTo.Num() == 0)
					{
						continue;
					}
					const FNiagaraParameterHandle Handle(Pin->PinName);
					if (!Handle.IsModuleHandle())
					{
						continue;
					}
					ResolvedInput Input;
					Input.Name = Handle.GetName().ToString();
					if (ListedNames.Contains(Input.Name))
					{
						continue;
					}
					Input.DefaultPin = Pin;
					Input.Type = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
					OutInputs.Add(Input);
					ListedNames.Add(Input.Name);
				}
			}

			const TArray<FNiagaraVariable> ReachableSwitches = CalledGraph->FindStaticSwitchInputs(true);
			for (const FNiagaraVariable& SwitchInput : CalledGraph->FindStaticSwitchInputs(false))
			{
				const FString Name = FNiagaraParameterHandle(SwitchInput.GetName()).GetName().ToString();
				if (ListedNames.Contains(Name) || !ReachableSwitches.Contains(SwitchInput))
				{
					continue;
				}
				UEdGraphPin* SwitchPin = nullptr;
				for (UEdGraphPin* Pin : ModuleNode.Pins)
				{
					if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == SwitchInput.GetName())
					{
						SwitchPin = Pin;
						break;
					}
				}
				if (!SwitchPin)
				{
					continue;
				}
				ResolvedInput Input;
				Input.Name = Name;
				Input.DefaultPin = SwitchPin;
				Input.Type = SwitchInput.GetType();
				Input.bStaticSwitchOnly = true;
				OutInputs.Add(Input);
				ListedNames.Add(Name);
			}
		}
		(void)Emitter;
		(void)Script;
	}

const TArray<DataAssetProperty>& DataAssetProperties(){
		static const TArray<DataAssetProperty> Properties = {
			{UNiagaraDataInterfaceStaticMesh::StaticClass(), TEXT("static_mesh"), FName(TEXT("DefaultMesh")), UStaticMesh::StaticClass(), TEXT("NotStaticMesh"), TEXT("mesh")},
			{UNiagaraDataInterfaceSkeletalMesh::StaticClass(), TEXT("skeletal_mesh"), FName(TEXT("PreviewMesh")), USkeletalMesh::StaticClass(), TEXT("NotSkeletalMesh"), TEXT("mesh")},
			{UNiagaraDataInterfaceTexture::StaticClass(), TEXT("texture"), FName(TEXT("Texture")), UTexture::StaticClass(), TEXT("NotTexture"), TEXT("texture")},
			{UNiagaraDataInterface2DArrayTexture::StaticClass(), TEXT("texture"), FName(TEXT("Texture")), UTexture2DArray::StaticClass(), TEXT("NotTexture"), TEXT("texture")},
			{UNiagaraDataInterfaceCubeTexture::StaticClass(), TEXT("texture"), FName(TEXT("Texture")), UTextureCube::StaticClass(), TEXT("NotTexture"), TEXT("texture")},
			{UNiagaraDataInterfaceVolumeTexture::StaticClass(), TEXT("texture"), FName(TEXT("Texture")), UVolumeTexture::StaticClass(), TEXT("NotTexture"), TEXT("texture")},
			{UNiagaraDataInterfaceVectorField::StaticClass(), TEXT("vector_field"), FName(TEXT("Field")), UVectorField::StaticClass(), TEXT("NotVectorField"), TEXT("field")},
			{UNiagaraDataInterfaceAudioPlayer::StaticClass(), TEXT("audio"), FName(TEXT("SoundToPlay")), USoundBase::StaticClass(), TEXT("NotSound"), TEXT("sound")},
			{UNiagaraDataInterfaceAudioPlayer::StaticClass(), TEXT("audio"), FName(TEXT("Attenuation")), USoundAttenuation::StaticClass(), TEXT("NotSoundAttenuation"), TEXT("attenuation")},
			{UNiagaraDataInterfaceAudioPlayer::StaticClass(), TEXT("audio"), FName(TEXT("Concurrency")), USoundConcurrency::StaticClass(), TEXT("NotSoundConcurrency"), TEXT("concurrency")},
		};
		return Properties;
	}

const DataAssetProperty* FindDataAssetProperty(const UClass* DataClass, const FString& Alias){
		if (!DataClass)
		{
			return nullptr;
		}
		const DataAssetProperty* Primary = nullptr;
		for (const DataAssetProperty& Property : DataAssetProperties())
		{
			if (!DataClass->IsChildOf(Property.DataClass))
			{
				continue;
			}
			if (!Primary)
			{
				Primary = &Property;
			}
			if (!Alias.IsEmpty() && Alias.Equals(Property.Alias, ESearchCase::IgnoreCase))
			{
				return &Property;
			}
		}
		return Alias.IsEmpty() ? Primary : nullptr;
	}

void FindDataAssetProperties(const UClass* DataClass, TArray<const DataAssetProperty*>& OutProperties){
		OutProperties.Reset();
		if (!DataClass)
		{
			return;
		}
		for (const DataAssetProperty& Property : DataAssetProperties())
		{
			if (DataClass->IsChildOf(Property.DataClass))
			{
				OutProperties.Add(&Property);
			}
		}
	}

FString ReadAssetPropertyPath(UNiagaraDataInterface* Data, FName PropertyName){
		if (!Data)
		{
			return FString();
		}
		FProperty* Property = Data->GetClass()->FindPropertyByName(PropertyName);
		if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			UObject* Value = ObjectProperty->GetObjectPropertyValue_InContainer(Data);
			return Value ? Value->GetPathName() : FString();
		}
		if (FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(Property))
		{
			return SoftProperty->GetPropertyValue_InContainer(Data).ToSoftObjectPath().ToString();
		}
		return FString();
	}

bool WriteAssetProperty(
		UNiagaraDataInterface* Data,
		const DataAssetProperty& Property,
		UObject* Asset,
		FString& OutCode,
		FString& OutError){
		if (!Data)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Data interface is missing");
			return false;
		}
		if (Asset && Property.AssetClass && !Asset->IsA(Property.AssetClass))
		{
			OutCode = Property.ErrorCode;
			OutError = FString::Printf(
				TEXT("Asset '%s' is not a %s"),
				*Asset->GetPathName(),
				*Property.AssetClass->GetName());
			return false;
		}
		FProperty* Field = Data->GetClass()->FindPropertyByName(Property.Property);
		if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Field))
		{
			ObjectProperty->SetObjectPropertyValue_InContainer(Data, Asset);
			return true;
		}
		if (FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(Field))
		{
			FSoftObjectPtr& Value = *SoftProperty->GetPropertyValuePtr_InContainer(Data);
			Value = FSoftObjectPtr(Asset);
			return true;
		}
		OutCode = TEXT("UnsupportedType");
		OutError = FString::Printf(
			TEXT("Data interface property '%s' cannot be written"),
			*Property.Property.ToString());
		return false;
	}

FString PublicTypeName(const FNiagaraTypeDefinition& Type, const UserParamType& Classified){
		const UClass* Class = Type.GetClass();
		if (Class == UNiagaraDataInterfaceCurve::StaticClass())
		{
			return TEXT("curve_float");
		}
		if (Class == UNiagaraDataInterfaceVector2DCurve::StaticClass())
		{
			return TEXT("curve_vec2");
		}
		if (Class == UNiagaraDataInterfaceVectorCurve::StaticClass())
		{
			return TEXT("curve_vec3");
		}
		if (Class == UNiagaraDataInterfaceVector4Curve::StaticClass())
		{
			return TEXT("curve_vec4");
		}
		if (Class == UNiagaraDataInterfaceColorCurve::StaticClass())
		{
			return TEXT("curve_color");
		}
		if (const DataAssetProperty* Property = FindDataAssetProperty(Class, FString()))
		{
			return Property->PublicType;
		}
		return Classified.Name;
	}

bool IsCurveClass(const UClass* Class){
		return Class == UNiagaraDataInterfaceCurve::StaticClass()
			|| Class == UNiagaraDataInterfaceVector2DCurve::StaticClass()
			|| Class == UNiagaraDataInterfaceVectorCurve::StaticClass()
			|| Class == UNiagaraDataInterfaceVector4Curve::StaticClass()
			|| Class == UNiagaraDataInterfaceColorCurve::StaticClass();
	}

bool IsAssetDataClass(const UClass* Class){
		return FindDataAssetProperty(Class, FString()) != nullptr;
	}

const UEdGraphPin* ValuePin(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin){
		return OverridePin ? OverridePin : DefaultPin;
	}

UNiagaraNodeFunctionCall* LinkedFunctionCall(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin){
		const UEdGraphPin* ResolvedPin = ValuePin(DefaultPin, OverridePin);
		if (!ResolvedPin || ResolvedPin->LinkedTo.Num() != 1 || !ResolvedPin->LinkedTo[0])
		{
			return nullptr;
		}
		return Cast<UNiagaraNodeFunctionCall>(ResolvedPin->LinkedTo[0]->GetOwningNode());
	}

FString LinkedParameterName(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin){
		const UEdGraphPin* ResolvedPin = ValuePin(DefaultPin, OverridePin);
		if (!ResolvedPin || ResolvedPin->LinkedTo.Num() != 1 || !ResolvedPin->LinkedTo[0])
		{
			return FString();
		}
		return ResolvedPin->LinkedTo[0]->PinName.ToString();
	}

UNiagaraDataInterface* NodeDataInterface(const UNiagaraNodeInput* InputNode){
		if (!InputNode)
		{
			return nullptr;
		}
		const FObjectProperty* Property = CastField<FObjectProperty>(InputNode->GetClass()->FindPropertyByName(TEXT("DataInterface")));
		return Property ? Cast<UNiagaraDataInterface>(Property->GetObjectPropertyValue_InContainer(InputNode)) : nullptr;
	}

UNiagaraDataInterface* LinkedDataInterface(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin){
		const UEdGraphPin* ResolvedPin = ValuePin(DefaultPin, OverridePin);
		if (!ResolvedPin || ResolvedPin->LinkedTo.Num() != 1 || !ResolvedPin->LinkedTo[0])
		{
			return nullptr;
		}
		if (UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(ResolvedPin->LinkedTo[0]->GetOwningNode()))
		{
			return NodeDataInterface(InputNode);
		}
		return nullptr;
	}

UNiagaraDataInterface* DefaultDataInterface(UNiagaraNodeFunctionCall& Node, const FString& InputName){
		UNiagaraGraph* CalledGraph = Node.GetCalledGraph();
		if (!CalledGraph)
		{
			return nullptr;
		}
		for (UEdGraphNode* GraphNode : CalledGraph->Nodes)
		{
			UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(GraphNode);
			if (!InputNode || !NodeDataInterface(InputNode))
			{
				continue;
			}
			const FString Name = FNiagaraParameterHandle(InputNode->Input.GetName()).GetName().ToString();
			if (Name == InputName)
			{
				return NodeDataInterface(InputNode);
			}
		}
		return nullptr;
	}

void GetCurveChannels(UNiagaraDataInterface* Data, TArray<CurveChannel>& OutChannels){
		OutChannels.Reset();
		if (UNiagaraDataInterfaceCurve* FloatCurve = Cast<UNiagaraDataInterfaceCurve>(Data))
		{
			OutChannels.Add({TEXT("value"), &FloatCurve->Curve});
			return;
		}
		if (UNiagaraDataInterfaceVector2DCurve* Vector2Curve = Cast<UNiagaraDataInterfaceVector2DCurve>(Data))
		{
			OutChannels.Add({TEXT("x"), &Vector2Curve->XCurve});
			OutChannels.Add({TEXT("y"), &Vector2Curve->YCurve});
			return;
		}
		if (UNiagaraDataInterfaceVectorCurve* VectorCurve = Cast<UNiagaraDataInterfaceVectorCurve>(Data))
		{
			OutChannels.Add({TEXT("x"), &VectorCurve->XCurve});
			OutChannels.Add({TEXT("y"), &VectorCurve->YCurve});
			OutChannels.Add({TEXT("z"), &VectorCurve->ZCurve});
			return;
		}
		if (UNiagaraDataInterfaceVector4Curve* Vector4Curve = Cast<UNiagaraDataInterfaceVector4Curve>(Data))
		{
			OutChannels.Add({TEXT("x"), &Vector4Curve->XCurve});
			OutChannels.Add({TEXT("y"), &Vector4Curve->YCurve});
			OutChannels.Add({TEXT("z"), &Vector4Curve->ZCurve});
			OutChannels.Add({TEXT("w"), &Vector4Curve->WCurve});
			return;
		}
		if (UNiagaraDataInterfaceColorCurve* ColorCurve = Cast<UNiagaraDataInterfaceColorCurve>(Data))
		{
			OutChannels.Add({TEXT("r"), &ColorCurve->RedCurve});
			OutChannels.Add({TEXT("g"), &ColorCurve->GreenCurve});
			OutChannels.Add({TEXT("b"), &ColorCurve->BlueCurve});
			OutChannels.Add({TEXT("a"), &ColorCurve->AlphaCurve});
		}
	}

TSharedPtr<FJsonObject> CurveChannelJson(const TCHAR* Name, const FRichCurve& Curve){
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (const FRichCurveKey& Key : Curve.GetConstRefOfKeys())
		{
			Keys.Add(MakeShared<FJsonValueObject>(FUnrealMCPUtils::RichCurveKeyToJson(Key)));
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Name);
		Json->SetStringField(TEXT("pre"), FUnrealMCPUtils::RichCurveExtrapolationToString(Curve.PreInfinityExtrap));
		Json->SetStringField(TEXT("post"), FUnrealMCPUtils::RichCurveExtrapolationToString(Curve.PostInfinityExtrap));
		Json->SetArrayField(TEXT("keys"), Keys);
		return Json;
	}

FString DataAssetPath(UNiagaraDataInterface* Data){
		if (!Data)
		{
			return FString();
		}
		if (UNiagaraDataInterfaceStaticMesh* Mesh = Cast<UNiagaraDataInterfaceStaticMesh>(Data))
		{
			if (Mesh->DefaultMesh)
			{
				return Mesh->DefaultMesh->GetPathName();
			}
			return Mesh->PreviewMesh.IsNull() ? FString() : Mesh->PreviewMesh.ToSoftObjectPath().ToString();
		}
		if (const DataAssetProperty* Property = FindDataAssetProperty(Data->GetClass(), FString()))
		{
			return ReadAssetPropertyPath(Data, Property->Property);
		}
		return FString();
	}

TSharedPtr<FJsonObject> DataAssetMap(UNiagaraDataInterface* Data){
		TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
		TArray<const DataAssetProperty*> Properties;
		FindDataAssetProperties(Data ? Data->GetClass() : nullptr, Properties);
		for (const DataAssetProperty* Property : Properties)
		{
			const FString Path = ReadAssetPropertyPath(Data, Property->Property);
			if (!Path.IsEmpty())
			{
				Result->SetStringField(Property->Alias, Path);
			}
		}
		return Result;
	}

TSharedPtr<FJsonObject> InputJson(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, const ResolvedInput& Input, bool bIncludeNested){
		const FNiagaraParameterHandle Aliased = AliasedInputHandle(ModuleNode, Input.DefaultPin ? FNiagaraParameterHandle(Input.DefaultPin->PinName) : FNiagaraParameterHandle(*Input.Name));
		UEdGraphPin* OverridePin = FindOverridePin(ModuleNode, Aliased);
		const UserParamType Type = ClassifyType(Input.Type);
		const InputMode Mode = ClassifyInputMode(Input.DefaultPin, OverridePin, Input.Type);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Input.Name);
		Json->SetStringField(TEXT("type"), PublicTypeName(Input.Type, Type));
		Json->SetBoolField(TEXT("supported"), Type.Kind != UserParamKind::Unsupported);
		Json->SetStringField(TEXT("mode"), InputModeName(Mode));
		if (Mode == InputMode::Local && Type.Kind != UserParamKind::Unsupported)
		{
			FNiagaraVariable Variable;
			if (TryReadLocalInput(Emitter, Script, ModuleNode, Input.DefaultPin, OverridePin, Input.Type, Variable)
				&& Variable.GetType() == Input.Type)
			{
				AddVariableValue(Json, Type, Variable);
			}
		}
		else if (Mode == InputMode::Linked)
		{
			Json->SetStringField(TEXT("parameter"), LinkedParameterName(Input.DefaultPin, OverridePin));
		}
		else if (Mode == InputMode::Dynamic)
		{
			if (UNiagaraNodeFunctionCall* DynamicNode = LinkedFunctionCall(Input.DefaultPin, OverridePin))
			{
				Json->SetStringField(TEXT("script"), ModuleScriptPath(*DynamicNode));
				if (bIncludeNested)
				{
					TArray<ResolvedInput> ChildInputs;
					CollectInputs(Emitter, Script, *DynamicNode, ChildInputs);
					TArray<TSharedPtr<FJsonValue>> Children;
					for (const ResolvedInput& Child : ChildInputs)
					{
						Children.Add(MakeShared<FJsonValueObject>(InputJson(Emitter, Script, *DynamicNode, Child, false)));
					}
					Json->SetArrayField(TEXT("inputs"), Children);
				}
			}
		}

		const UClass* DataClass = Input.Type.GetClass();
		UNiagaraDataInterface* Data = LinkedDataInterface(Input.DefaultPin, OverridePin);
		if (!Data)
		{
			Data = DefaultDataInterface(ModuleNode, Input.Name);
		}
		if (Mode == InputMode::Data && IsCurveClass(DataClass))
		{
			TArray<TSharedPtr<FJsonValue>> Channels;
			TArray<CurveChannel> CurveChannels;
			GetCurveChannels(Data, CurveChannels);
			if (CurveChannels.Num() == 0)
			{
				UNiagaraDataInterface* EmptyProbe = nullptr;
				if (DataClass == UNiagaraDataInterfaceCurve::StaticClass())
				{
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("value"), FRichCurve())));
				}
				else if (DataClass == UNiagaraDataInterfaceVector2DCurve::StaticClass())
				{
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("x"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("y"), FRichCurve())));
				}
				else if (DataClass == UNiagaraDataInterfaceVectorCurve::StaticClass())
				{
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("x"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("y"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("z"), FRichCurve())));
				}
				else if (DataClass == UNiagaraDataInterfaceVector4Curve::StaticClass())
				{
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("x"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("y"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("z"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("w"), FRichCurve())));
				}
				else
				{
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("r"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("g"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("b"), FRichCurve())));
					Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(TEXT("a"), FRichCurve())));
				}
				(void)EmptyProbe;
			}
			else
			{
				for (const CurveChannel& Channel : CurveChannels)
				{
					if (Channel.Curve)
					{
						Channels.Add(MakeShared<FJsonValueObject>(CurveChannelJson(Channel.Name, *Channel.Curve)));
					}
				}
			}
			Json->SetArrayField(TEXT("channels"), Channels);
		}
		else if (IsAssetDataClass(DataClass))
		{
			const FString AssetPath = DataAssetPath(Data);
			if (Mode == InputMode::Data || Data)
			{
				Json->SetStringField(TEXT("asset"), AssetPath);
				TArray<const DataAssetProperty*> Properties;
				FindDataAssetProperties(DataClass, Properties);
				if (Properties.Num() > 1)
				{
					Json->SetObjectField(TEXT("assets"), DataAssetMap(Data));
				}
			}
		}
		return Json;
	}

bool FillSupportedValue(FNiagaraVariable& Variable, const UserParamType& Type, const TSharedPtr<FJsonValue>& Value, FString& OutCode, FString& OutError){
		if (!Value.IsValid() || Value->IsNull())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("value is required");
			return false;
		}
		switch (Type.Kind)
		{
		case UserParamKind::Bool:
		{
			bool bBool = false;
			if (!Value->TryGetBool(bBool))
			{
				OutCode = TEXT("TypeMismatch");
				OutError = TEXT("value must be a bool");
				return false;
			}
			Variable.SetValue(FNiagaraBool(bBool));
			return true;
		}
		case UserParamKind::Int:
		{
			int32 IntValue = 0;
			if (!ReadIntValue(Value, IntValue, OutError))
			{
				OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
				return false;
			}
			Variable.SetValue(IntValue);
			return true;
		}
		case UserParamKind::Float:
		{
			double Number = 0.0;
			if (!ReadFiniteNumber(Value, Number, OutError))
			{
				OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
				return false;
			}
			Variable.SetValue(static_cast<float>(Number));
			return true;
		}
		case UserParamKind::Vec2:
		{
			TArray<float> Components;
			if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y")}, Components, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			Variable.SetValue(FVector2D(Components[0], Components[1]));
			return true;
		}
		case UserParamKind::Vec3:
		{
			TArray<float> Components;
			if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z")}, Components, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			Variable.SetValue(FVector(Components[0], Components[1], Components[2]));
			return true;
		}
		case UserParamKind::Vec4:
		{
			TArray<float> Components;
			if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")}, Components, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			Variable.SetValue(FVector4(Components[0], Components[1], Components[2], Components[3]));
			return true;
		}
		case UserParamKind::Color:
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				OutCode = TEXT("TypeMismatch");
				OutError = TEXT("value must be an object");
				return false;
			}
			float R = 0.f;
			float G = 0.f;
			float B = 0.f;
			float A = 1.f;
			if (!ReadComponent(*Object, TEXT("r"), true, 0.f, R, OutError)
				|| !ReadComponent(*Object, TEXT("g"), true, 0.f, G, OutError)
				|| !ReadComponent(*Object, TEXT("b"), true, 0.f, B, OutError)
				|| !ReadComponent(*Object, TEXT("a"), false, 1.f, A, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			Variable.SetValue(FLinearColor(R, G, B, A));
			return true;
		}
		case UserParamKind::Quat:
		{
			TArray<float> Components;
			if (!ReadVectorObject(Value, {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")}, Components, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			Variable.SetValue(FQuat(Components[0], Components[1], Components[2], Components[3]));
			return true;
		}
		case UserParamKind::Enum:
		{
			int32 EnumValue = 0;
			if (Value->Type == EJson::String)
			{
				const int64 Raw = Type.Enum->GetValueByName(FName(*Value->AsString()));
				if (Raw == INDEX_NONE)
				{
					OutCode = TEXT("InvalidRequest");
					OutError = FString::Printf(TEXT("Enumerator '%s' was not found"), *Value->AsString());
					return false;
				}
				EnumValue = static_cast<int32>(Raw);
			}
			else if (!ReadIntValue(Value, EnumValue, OutError))
			{
				OutCode = Value->Type == EJson::Number ? TEXT("InvalidRequest") : TEXT("TypeMismatch");
				return false;
			}
			else if (!Type.Enum->IsValidEnumValue(EnumValue))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Enumerator value %d was not found"), EnumValue);
				return false;
			}
			Variable.SetValue(EnumValue);
			return true;
		}
		default:
			OutCode = TEXT("UnsupportedType");
			OutError = TEXT("Unsupported parameter type");
			return false;
		}
	}

bool FindResolvedInput(
		const TArray<ResolvedInput>& Inputs,
		const FString& Name,
		int32& OutIndex,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates){
		OutIndex = INDEX_NONE;
		int32 Count = 0;
		for (int32 Index = 0; Index < Inputs.Num(); ++Index)
		{
			if (Inputs[Index].Name == Name)
			{
				OutIndex = Index;
				++Count;
			}
		}
		if (Count == 0)
		{
			OutCode = TEXT("InputNotFound");
			TArray<FString> Names;
			Names.Reserve(Inputs.Num());
			for (const ResolvedInput& Input : Inputs)
			{
				Names.Add(Input.Name);
			}
			if (OutCandidates)
			{
				*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, Name);
			}
			OutError = FString::Printf(TEXT("Input '%s' was not found"), *Name)
				+ FUnrealMCPUtils::SuggestNames(Names, Name);
			return false;
		}
		if (Count > 1)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Input '%s' is not unique"), *Name);
			return false;
		}
		return true;
	}

const TCHAR* SortModeName(ENiagaraSortMode Mode){
		switch (Mode)
		{
		case ENiagaraSortMode::ViewDepth:
			return TEXT("view_depth");
		case ENiagaraSortMode::ViewDistance:
			return TEXT("view_distance");
		case ENiagaraSortMode::CustomAscending:
			return TEXT("custom_ascending");
		case ENiagaraSortMode::CustomDecending:
			return TEXT("custom_decending");
		default:
			return TEXT("none");
		}
	}

const TCHAR* SpriteAlignmentName(ENiagaraSpriteAlignment Alignment){
		switch (Alignment)
		{
		case ENiagaraSpriteAlignment::VelocityAligned:
			return TEXT("velocity");
		case ENiagaraSpriteAlignment::CustomAlignment:
			return TEXT("custom");
		default:
			return TEXT("unaligned");
		}
	}

const TCHAR* SpriteFacingName(ENiagaraSpriteFacingMode Facing){
		switch (Facing)
		{
		case ENiagaraSpriteFacingMode::FaceCameraPlane:
			return TEXT("face_camera_plane");
		case ENiagaraSpriteFacingMode::CustomFacingVector:
			return TEXT("custom");
		case ENiagaraSpriteFacingMode::FaceCameraPosition:
			return TEXT("face_camera_position");
		case ENiagaraSpriteFacingMode::FaceCameraDistanceBlend:
			return TEXT("face_camera_distance_blend");
		default:
			return TEXT("face_camera");
		}
	}

const TCHAR* MeshFacingName(ENiagaraMeshFacingMode Facing){
		switch (Facing)
		{
		case ENiagaraMeshFacingMode::Velocity:
			return TEXT("velocity");
		case ENiagaraMeshFacingMode::CameraPosition:
			return TEXT("camera_position");
		case ENiagaraMeshFacingMode::CameraPlane:
			return TEXT("camera_plane");
		default:
			return TEXT("default");
		}
	}
}
