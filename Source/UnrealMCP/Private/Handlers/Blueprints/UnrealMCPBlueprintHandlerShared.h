// Shared declarations for _BlueprintHandler. Definitions live in UnrealMCPBlueprintHandler.cpp.
#pragma once

#include "Handlers/Blueprints/UnrealMCPBlueprintHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphSchema_K2_Actions.h"
#include "EdGraphUtilities.h"
#include "K2Node_Knot.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/InheritableComponentHandler.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "EdGraphNode_Comment.h"
#include "Engine/TimelineTemplate.h"
#include "K2Node_AddPinInterface.h"
#include "K2Node_AssignDelegate.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeContainer.h"
#include "K2Node_Switch.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "GameFramework/Actor.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Animation/AnimBlueprint.h"
#include "Engine/LevelScriptBlueprint.h"
#include "GameFramework/InputSettings.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_InputAction.h"
#include "K2Node_InputAxisEvent.h"
#include "K2Node_InputKey.h"
#include "K2Node_InputTouch.h"
#include "K2Node_GetSubsystem.h"
#include "ComponentAssetBroker.h"
#include "Components/ChildActorComponent.h"
#include "K2Node_AddComponent.h"
#include "K2Node_SpawnActorFromClass.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SplineComponent.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "WidgetBlueprint.h"
#include "JsonObjectConverter.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/ComponentEditorUtils.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ObjectEditorUtils.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Utils/UnrealMCPUtils.h"

namespace _BlueprintHandler
{
EBlueprintType ParseBlueprintType(const FString& TypeName);

	FUnrealMCPResult FailProperty(const FString& Error, const TCHAR* FallbackCode);

	TSharedPtr<FJsonObject> ComponentNodeToJson(USCS_Node* Node, USCS_Node* ParentNode, bool bInherited);

	AActor* GetGeneratedActor(UBlueprint* Blueprint);

	bool IsActorBlueprint(const UBlueprint* Blueprint);

	bool HasGeneratedClass(const UBlueprint* Blueprint);

	bool HasScsComponent(const UBlueprint* Blueprint, const FName Name);

	bool CompileForActorClass(UBlueprint* Blueprint, FString& OutError);

	bool NeedsActorClass(const UBlueprint* Blueprint, const FString& TargetName);

	bool IsEditableNativeComponent(const UActorComponent* Component);

	UActorComponent* FindBlueprintNativeComponent(UBlueprint* Blueprint, const FName Name, bool& bOutNotEditable);

	TSharedPtr<FJsonObject> NativeComponentToJson(const UActorComponent* Component, const AActor* Owner);

	void CollectNativeComponents(UBlueprint* Blueprint, TArray<TSharedPtr<FJsonValue>>& OutComponents);

	bool IsConstructionScript(const UEdGraph* Graph);

	bool IsK2Schema(const UEdGraph* Graph);

	FString AccessToString(int32 Flags);

	FString NetToString(uint32 Flags);

	bool ParseAccess(const FString& Text, int32& OutFlag, FString& OutError);

	bool ParseNet(const FString& Text, int32& OutFlag, FString& OutError);

	bool CheckNewName(UBlueprint* Blueprint, const FString& Name, FString& OutCode, FString& OutError);

	UK2Node_EditablePinBase* FindGraphEntry(UEdGraph* Graph);

	void FindGraphResults(UEdGraph* Graph, TArray<UK2Node_EditablePinBase*>& OutResults);

	void AppendDataPins(UK2Node_EditablePinBase* Node, EEdGraphPinDirection Direction, TArray<TSharedPtr<FJsonValue>>& OutPins);

	TSharedPtr<FJsonObject> DescribeLocalVariable(const FBPVariableDescription& Variable);

	TArray<TSharedPtr<FJsonValue>> DescribeLocalVariables(const UK2Node_FunctionEntry* Entry);

	TSharedPtr<FJsonObject> DescribeFunctionGraph(UEdGraph* Graph, const FString& Kind);

