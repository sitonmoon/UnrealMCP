// Shared declarations for _NiagaraHandler. Definitions live in UnrealMCPNiagaraHandler.cpp.
#pragma once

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

namespace _NiagaraHandler
{
void KillSystemInstances(const UNiagaraSystem* System);

	void SyncOverview(UNiagaraSystem* System);

	void RemoveEmitterGraphNodes(UNiagaraSystem* System, const FGuid& HandleId);

	FString SourceEmitterPath(const FNiagaraEmitterHandle& Handle);

	TSharedPtr<FJsonObject> EmitterHandleJson(const FNiagaraEmitterHandle& Handle);

	void AddSystemState(const TSharedPtr<FJsonObject>& Payload, const UNiagaraSystem* System);

	TSharedPtr<FJsonObject> NiagaraInfoJson(UObject* Asset);

	void CompileSystem(UNiagaraSystem* System, bool bCompile, bool bRequest);

	FUnrealMCPResult FinishNewSystem(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload);

	FUnrealMCPResult FinishExisting(UNiagaraSystem* System, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload);

	FString ShortUserName(const FString& Name);

	TArray<FString> UserParameterNames(const FNiagaraUserRedirectionParameterStore& Store);

	FString ParameterNotFoundMessage(
		const FString& Name,
		const FNiagaraUserRedirectionParameterStore& Store);

	bool ValidateUserName(const FString& Name, FString& OutCode, FString& OutError);

	bool ResolveUserType(const FString& TypeName, FNiagaraTypeDefinition& OutType, FString& OutCode, FString& OutError);

	bool FindUserParameterCopy(const FNiagaraUserRedirectionParameterStore& Store, const FString& Name, FNiagaraVariable& OutVariable);


	TSharedPtr<FJsonObject> Vector4Json(float X, float Y, float Z, float W);

	TSharedPtr<FJsonObject> ParameterJson(const FNiagaraUserRedirectionParameterStore& Store, const FNiagaraVariable& Variable);

	bool ReadFiniteNumber(const TSharedPtr<FJsonValue>& Value, double& OutNumber, FString& OutError);

	bool ReadIntValue(const TSharedPtr<FJsonValue>& Value, int32& OutValue, FString& OutError);

	bool ReadComponent(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool bRequired, float DefaultValue, float& OutValue, FString& OutError);

	bool ReadVectorObject(const TSharedPtr<FJsonValue>& Value, const TArray<const TCHAR*>& Keys, TArray<float>& OutValues, FString& OutError);

	bool ApplyUserValue(
		FNiagaraUserRedirectionParameterStore& Store,
		const FNiagaraVariable& Variable,
		const TSharedPtr<FJsonValue>& Value,
		FString& OutCode,
		FString& OutError,
		bool bWrite);

	bool ReadIndex(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, int32& OutIndex, bool& bPresent, FString& OutCode, FString& OutError);

	FUnrealMCPResult IndexNotFoundError(
		const TCHAR* Code, const TCHAR* Kind, const TCHAR* CountField, int32 Index, int32 Count);

	bool StageSelectorPresent(const TSharedPtr<FJsonObject>& Params, const TCHAR* IndexKey, const TCHAR* IdKey);