	TSharedPtr<FJsonObject> DescribeCustomEvent(UK2Node_CustomEvent* Event, UEdGraph* Graph);

	UK2Node_FunctionResult* EnsureFunctionResult(UEdGraph* Graph, UK2Node_FunctionEntry* Entry);

	bool ApplyFunctionSignature(UEdGraph* Graph, const TSharedPtr<FJsonObject>& Params, bool bIsMacro, FString& OutError);

	UFunction* FindGraphFunction(UK2Node_FunctionEntry* Entry);

	void SetEntryFlag(UK2Node_FunctionEntry* Entry, int32 Flag, bool bEnable);

	bool ApplyEntryFlags(UK2Node_FunctionEntry* Entry, const TSharedPtr<FJsonObject>& Params, FString& OutError);

	void ApplyGraphMeta(UEdGraph* Graph, const TSharedPtr<FJsonObject>& Params);

	bool ApplyEventFlags(UK2Node_CustomEvent* Event, const TSharedPtr<FJsonObject>& Params, FString& OutError);

	UEdGraph* FindNamedGraph(const TArray<UEdGraph*>& Graphs, const FString& Name);

	TArray<FString> GraphCandidates(const TArray<UEdGraph*>& Graphs);

	FUnrealMCPResult GraphNotFoundError(
		UBlueprint* Blueprint, const FString& GraphName, const FString& Message);

	UEdGraph* FindGraphByName(UBlueprint* Blueprint, const FString& GraphName, FString& OutError);

	UK2Node_CustomEvent* FindCustomEvent(UBlueprint* Blueprint, const FString& Name, UEdGraph*& OutGraph);

	FString PinDefaultString(const UEdGraphPin* Pin);

	TSharedPtr<FJsonObject> DescribeNode(
		UEdGraphNode* Node,
		bool bResolveLinks = false,
		const FUnrealMCPJsonFieldSet* Fields = nullptr);

	UEdGraphNode* FindNodeByGuid(UEdGraph* Graph, const FString& GuidText, FString& OutError);

	bool IsExecPin(const UEdGraphPin* Pin);

	FString PinKind(const UEdGraphPin* Pin);

	TSharedPtr<FJsonObject> DescribeNodeSummary(UEdGraphNode* Node);

	TSharedPtr<FJsonObject> DescribePinEndpoint(const UEdGraphPin* Pin);

	FUnrealMCPResult NodeLookupError(
		const FString& Error,
		const TArray<UEdGraphNode*>& Candidates,
		const FString& Requested);

	TArray<UEdGraphNode*> NodeGuidCandidates(UEdGraph* Graph, const FString& GuidText, int32 MaxItems);

	FUnrealMCPResult NodeGuidError(
		UEdGraph* Graph,
		const FString& GuidText,
		const FString& Error,
		bool bInvalidGuidAsRequest = true);

	UEdGraphPin* FindPinByName(UEdGraphNode* Node, const FString& PinName, EEdGraphPinDirection Direction);

	TSharedPtr<FJsonObject> PinNameList(UEdGraphNode* Node);

	TSharedPtr<FJsonObject> MakeTraceVia(UEdGraphNode* FromNode, UEdGraphPin* FromPin, UEdGraphNode* ToNode, UEdGraphPin* ToPin);

extern const TCHAR* const KnownNodeFields[];

	const TArray<FString>& NodeFieldNames();

	bool ApplyNodePaging(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<TSharedPtr<FJsonValue>>& AllNodes,
		TArray<TSharedPtr<FJsonValue>>& OutNodes,
		int32& OutOffset,
		int32& OutLimit,
		bool& OutTruncated,
		FString& OutError);

	UEdGraphPin* FindPinOnNode(UEdGraphNode* Node, const FString& PinName, EEdGraphPinDirection Preferred);

	UClass* ResolveNodeClass(const FString& Name, FString& OutError);

	UFunction* ResolveFunctionSpec(
		UBlueprint* Blueprint,
		const FString& Spec,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr);