	bool ReadGuidField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FGuid& OutGuid, bool& bPresent, FString& OutCode, FString& OutError);

	bool FindEventIndex(const UNiagaraEmitter* Emitter, const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutCode, FString& OutError);

	FGuid MergeId(const UObject* Object);

	bool FindSimulationStageIndex(UNiagaraEmitter* Emitter, const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutCode, FString& OutError);

	bool FindStageScript(UNiagaraEmitter* Emitter, const FString& StageName, const TSharedPtr<FJsonObject>& Params, UNiagaraScript*& OutScript, FString& OutCode, FString& OutError);

	UEdGraphPin* ParameterMapPin(UEdGraphNode* Node, EEdGraphPinDirection Direction);

	UEdGraphPin* ParameterMapInputPin(UEdGraphNode* Node);

	UEdGraphPin* ParameterMapOutputPin(UEdGraphNode* Node);

	bool IsRapidIterationType(const FNiagaraTypeDefinition& Type);

	FNiagaraVariable CreateRapidIterationParameter(const FString& UniqueEmitterName, ENiagaraScriptUsage Usage, const FName& AliasedInputName, const FNiagaraTypeDefinition& InputType);

	void NotifyGraphNeedsRecompile(UEdGraph* Graph);

	UNiagaraNodeOutput* FindOutputNode(UNiagaraGraph* Graph, const UNiagaraScript* Script);

	void GetOrderedModuleNodes(UNiagaraNodeOutput* Output, TArray<UNiagaraNodeFunctionCall*>& OutModules);

	UEdGraphNode* OverrideNode(UNiagaraNodeFunctionCall& ModuleNode);

	UEdGraphPin* FindStaticSwitchPin(UNiagaraNodeFunctionCall& ModuleNode, const FName& Name);

	UEdGraphPin* FindOverridePin(UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& Aliased);

	void ClearPinLinks(UEdGraphPin* Pin, UEdGraph* Graph);

	UEdGraphNode* GetOrCreateOverrideNode(UNiagaraNodeFunctionCall& ModuleNode);

	UEdGraphPin* GetOrCreateOverridePin(UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& Aliased, const FNiagaraTypeDefinition& Type);

	bool CollectModules(UNiagaraScript* Script, UNiagaraGraph*& OutGraph, UNiagaraNodeOutput*& OutOutput, TArray<UNiagaraNodeFunctionCall*>& OutModules);

	bool RequireStage(
		UNiagaraEmitter* Emitter,
		const FString& StageName,
		const TSharedPtr<FJsonObject>& Params,
		UNiagaraScript*& OutScript,
		UNiagaraGraph*& OutGraph,
		UNiagaraNodeOutput*& OutOutput,
		TArray<UNiagaraNodeFunctionCall*>& OutModules,
		FString& OutCode,
		FString& OutError);

	FString ModuleScriptPath(const UNiagaraNodeFunctionCall& ModuleNode);

	TSharedPtr<FJsonObject> ModuleJson(UNiagaraNodeFunctionCall& ModuleNode, int32 Index);

	FString InputShortName(const UEdGraphPin* Pin);

	FNiagaraParameterHandle AliasedInputHandle(const UNiagaraNodeFunctionCall& ModuleNode, const FNiagaraParameterHandle& ModuleHandle);

	bool TryReadLocalInput(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type, FNiagaraVariable& OutVariable);

	FString ReadAssetPropertyPath(UNiagaraDataInterface* Data, FName PropertyName);

	bool IsCurveClass(const UClass* Class);

	bool IsAssetDataClass(const UClass* Class);

	const UEdGraphPin* ValuePin(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin);

	UNiagaraNodeFunctionCall* LinkedFunctionCall(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin);

	FString LinkedParameterName(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin);

	UNiagaraDataInterface* NodeDataInterface(const UNiagaraNodeInput* InputNode);

	UNiagaraDataInterface* LinkedDataInterface(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin);

	UNiagaraDataInterface* DefaultDataInterface(UNiagaraNodeFunctionCall& Node, const FString& InputName);

	FString DataAssetPath(UNiagaraDataInterface* Data);

	TSharedPtr<FJsonObject> DataAssetMap(UNiagaraDataInterface* Data);

	const TCHAR* SortModeName(ENiagaraSortMode Mode);

	const TCHAR* SpriteAlignmentName(ENiagaraSpriteAlignment Alignment);

	const TCHAR* SpriteFacingName(ENiagaraSpriteFacingMode Facing);

	const TCHAR* MeshFacingName(ENiagaraMeshFacingMode Facing);

	const TCHAR* RibbonFacingName(ENiagaraRibbonFacingMode Facing);

	const TCHAR* RibbonShapeName(ENiagaraRibbonShapeMode Shape);

	const TCHAR* DrawDirectionName(ENiagaraRibbonDrawDirection Direction);

	FString RendererTypeName(const UNiagaraRendererProperties* Renderer);

	FString AssetPath(const UObject* Object);

	bool ReadOptionalString(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, FString& OutValue, FString& OutCode, FString& OutError);

	bool ReadBoolField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, bool& OutValue, FString& OutCode, FString& OutError);

	bool ReadVectorField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, const TArray<const TCHAR*>& Components, bool& bPresent, TArray<float>& OutValues, FString& OutCode, FString& OutError);

	bool LoadMaterial(const FString& Path, UMaterialInterface*& OutMaterial, FString& OutCode, FString& OutError);

	bool LoadStaticMesh(const FString& Path, UStaticMesh*& OutMesh, FString& OutCode, FString& OutError);

	bool RejectRendererField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Field, const FString& TypeName, FString& OutCode, FString& OutError);

	bool ReadOptionalSignedInt(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutCode, FString& OutError);

	bool ReadNonNegativeFloat(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, float& OutValue, FString& OutCode, FString& OutError);

	TSharedPtr<FJsonObject> RendererJson(const UNiagaraRendererProperties* Renderer, int32 Index);

	TSharedPtr<FJsonObject> EmitterSelector(const TSharedPtr<FJsonObject>& Params);

	void ClearOverrideValue(UEdGraphPin* Pin, UEdGraph* Graph);

	void AddScriptStage(const TSharedPtr<FJsonObject>& Payload, UNiagaraEmitter* Emitter, UNiagaraScript* Script, const FString& StageName);

	bool DynamicScriptMatches(UNiagaraScript* Script, const FNiagaraTypeDefinition& Type, FString& OutCode, FString& OutError);

	bool LinkOverride(UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type, const FString& Parameter, FString& OutError);

	bool SetDynamicOverride(UEdGraphPin* OverridePin, UNiagaraScript* DynamicScript, const FNiagaraTypeDefinition& Type, FString& OutError);

	void CopyCurves(UNiagaraDataInterface* Source, UNiagaraDataInterface* Dest);

	bool ApplyDataAsset(UNiagaraDataInterface* Data, UObject* Asset, const FString& Alias, FString& OutCode, FString& OutError);

	bool ResetScriptGraph(UNiagaraGraph* Graph, ENiagaraScriptUsage Usage, const FGuid& UsageId, FString& OutError);

	void RemoveScriptGraph(UNiagaraGraph* Graph, ENiagaraScriptUsage Usage, const FGuid& UsageId);

	UNiagaraGraph* EmitterGraph(UNiagaraEmitter* Emitter);

	const TCHAR* ExecutionModeName(EScriptExecutionMode Mode);

	TSharedPtr<FJsonObject> EventJson(const FNiagaraEventScriptProperties& Event, int32 Index);

	bool ReadOptionalBool(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, bool& OutValue, FString& OutCode, FString& OutError);

	const TCHAR* IterationSourceName(ENiagaraIterationSource Source);

	TSharedPtr<FJsonObject> SimulationStageJson(UNiagaraSimulationStageBase* Stage, int32 Index);

	bool FindDataInterfaceVariable(UNiagaraEmitter* Emitter, const FString& Name, FNiagaraVariable& OutVariable, FString& OutCode, FString& OutError);

	FString BindingAttribute(const FNiagaraVariableAttributeBinding& Binding);

	TSharedPtr<FJsonObject> BindingJson(const FString& Name, const FString& Attribute);

	void AddBinding(TArray<TSharedPtr<FJsonValue>>& OutBindings, const TCHAR* Name, const FNiagaraVariableAttributeBinding& Binding);

	FNiagaraVariableAttributeBinding* NamedBinding(UNiagaraRendererProperties* Renderer, const FString& Name);

	void AppendNamedBindings(UNiagaraRendererProperties* Renderer, TArray<TSharedPtr<FJsonValue>>& OutBindings);

	TArray<FNiagaraMaterialAttributeBinding>* MaterialBindings(UNiagaraRendererProperties* Renderer);

	bool MaterialTypeAllowed(const FNiagaraTypeDefinition& Type);

	FString MaterialTypeName(const FNiagaraTypeDefinition& Type);

	FString DataInterfaceTypeName(const UClass* DataClass);

	void CollectEmitterScripts(UNiagaraEmitter* Emitter, TArray<UNiagaraScript*>& OutScripts);

	bool NormalizeAssetPath(const FString& Input, FString& OutObjectPath, FString& OutPackagePath);

	bool AssetPathMatches(
		const FString& Path,
		const FString& ObjectPath,
		const FString& PackagePath);

	int32 CountDataInterfaceReferences(
		UObject* Asset,
		const FString& SourceObjectPath,
		const FString& SourcePackagePath);

	enum class UserParamKind : uint8
	{
		Bool,
		Int,
		Float,
		Vec2,
		Vec3,
		Vec4,
		Color,
		Quat,
		Enum,
		Unsupported
	};

	struct EmitterRef
	{
		int32 Index = INDEX_NONE;
		FString Code;
		FString Error;
		TSharedPtr<FJsonObject> Details;
	};

	enum class InputMode : uint8
	{
		Local,
		Linked,
		Dynamic,
		Data
	};

	struct EmitterTarget
	{
		UNiagaraSystem* System = nullptr;
		UNiagaraEmitter* Emitter = nullptr;
		int32 HandleIndex = INDEX_NONE;
		FString Code;
		FString Error;
		TSharedPtr<FJsonObject> Details;
	};

	struct ResolvedInput
	{
		FString Name;
		const UEdGraphPin* DefaultPin = nullptr;
		FNiagaraTypeDefinition Type;
		bool bStaticSwitchOnly = false;
	};

	struct RendererPatch
	{
		bool bMaterial = false;
		UMaterialInterface* Material = nullptr;
		bool bAlignment = false;
		ENiagaraSpriteAlignment Alignment = ENiagaraSpriteAlignment::Unaligned;
		bool bSpriteFacing = false;
		ENiagaraSpriteFacingMode SpriteFacing = ENiagaraSpriteFacingMode::FaceCamera;
		bool bMeshFacing = false;
		ENiagaraMeshFacingMode MeshFacing = ENiagaraMeshFacingMode::Default;
		bool bRibbonFacing = false;
		ENiagaraRibbonFacingMode RibbonFacing = ENiagaraRibbonFacingMode::Screen;
		bool bSort = false;
		ENiagaraSortMode SortMode = ENiagaraSortMode::None;
		bool bSubImageSize = false;
		FVector2D SubImageSize = FVector2D::UnitVector;
		bool bSubImageBlend = false;
		bool bSubImageBlendValue = false;
		bool bPivot = false;
		FVector2D Pivot = FVector2D(0.5f, 0.5f);
		bool bMesh = false;
		UStaticMesh* Mesh = nullptr;
		bool bScale = false;
		FVector Scale = FVector::OneVector;
		bool bShape = false;
		ENiagaraRibbonShapeMode Shape = ENiagaraRibbonShapeMode::Plane;
		bool bDrawDirection = false;
		ENiagaraRibbonDrawDirection DrawDirection = ENiagaraRibbonDrawDirection::FrontToBack;
		bool bInverseSquared = false;
		bool bInverseSquaredValue = false;
		bool bAffectsTranslucency = false;
		bool bAffectsTranslucencyValue = false;
		bool bAlphaScales = false;
		bool bAlphaScalesValue = false;
		bool bRadiusScale = false;
		float RadiusScale = 1.0f;
		bool bDefaultExponent = false;
		float DefaultExponent = 1.0f;
		bool bColorAdd = false;
		FVector ColorAdd = FVector::ZeroVector;
		bool bRendererVisibility = false;
		int32 RendererVisibility = 0;
		bool bComponentClass = false;
		UClass* ComponentClass = nullptr;
		bool bComponentCount = false;
		int32 ComponentCount = 1;
		bool bAssignOnId = false;
		bool bAssignOnIdValue = false;
		bool bOnlyCreateOnSpawn = false;
		bool bOnlyCreateOnSpawnValue = false;
		bool bVisualize = false;
		bool bVisualizeValue = false;

		bool HasAny() const
		{
			return bMaterial || bAlignment || bSpriteFacing || bMeshFacing || bRibbonFacing || bSort || bSubImageSize
				|| bSubImageBlend || bPivot || bMesh || bScale || bShape || bDrawDirection || bInverseSquared
				|| bAffectsTranslucency || bAlphaScales || bRadiusScale || bDefaultExponent || bColorAdd
				|| bRendererVisibility || bComponentClass || bComponentCount || bAssignOnId || bOnlyCreateOnSpawn
				|| bVisualize;
		}
	};

	template <typename T>
	struct NamedValue
	{
		const TCHAR* Name;
		T Value;
	};

	struct CurveChannel
	{
		const TCHAR* Name = nullptr;
		FRichCurve* Curve = nullptr;
	};

	struct DataAssetProperty
	{
		const UClass* DataClass = nullptr;
		const TCHAR* PublicType = nullptr;
		FName Property;
		const UClass* AssetClass = nullptr;
		const TCHAR* ErrorCode = nullptr;
		const TCHAR* Alias = nullptr;
	};

	template <typename T>
	bool ParseNamed(const FString& Text, const NamedValue<T>* Table, int32 Count, T& OutValue)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Text == Table[Index].Name)
			{
				OutValue = Table[Index].Value;
				return true;
			}
		}
		return false;
	};

	struct CurveWrite
	{
		FString Name;
		TArray<FRichCurveKey> Keys;
		ERichCurveExtrapolation Pre = RCCE_Constant;
		ERichCurveExtrapolation Post = RCCE_Constant;
	};

	struct EventPatch
	{
		bool bSourceEmitter = false;
		FGuid SourceEmitter;
		bool bSourceEvent = false;
		FString SourceEvent;
		bool bExecution = false;
		EScriptExecutionMode Execution = EScriptExecutionMode::EveryParticle;
		bool bSpawn = false;
		int32 SpawnNumber = 0;
		bool bMax = false;
		int32 MaxEvents = 0;
		bool bRandom = false;
		bool bRandomValue = false;
		bool bMin = false;
		int32 MinSpawn = 0;

		bool HasAny() const
		{
			return bSourceEmitter || bSourceEvent || bExecution || bSpawn || bMax || bRandom || bMin;
		}
	};

	struct StagePatch
	{
		bool bName = false;
		FString Name;
		bool bEnabled = false;
		bool bEnabledValue = false;
		bool bIteration = false;
		ENiagaraIterationSource Iteration = ENiagaraIterationSource::Particles;
		bool bIterations = false;
		int32 Iterations = 1;
		bool bSpawnOnly = false;
		bool bSpawnOnlyValue = false;
		bool bData = false;
		FString DataInterface;

		bool HasAny() const
		{
			return bName || bEnabled || bIteration || bIterations || bSpawnOnly || bData;
		}
	};

	struct DataInterfaceRow
	{
		UNiagaraDataInterface* Data = nullptr;
		const UClass* DataClass = nullptr;
		FString Name;
		FString Parameter;
		FString Kind;
		FString Scope;
		FString EmitterId;
		FString EmitterName;
		FString Stage;
		int32 ModuleIndex = INDEX_NONE;
		FString ModuleName;
		FString Input;
		FString Source;
	};

	struct ScanBudget
	{
		double Deadline = 0.0;
		int32 MaxObjects = 20000;
		int32 Scanned = 0;
		bool bStopped = false;
		FString Reason;

		ScanBudget()
			: Deadline(FPlatformTime::Seconds() + 30.0)
		{
		}

		ScanBudget(int32 InMaxObjects, double InMaxSeconds)
			: Deadline(FPlatformTime::Seconds() + FMath::Max(0.0, InMaxSeconds))
			, MaxObjects(FMath::Max(1, InMaxObjects))
		{
		}

		bool Consume()
		{
			if (bStopped)
			{
				return false;
			}
			if (Scanned >= MaxObjects)
			{
				bStopped = true;
				Reason = TEXT("objects");
				return false;
			}
			++Scanned;
			if ((Scanned % 64) == 0 && FPlatformTime::Seconds() > Deadline)
			{
				bStopped = true;
				Reason = TEXT("time");
				return false;
			}
			return true;
		}
	};

	struct UserParamType
	{
		UserParamKind Kind = UserParamKind::Unsupported;
		FString Name;
		UEnum* Enum = nullptr;
	};

	struct BoundInput
	{
		UNiagaraNodeFunctionCall* Node = nullptr;
		ResolvedInput Input;
		FString Name;
	};

	struct DataInterfaceRepoint
	{
		UNiagaraDataInterface* Data = nullptr;
		const DataAssetProperty* Property = nullptr;
		FString OldPath;
	};

	template <typename TCallback>
	void ForEachEditorParameterDataInterface(
		UObject* Adapter,
		TCallback&& Callback,
		ScanBudget* Budget = nullptr)
	{
		if (!Adapter)
		{
			return;
		}
		ForEachObjectWithOuter(Adapter, [&Callback, Budget](UObject* Object)
		{
			if (Budget && !Budget->Consume())
			{
				return;
			}
			if (!Object || Object->GetClass()->GetName() != TEXT("NiagaraScriptVariable"))
			{
				return;
			}
			const FStructProperty* VariableProperty = CastField<FStructProperty>(
				Object->GetClass()->FindPropertyByName(TEXT("Variable")));
			if (!VariableProperty || VariableProperty->Struct != FNiagaraVariable::StaticStruct())
			{
				return;
			}
			const FNiagaraVariable* Variable = VariableProperty->ContainerPtrToValuePtr<FNiagaraVariable>(Object);
			if (!Variable || !Variable->GetType().IsValid() || !Variable->GetType().IsDataInterface())
			{
				return;
			}
			const FStructProperty* VariantProperty = CastField<FStructProperty>(
				Object->GetClass()->FindPropertyByName(TEXT("DefaultValueVariant")));
			if (!VariantProperty || VariantProperty->Struct != FNiagaraVariant::StaticStruct())
			{
				return;
			}
			const FNiagaraVariant* Variant = VariantProperty->ContainerPtrToValuePtr<FNiagaraVariant>(Object);
			UNiagaraDataInterface* Data = Variant ? Variant->GetDataInterface() : nullptr;
			if (!Data)
			{
				return;
			}
			Callback(*Variable, Data);
		});
	};

	UserParamType ClassifyType(const FNiagaraTypeDefinition& Type);

	EmitterRef FindEmitter(UNiagaraSystem* System, const TSharedPtr<FJsonObject>& Params);

	EmitterTarget ResolveEmitterTarget(UObject* Asset, const TSharedPtr<FJsonObject>& Params);

	void AddTargetIdentity(const TSharedPtr<FJsonObject>& Payload, const EmitterTarget& Target);

	bool BeginTargetEdit(const EmitterTarget& Target, FString& OutError);

	FUnrealMCPResult FinishTarget(const EmitterTarget& Target, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload);

	InputMode ClassifyInputMode(const UEdGraphPin* DefaultPin, const UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type);

	const TCHAR* InputModeName(InputMode Mode);

	void AddVariableValue(const TSharedPtr<FJsonObject>& Json, const UserParamType& Type, const FNiagaraVariable& Variable);

	void CollectInputs(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, TArray<ResolvedInput>& OutInputs);

	const TArray<DataAssetProperty>& DataAssetProperties();

	const DataAssetProperty* FindDataAssetProperty(const UClass* DataClass, const FString& Alias);

	void FindDataAssetProperties(const UClass* DataClass, TArray<const DataAssetProperty*>& OutProperties);

	bool WriteAssetProperty(
		UNiagaraDataInterface* Data,
		const DataAssetProperty& Property,
		UObject* Asset,
		FString& OutCode,
		FString& OutError);

	FString PublicTypeName(const FNiagaraTypeDefinition& Type, const UserParamType& Classified);

	void GetCurveChannels(UNiagaraDataInterface* Data, TArray<CurveChannel>& OutChannels);

	TSharedPtr<FJsonObject> CurveChannelJson(const TCHAR* Name, const FRichCurve& Curve);

	TSharedPtr<FJsonObject> InputJson(UNiagaraEmitter* Emitter, UNiagaraScript* Script, UNiagaraNodeFunctionCall& ModuleNode, const ResolvedInput& Input, bool bIncludeNested = true);

	bool FillSupportedValue(FNiagaraVariable& Variable, const UserParamType& Type, const TSharedPtr<FJsonValue>& Value, FString& OutCode, FString& OutError);

	bool FindResolvedInput(
		const TArray<ResolvedInput>& Inputs,
		const FString& Name,
		int32& OutIndex,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr);

	bool ReadRendererPatch(const TSharedPtr<FJsonObject>& Params, const FString& TypeName, bool bRequireAny, RendererPatch& OutPatch, FString& OutCode, FString& OutError);

	void ApplyRendererPatch(UNiagaraRendererProperties* Renderer, const RendererPatch& Patch);

	bool ComponentPatchAllowed(const UNiagaraComponentRendererProperties* Existing, const RendererPatch& Patch, FString& OutCode, FString& OutError);

	bool BindInput(
		UNiagaraEmitter* Emitter,
		UNiagaraScript* Script,
		UNiagaraNodeFunctionCall& ModuleNode,
		const FString& RequestedName,
		BoundInput& Out,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr);

	UEdGraphPin* PrepareOverridePin(UNiagaraNodeFunctionCall& Node, const ResolvedInput& Input, UEdGraph* Graph);

	bool ValidateLink(const EmitterTarget& Target, const FString& Parameter, const FNiagaraTypeDefinition& Type, FString& OutCode, FString& OutError);

	UNiagaraDataInterface* EnsureDataInterface(UNiagaraNodeFunctionCall& Node, const ResolvedInput& Input, UEdGraph* Graph, UNiagaraDataInterface* CopyFrom);

	bool ParseCurveWrites(const TSharedPtr<FJsonObject>& Params, TArray<CurveWrite>& OutWrites, FString& OutCode, FString& OutError);

	bool ApplyCurveWrites(UNiagaraDataInterface* Data, const TArray<CurveWrite>& Writes, FString& OutCode, FString& OutError);

	bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError);

	bool LoadModuleContext(
		const TSharedPtr<FJsonObject>& Params,
		bool bEmitterName,
		EmitterTarget& OutTarget,
		FString& OutStage,
		int32& OutIndex,
		UNiagaraScript*& OutScript,
		UNiagaraGraph*& OutGraph,
		UNiagaraNodeFunctionCall*& OutModule,
		FUnrealMCPResult& OutError);

	bool ParseSourceEmitter(
		const EmitterTarget& Target,
		const FString& Text,
		FGuid& OutId,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr);

	bool ParseEventPatch(
		const EmitterTarget& Target,
		const TSharedPtr<FJsonObject>& Params,
		EventPatch& OutPatch,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr);

	void ApplyEventPatch(FNiagaraEventScriptProperties& Event, const EventPatch& Patch);

	bool ParseStagePatch(const TSharedPtr<FJsonObject>& Params, StagePatch& OutPatch, FString& OutCode, FString& OutError);

	bool ApplyStagePatch(UNiagaraEmitter* Emitter, UNiagaraSimulationStageBase* Stage, const StagePatch& Patch, FString& OutCode, FString& OutError);

	bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError);

	bool LoadRenderer(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, int32& OutIndex, UNiagaraRendererProperties*& OutRenderer, FUnrealMCPResult& OutError);

	bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError);

	FUnrealMCPResult FinishInputEdit(
		const EmitterTarget& Target,
		const TSharedPtr<FJsonObject>& Params,
		UNiagaraScript* Script,
		UNiagaraGraph* Graph,
		int32 ModuleIndex,
		const BoundInput& Bound);

	bool CurveChannelAllowed(const UClass* Class, const FString& Name);

	TSharedPtr<FJsonObject> DataInterfaceRowJson(const DataInterfaceRow& Row);

	void AddDataInterfaceRow(
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		const DataInterfaceRow& Row,
		bool bDedupe);

	DataInterfaceRow MakeDataInterfaceRow(
		UNiagaraDataInterface* Data,
		const FString& FullName,
		const FString& Kind,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		const FString& Source);

	void CollectStoreDataInterfaces(
		FNiagaraParameterStore& Store,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget);

	void CollectEditorParameterDataInterfaces(
		UObject* Adapter,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget);

	void CollectEmitterDataInterfaces(
		UNiagaraEmitter* Emitter,
		const FString& EmitterId,
		const FString& EmitterName,
		bool bIncludeModuleInputs,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget);

	void CollectPackageDataInterfaces(
		UObject* Asset,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget);

	void CollectDataInterfaceCandidates(
		UObject* Asset,
		const FString& ShortName,
		TArray<UNiagaraDataInterface*>& OutData,
		TArray<FString>& OutNames,
		TArray<FString>& OutSources,
		ScanBudget& Budget);
}