	UEdGraph* FindEventGraph(UBlueprint* Blueprint, const FString& GraphName, FString& OutError);

	bool ResolveFunctionLocalScope(
		UBlueprint* Blueprint,
		const FString& FunctionName,
		UEdGraph*& OutGraph,
		UK2Node_FunctionEntry*& OutEntry,
		FString& OutCode,
		FString& OutError);

	bool IsLocalVariableNameFree(
		UBlueprint* Blueprint,
		UEdGraph* Graph,
		UK2Node_FunctionEntry* Entry,
		const FString& Name,
		const FName ExistingName,
		FString& OutCode,
		FString& OutError);

	void ReconstructLocalVariableNodes(UEdGraph* Graph, const FName VarName);

	void ApplyLocalVariableType(
		UBlueprint* Blueprint,
		UEdGraph* Graph,
		UK2Node_FunctionEntry* Entry,
		FBPVariableDescription& Variable,
		const FEdGraphPinType& NewPinType);

	FString ReplicationToString(const FBPVariableDescription& Variable);

	TSharedPtr<FJsonObject> DescribeMemberVariable(UBlueprint* Blueprint, const FBPVariableDescription& Variable, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	FBPVariableDescription* FindMemberVariable(UBlueprint* Blueprint, const FName Name);

	TArray<FString> VariableCandidates(UBlueprint* Blueprint, UEdGraph* Graph = nullptr);

	TArray<FString> CustomEventCandidates(UBlueprint* Blueprint);

	TArray<FString> CallableCandidates(UBlueprint* Blueprint);

	TArray<FString> CustomEventCandidates(UBlueprint* Blueprint);

	void ApplyMemberVariableType(UBlueprint* Blueprint, FBPVariableDescription& Variable, const FEdGraphPinType& NewPinType);

	bool GraphHasDataPins(UK2Node_EditablePinBase* Node, EEdGraphPinDirection Direction);

	bool FunctionGraphHasDataPins(UEdGraph* Graph);

	FString RepNotifyName(const FName VarName);

	bool ValidateRepNotify(UBlueprint* Blueprint, const FName VarName, FString& OutError);

	bool EnsureRepNotify(UBlueprint* Blueprint, const FName VarName, FString& OutError);

	void SetMemberReplication(UBlueprint* Blueprint, const FName VarName, const FString& Mode);

	void CollectImplementedOverrideNames(UBlueprint* Blueprint, TSet<FName>& OutNames);

	bool IsOverrideImplemented(UBlueprint* Blueprint, const UFunction* Function, const TSet<FName>& ImplementedNames);

	bool IsListableOverride(const UFunction* Function, const UClass* HiddenFrom);

	void AppendFunctionParms(const UFunction* Function, TArray<TSharedPtr<FJsonValue>>& OutParameters, TArray<TSharedPtr<FJsonValue>>& OutReturns);

	TSharedPtr<FJsonObject> DescribeOverride(UBlueprint* Blueprint, const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	UClass* OverrideParentClass(UBlueprint* Blueprint);

	const UFunction* FindOverrideCandidate(UBlueprint* Blueprint, const FName Name, bool& bOutImplemented);

	bool InterfaceFunctionConflicts(UBlueprint* Blueprint, UClass* InterfaceClass);

	bool ClassImplementsInterface(UClass* Class, UClass* InterfaceClass);

	TSharedPtr<FJsonObject> DescribeInterface(const UClass* InterfaceClass, bool bInherited, const TArray<UEdGraph*>* Graphs);

	USCS_Node* FindScsNodeInParents(UBlueprint* Blueprint, const FName Name);

	UActorComponent* FindNativeComponent(UBlueprint* Blueprint, const FName Name);

	bool IsScsDescendant(const USCS_Node* Ancestor, const USCS_Node* Node);

	bool IsCallableFunction(const UFunction* Function);

	FString CallableSpec(const UFunction* Function, bool bSelf);

	TSharedPtr<FJsonObject> DescribeCallable(UBlueprint* Blueprint, const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	bool CanEditDispatchers(const UBlueprint* Blueprint);

	FBPVariableDescription* FindDispatcher(UBlueprint* Blueprint, const FName Name);

	TArray<FString> DispatcherNames(UBlueprint* Blueprint);

	TArray<FString> TimelineNames(UBlueprint* Blueprint);

	TArray<FString> TrackNames(UTimelineTemplate* Timeline);

	TArray<FString> ComponentNames(UBlueprint* Blueprint);

	TSharedPtr<FJsonObject> DescribeDispatcher(UBlueprint* Blueprint, const FBPVariableDescription& Variable);

	void RemoveDispatcherNodes(UBlueprint* Blueprint, const FName Name);

	UClass* ComponentClassFromNode(const USCS_Node* Node);

	void CollectComponentClasses(UBlueprint* Blueprint, TMap<FName, UClass*>& OutClasses);

	FObjectProperty* FindComponentProperty(UBlueprint* Blueprint, const FName Name);

	FString LengthModeToString(ETimelineLengthMode Mode);

	bool ParseLengthMode(const FString& Text, ETimelineLengthMode& OutMode, FString& OutError);

	FString InterpToString(ERichCurveInterpMode Mode);

	bool ParseInterp(const FString& Text, ERichCurveInterpMode& OutMode, FString& OutError);

	bool ReadCurveKeys(const TSharedPtr<FJsonObject>& Params, const TArray<TSharedPtr<FJsonValue>>*& OutKeys, bool& bPresent, FString& OutError);

	bool ApplyFloatKeys(FRichCurve& Curve, const TArray<TSharedPtr<FJsonValue>>& Keys, const TCHAR* ValueField, FString& OutError);

	TArray<TSharedPtr<FJsonValue>> DescribeFloatKeys(const FRichCurve& Curve, const TCHAR* ValueField);

	int32 FindTrackType(const FString& TypeName, FTTTrackBase::ETrackType& OutType);

	FString TrackTypeToString(FTTTrackBase::ETrackType Type);

	bool LoadTrackCurve(const FString& Path, FTTTrackBase::ETrackType Type, UCurveBase*& OutCurve, FString& OutCode, FString& OutError);

	TSharedPtr<FJsonObject> DescribeTimeline(UBlueprint* Blueprint, UTimelineTemplate* Timeline);

	bool ReadCommentColor(const TSharedPtr<FJsonObject>& Params, bool& bPresent, FLinearColor& OutColor, FString& OutError);

	bool IsReadOnlyMethod(const FString& Method);

	bool IsWorldPackage(const FUnrealMCPAssetPath& Parsed);

	UBlueprint* TryResolveLevelBlueprint(const FString& Path, bool bCreate, FString& OutCode, FString& OutError);

	bool ResolveComponentAsset(const TSharedPtr<FJsonObject>& Params, UClass*& OutClass, UObject*& OutAsset, bool bRequireSpawnable, FString& OutCode, FString& OutError);

	bool AssignComponentAsset(UActorComponent* Template, UObject* Asset, FString& OutCode, FString& OutError);

	FUnrealMCPResult PinListError(const FString& Error);

	bool PreparseSignature(const TSharedPtr<FJsonObject>& Params, FString& OutError);

	bool ValidateEventFlags(const TSharedPtr<FJsonObject>& Params, FString& OutError);

extern const int32 MaxSplinePoints;

extern const ECollisionChannel CollisionChannels[];

extern const TCHAR* CollisionChannelNames[];

	FUnrealMCPResult FinishModifiedWrite(UBlueprint* Blueprint, const TSharedPtr<FJsonObject>& Params, TSharedPtr<FJsonObject> Payload);

	USCS_Node* FindLocalSceneRoot(USimpleConstructionScript* SCS);

	bool CheckComponentName(UBlueprint* Blueprint, USCS_Node* Node, const FString& NewName, FString& OutCode, FString& OutError);

	void CopyTemplate(UActorComponent* Source, UActorComponent* Dest);

	void ParentClonedNode(USimpleConstructionScript* SCS, USCS_Node* Node, USCS_Node* ParentScs, const USceneComponent* NativeParent);

	bool MakeSceneRoot(UBlueprint* Blueprint, USCS_Node* Node, FString& OutCode, FString& OutError);

	USceneComponent* ResolveParentScene(UBlueprint* Blueprint, USCS_Node* ParentScs, const UActorComponent* NativeParent);

	bool SetAttachSocket(UBlueprint* Blueprint, USCS_Node* Node, const FString& Socket, FString& OutCode, FString& OutError);

	void AppendSockets(const USceneComponent* Scene, TArray<TSharedPtr<FJsonValue>>& OutSockets);

	FProperty* FindEditableProperty(UClass* Class, const FString& FieldName, FString& OutError);

	void CollectDifferentProperties(const UObject* Current, const UObject* Archetype, TArray<FString>& OutNames);

	FName MakeComponentTemplateName(UBlueprint* Blueprint, UObject* Outer, UClass* ComponentClass);

	UEdGraph* FindConstructionScriptGraph(UBlueprint* Blueprint);

	UActorComponent* FindConstructionTemplate(UBlueprint* Blueprint, const FString& Name);

	TSharedPtr<FJsonObject> CollisionToJson(const UPrimitiveComponent* Primitive);

	TSharedPtr<FJsonObject> SplineToJson(const USplineComponent* Spline);

extern const int32 MaxCloneComponents;

	void AppendCloneNode(USCS_Node* Node, TArray<USCS_Node*>& Ordered, TSet<USCS_Node*>& Seen);

	UActorComponent* EffectiveTemplate(UBlueprint* Blueprint, USCS_Node* Node, UActorComponent* Fallback);

	void AddCloneNames(const TArray<USCS_Node*>& Created, const TSharedPtr<FJsonObject>& Payload);

	bool IsPlaceableActor(const UClass* Class);

	UChildActorComponent* AsChildActor(UObject* Target, const FString& Name, FString& OutCode, FString& OutError);

	bool ApplyTimelineSettings(UTimelineTemplate* Timeline, const TSharedPtr<FJsonObject>& Params, bool& bChanged, FString& OutError);

	FString CompileModeToString(EBlueprintCompileMode Mode);

	bool ParseCompileMode(const FString& Text, EBlueprintCompileMode& OutMode, FString& OutError);

	bool CanReparent(const UBlueprint* Blueprint);

	bool IsParentCycle(const UBlueprint* Blueprint, const UClass* NewParent);

	void RefreshAfterReparent(UBlueprint* Blueprint);

	TSharedPtr<FJsonObject> DescribeClassSettings(const UBlueprint* Blueprint);

	bool InputNameExists(const TArray<FName>& Names, const FName Name);

	bool HasInputAction(const UBlueprint* Blueprint, const FName Name);

	bool HasInputAxis(const UBlueprint* Blueprint, const FName Name);

	bool ReadInputFlags(
		const TSharedPtr<FJsonObject>& Params,
		bool& bHasConsume,
		bool& bConsume,
		bool& bHasPaused,
		bool& bPaused,
		bool& bHasOverride,
		bool& bOverride,
		FString& OutError);

	FUnrealMCPResult ResolveLoadedActor(const TSharedPtr<FJsonObject>& Params, AActor*& OutActor);

	UEdGraph* FindEventGraphByName(UBlueprint* Blueprint, const FString& Name);

	bool PrepareGraphPlacement(
		UBlueprint* Blueprint,
		const TSharedPtr<FJsonObject>& Params,
		UEdGraph*& OutGraph,
		FVector2D& OutLocation,
		FString& OutError);

	bool BindConstructClass(UK2Node_ConstructObjectFromClass* Node, UClass* Class, FString& OutError);

	struct SignaturePin
	{
		FName Name;
		FEdGraphPinType PinType;
		FString DefaultValue;
	};

	struct TraceContext
	{
		bool bDown = true;
		UEdGraphNode* StartNode = nullptr;
		UEdGraphPin* StartPin = nullptr;
		int32 MaxNodes = 200;
		int32 MaxDepth = 50;
		double Deadline = 0.0;
		int32 ScannedNodes = 0;
		FString StoppedReason;
		TArray<TSharedPtr<FJsonValue>> Steps;
		TArray<TSharedPtr<FJsonValue>> StopReasons;
		TSet<FString> StopKeys;
		bool bTruncated = false;
	};

	struct TimelineTrackRef
	{
		FTTTrackBase::ETrackType Type = FTTTrackBase::TT_Event;
		int32 Index = INDEX_NONE;
		FTTTrackBase* Track = nullptr;
		int32 DisplayIndex = INDEX_NONE;
	};

	struct ComponentSource
	{
		UActorComponent* Template = nullptr;
		UActorComponent* Archetype = nullptr;
		USCS_Node* LocalNode = nullptr;
		USCS_Node* InheritedNode = nullptr;
		bool bNative = false;
		bool bConstruction = false;
		bool bHasScsOverride = false;
		FString Code;
		FString Error;
	};

	struct SplineEdit
	{
		FVector Location = FVector::ZeroVector;
		FVector Arrive = FVector::ZeroVector;
		FVector Leave = FVector::ZeroVector;
		ESplinePointType::Type Type = ESplinePointType::Curve;
	};

	struct CloneSpec
	{
		UActorComponent* Template = nullptr;
		USCS_Node* SourceNode = nullptr;
		FName Socket = NAME_None;
		int32 ParentIndex = INDEX_NONE;
	};

	bool ParseSignaturePins(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bReturnPins, TArray<SignaturePin>& OutPins, bool& bPresent, FString& OutError);

	bool ApplySignaturePins(UK2Node_EditablePinBase* Node, const TArray<SignaturePin>& Pins, EEdGraphPinDirection Direction, FString& OutError);

	void AddStopReason(TraceContext& Context, const FString& Reason, UEdGraphNode* Node, int32 Count = 0);

	void TraceVisit(TraceContext& Context, UEdGraphNode* Node, const TSharedPtr<FJsonObject>& Via, int32 Depth, TMap<FGuid, int32> PathCounts);

	bool FindTimelineTrack(UTimelineTemplate* Timeline, const FName Name, TimelineTrackRef& OutTrack);

	UCurveBase* GetTrackCurve(UTimelineTemplate* Timeline, const TimelineTrackRef& TrackRef);

	void AssignTrackCurve(UTimelineTemplate* Timeline, TimelineTrackRef& TrackRef, UCurveBase* Curve, bool bExternal);

	bool CopyTrackToInternalCurve(UClass* OwnerClass, UTimelineTemplate* Timeline, TimelineTrackRef& TrackRef, FString& OutError);

	TSharedPtr<FJsonObject> DescribeTimelineTrack(const TimelineTrackRef& TrackRef, UTimelineTemplate* Timeline);

	bool ApplyTrackKeys(UTimelineTemplate* Timeline, const TimelineTrackRef& TrackRef, const TArray<TSharedPtr<FJsonValue>>& Keys, FString& OutError);

	bool ResolveComponentSource(UBlueprint* Blueprint, const FString& Name, ComponentSource& Out);

	bool CollectCloneSpecs(UBlueprint* Blueprint, const ComponentSource& Source, TArray<CloneSpec>& OutSpecs, FString& OutCode, FString& OutError);

	bool CreateCloneNodes(
		USimpleConstructionScript* SCS,
		const TArray<CloneSpec>& Specs,
		const FString& RootName,
		USCS_Node* RootParent,
		const USceneComponent* NativeParent,
		bool bResetRootScale,
		bool bClearRootSocket,
		TArray<USCS_Node*>& OutCreated,
		FString& OutCode,
		FString& OutError);

	bool ReadSplineEdits(const TSharedPtr<FJsonObject>& Params, TArray<SplineEdit>& OutEdits, FString& OutCode, FString& OutError);
}
