#include "Handlers/Blueprints/UnrealMCPBlueprintHandler.h"
#include "Handlers/Blueprints/UnrealMCPBlueprintHandlerShared.h"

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
bool IsParentCycle(const UBlueprint* Blueprint, const UClass* NewParent){
		for (const UClass* Class = NewParent; Class; Class = Class->GetSuperClass())
		{
			if (Class == Blueprint->GeneratedClass || Class == Blueprint->SkeletonGeneratedClass || Class->ClassGeneratedBy == Blueprint)
			{
				return true;
			}
		}
		return false;
	}

void RefreshAfterReparent(UBlueprint* Blueprint){
		if (!Blueprint)
		{
			return;
		}
		FBlueprintEditorUtils::PurgeNullGraphs(Blueprint);
		FKismetEditorUtilities::UpgradeCosmeticallyStaleBlueprint(Blueprint);
		if (FBlueprintEditorUtils::SupportsConstructionScript(Blueprint))
		{
			if (!Blueprint->SimpleConstructionScript && Blueprint->GeneratedClass)
			{
				Blueprint->SimpleConstructionScript = NewObject<USimpleConstructionScript>(Blueprint->GeneratedClass);
				Blueprint->SimpleConstructionScript->SetFlags(RF_Transactional);
			}
			if (UEdGraph* ExistingScript = FBlueprintEditorUtils::FindUserConstructionScript(Blueprint))
			{
				ExistingScript->bAllowDeletion = false;
			}
			else if (UEdGraph* ConstructionScript = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, UEdGraphSchema_K2::FN_UserConstructionScript, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass()))
			{
				FBlueprintEditorUtils::AddFunctionGraph(Blueprint, ConstructionScript, false, AActor::StaticClass());
				ConstructionScript->bAllowDeletion = false;
			}
			if (Blueprint->SimpleConstructionScript)
			{
				Blueprint->SimpleConstructionScript->ValidateSceneRootNodes();
			}
		}
		else
		{
			if (Blueprint->SimpleConstructionScript)
			{
				for (USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
				{
					if (Node)
					{
						FBlueprintEditorUtils::RemoveVariableNodes(Blueprint, Node->GetVariableName());
					}
				}
				Blueprint->SimpleConstructionScript = nullptr;
			}
			if (UEdGraph* ExistingScript = FBlueprintEditorUtils::FindUserConstructionScript(Blueprint))
			{
				ExistingScript->bAllowDeletion = true;
			}
		}
		FBlueprintEditorUtils::ConformCallsToParentFunctions(Blueprint);
		FBlueprintEditorUtils::ConformImplementedEvents(Blueprint);
		FBlueprintEditorUtils::ConformImplementedInterfaces(Blueprint);
		FBlueprintEditorUtils::RefreshAllNodes(Blueprint);
	}

TSharedPtr<FJsonObject> DescribeClassSettings(const UBlueprint* Blueprint){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("parent_class"), Blueprint && Blueprint->ParentClass ? Blueprint->ParentClass->GetPathName() : FString());
		Json->SetStringField(TEXT("description"), Blueprint ? Blueprint->BlueprintDescription : FString());
		Json->SetStringField(TEXT("category"), Blueprint ? Blueprint->BlueprintCategory : FString());
		Json->SetStringField(TEXT("display_name"), Blueprint ? Blueprint->BlueprintDisplayName : FString());
		Json->SetStringField(TEXT("namespace"), Blueprint ? Blueprint->BlueprintNamespace : FString());
		TArray<TSharedPtr<FJsonValue>> HideCategories;
		if (Blueprint)
		{
			for (const FString& CategoryName : Blueprint->HideCategories)
			{
				HideCategories.Add(MakeShareable(new FJsonValueString(CategoryName)));
			}
		}
		Json->SetArrayField(TEXT("hide_categories"), HideCategories);
		Json->SetBoolField(TEXT("abstract"), Blueprint && Blueprint->bGenerateAbstractClass);
		Json->SetBoolField(TEXT("deprecated"), Blueprint && Blueprint->bDeprecate);
		Json->SetBoolField(TEXT("const_class"), Blueprint && Blueprint->bGenerateConstClass);
		Json->SetStringField(TEXT("compile_mode"), CompileModeToString(Blueprint ? Blueprint->CompileMode : EBlueprintCompileMode::Default));
		return Json;
	}

bool InputNameExists(const TArray<FName>& Names, const FName Name){
		return Names.Contains(Name);
	}

bool HasInputAction(const UBlueprint* Blueprint, const FName Name){
		TArray<UK2Node_InputAction*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_InputAction>(Blueprint, Nodes);
		for (const UK2Node_InputAction* Node : Nodes)
		{
			if (Node && Node->InputActionName == Name)
			{
				return true;
			}
		}
		return false;
	}

bool HasInputAxis(const UBlueprint* Blueprint, const FName Name){
		TArray<UK2Node_InputAxisEvent*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_InputAxisEvent>(Blueprint, Nodes);
		for (const UK2Node_InputAxisEvent* Node : Nodes)
		{
			if (Node && Node->InputAxisName == Name)
			{
				return true;
			}
		}
		return false;
	}

bool ReadInputFlags(
		const TSharedPtr<FJsonObject>& Params,
		bool& bHasConsume,
		bool& bConsume,
		bool& bHasPaused,
		bool& bPaused,
		bool& bHasOverride,
		bool& bOverride,
		FString& OutError){
		return FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("consume_input"), bHasConsume, bConsume, OutError)
			&& FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("execute_when_paused"), bHasPaused, bPaused, OutError)
			&& FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("override_parent_binding"), bHasOverride, bOverride, OutError);
	}

FUnrealMCPResult ResolveLoadedActor(const TSharedPtr<FJsonObject>& Params, AActor*& OutActor){
		FString Error;
		UWorld* World = FUnrealMCPUtils::GetEditorWorld(Error);
		if (!World)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), Error);
		}
		FString Code;
		OutActor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
			Code,
			Error);
		if (!OutActor)
		{
			return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("ActorNotFound") : Code, Error);
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

UEdGraph* FindEventGraphByName(UBlueprint* Blueprint, const FString& Name){
		if (!Blueprint)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			if (Graph && Graph->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				return Graph;
			}
		}
		return nullptr;
	}

bool PrepareGraphPlacement(
		UBlueprint* Blueprint,
		const TSharedPtr<FJsonObject>& Params,
		UEdGraph*& OutGraph,
		FVector2D& OutLocation,
		FString& OutError){
		OutGraph = FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), OutError);
		if (!OutGraph)
		{
			return false;
		}
		if (!IsK2Schema(OutGraph))
		{
			OutError = TEXT("Graph is not a K2 graph");
			return false;
		}
		bool bHasX = false;
		bool bHasY = false;
		double X = 0.0;
		double Y = 0.0;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, OutError)
			|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, OutError))
		{
			return false;
		}
		OutLocation = OutGraph->GetGoodPlaceForNewNode();
		if (bHasX || bHasY)
		{
			OutLocation = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
		}
		return true;
	}

bool BindConstructClass(UK2Node_ConstructObjectFromClass* Node, UClass* Class, FString& OutError){
		if (!Node)
		{
			OutError = TEXT("Failed to create node");
			return false;
		}
		UEdGraphPin* ClassPin = Node->GetClassPin();
		const UEdGraphSchema* Schema = Node->GetSchema();
		if (!ClassPin || !Schema)
		{
			OutError = TEXT("Node has no class pin");
			return false;
		}
		Schema->TrySetDefaultObject(*ClassPin, Class);
		Node->ReconstructNode();
		return true;
	}
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	bCreateMissingLevelBlueprint = !_BlueprintHandler::IsReadOnlyMethod(Method);
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("compile")) return HandleCompile(Params);
		if (Method == TEXT("list_variables")) return HandleListVariables(Params);
	if (Method == TEXT("add_variable")) return HandleAddVariable(Params);
	if (Method == TEXT("remove_variable")) return HandleRemoveVariable(Params);
	if (Method == TEXT("set_variable_default")) return HandleSetVariableDefault(Params);
	if (Method == TEXT("set_variable")) return HandleSetVariable(Params);
	if (Method == TEXT("list_local_variables")) return HandleListLocalVariables(Params);
	if (Method == TEXT("add_local_variable")) return HandleAddLocalVariable(Params);
	if (Method == TEXT("set_local_variable")) return HandleSetLocalVariable(Params);
	if (Method == TEXT("remove_local_variable")) return HandleRemoveLocalVariable(Params);
	if (Method == TEXT("list_components")) return HandleListComponents(Params);
	if (Method == TEXT("add_component")) return HandleAddComponent(Params);
	if (Method == TEXT("remove_component")) return HandleRemoveComponent(Params);
	if (Method == TEXT("set_component")) return HandleSetComponent(Params);
	if (Method == TEXT("list_component_sockets")) return HandleListComponentSockets(Params);
	if (Method == TEXT("duplicate_component")) return HandleDuplicateComponent(Params);
	if (Method == TEXT("copy_component")) return HandleCopyComponent(Params);
	if (Method == TEXT("add_construction_component")) return HandleAddConstructionComponent(Params);
	if (Method == TEXT("list_component_overrides")) return HandleListComponentOverrides(Params);
	if (Method == TEXT("reset_component_override")) return HandleResetComponentOverride(Params);
	if (Method == TEXT("get_child_actor")) return HandleGetChildActor(Params);
	if (Method == TEXT("set_child_actor")) return HandleSetChildActor(Params);
	if (Method == TEXT("get_collision")) return HandleGetCollision(Params);
	if (Method == TEXT("set_collision")) return HandleSetCollision(Params);
	if (Method == TEXT("get_spline")) return HandleGetSpline(Params);
	if (Method == TEXT("set_spline")) return HandleSetSpline(Params);
	if (Method == TEXT("get_property")) return HandleGetProperty(Params);
	if (Method == TEXT("set_property")) return HandleSetProperty(Params);
	if (Method == TEXT("list_functions")) return HandleListFunctions(Params);
	if (Method == TEXT("open_function")) return HandleOpenFunction(Params);
	if (Method == TEXT("list_graphs")) return HandleListGraphs(Params);
	if (Method == TEXT("list_nodes")) return HandleListNodes(Params);
	if (Method == TEXT("add_function")) return HandleAddFunction(Params);
	if (Method == TEXT("remove_function")) return HandleRemoveFunction(Params);
	if (Method == TEXT("set_function")) return HandleSetFunction(Params);
	if (Method == TEXT("add_event")) return HandleAddEvent(Params);
	if (Method == TEXT("remove_event")) return HandleRemoveEvent(Params);
	if (Method == TEXT("set_event")) return HandleSetEvent(Params);
	if (Method == TEXT("add_macro")) return HandleAddMacro(Params);
	if (Method == TEXT("remove_macro")) return HandleRemoveMacro(Params);
	if (Method == TEXT("set_macro")) return HandleSetMacro(Params);
	if (Method == TEXT("add_node")) return HandleAddNode(Params);
	if (Method == TEXT("remove_node")) return HandleRemoveNode(Params);
	if (Method == TEXT("connect_pins")) return HandleConnectPins(Params);
	if (Method == TEXT("break_pin_links")) return HandleBreakPinLinks(Params);
	if (Method == TEXT("set_pin_default")) return HandleSetPinDefault(Params);
	if (Method == TEXT("move_node")) return HandleMoveNode(Params);
	if (Method == TEXT("list_overrides")) return HandleListOverrides(Params);
	if (Method == TEXT("add_override")) return HandleAddOverride(Params);
	if (Method == TEXT("list_interfaces")) return HandleListInterfaces(Params);
	if (Method == TEXT("add_interface")) return HandleAddInterface(Params);
	if (Method == TEXT("remove_interface")) return HandleRemoveInterface(Params);
	if (Method == TEXT("list_callables")) return HandleListCallables(Params);
	if (Method == TEXT("list_component_events")) return HandleListComponentEvents(Params);
	if (Method == TEXT("list_dispatchers")) return HandleListDispatchers(Params);
	if (Method == TEXT("add_dispatcher")) return HandleAddDispatcher(Params);
	if (Method == TEXT("remove_dispatcher")) return HandleRemoveDispatcher(Params);
	if (Method == TEXT("set_dispatcher")) return HandleSetDispatcher(Params);
	if (Method == TEXT("list_timelines")) return HandleListTimelines(Params);
	if (Method == TEXT("add_timeline")) return HandleAddTimeline(Params);
	if (Method == TEXT("remove_timeline")) return HandleRemoveTimeline(Params);
	if (Method == TEXT("set_timeline")) return HandleSetTimeline(Params);
	if (Method == TEXT("add_timeline_track")) return HandleAddTimelineTrack(Params);
	if (Method == TEXT("remove_timeline_track")) return HandleRemoveTimelineTrack(Params);
	if (Method == TEXT("set_timeline_track")) return HandleSetTimelineTrack(Params);
	if (Method == TEXT("add_component_event")) return HandleAddComponentEvent(Params);
	if (Method == TEXT("add_comment")) return HandleAddComment(Params);
	if (Method == TEXT("set_comment")) return HandleSetComment(Params);
	if (Method == TEXT("add_pin")) return HandleAddPin(Params);
	if (Method == TEXT("remove_pin")) return HandleRemovePin(Params);
	if (Method == TEXT("split_pin")) return HandleSplitPin(Params);
	if (Method == TEXT("recombine_pin")) return HandleRecombinePin(Params);
	if (Method == TEXT("get_class_settings")) return HandleGetClassSettings(Params);
	if (Method == TEXT("set_class_settings")) return HandleSetClassSettings(Params);
	if (Method == TEXT("list_input_actions")) return HandleListInputActions(Params);
	if (Method == TEXT("list_input_axes")) return HandleListInputAxes(Params);
	if (Method == TEXT("add_input_action")) return HandleAddInputAction(Params);
	if (Method == TEXT("add_input_axis")) return HandleAddInputAxis(Params);
	if (Method == TEXT("list_input_keys")) return HandleListInputKeys(Params);
	if (Method == TEXT("add_input_key")) return HandleAddInputKey(Params);
	if (Method == TEXT("add_input_touch")) return HandleAddInputTouch(Params);
	if (Method == TEXT("add_spawn_actor")) return HandleAddSpawnActor(Params);
	if (Method == TEXT("add_create_widget")) return HandleAddCreateWidget(Params);
	if (Method == TEXT("add_get_subsystem")) return HandleAddGetSubsystem(Params);
	if (Method == TEXT("find_nodes")) return HandleFindNodes(Params);
	if (Method == TEXT("get_node")) return HandleGetNode(Params);
	if (Method == TEXT("list_links")) return HandleListLinks(Params);
	if (Method == TEXT("trace_flow")) return HandleTraceFlow(Params);
	if (Method == TEXT("find_node_references")) return HandleFindNodeReferences(Params);
	if (Method == TEXT("list_actor_events")) return HandleListActorEvents(Params);
	if (Method == TEXT("add_actor_event")) return HandleAddActorEvent(Params);
	if (Method == TEXT("set_node_comment")) return HandleSetNodeComment(Params);
	if (Method == TEXT("add_knot")) return HandleAddKnot(Params);
	if (Method == TEXT("copy_nodes")) return HandleCopyNodes(Params);
	if (Method == TEXT("add_event_graph")) return HandleAddEventGraph(Params);
	if (Method == TEXT("rename_event_graph")) return HandleRenameEventGraph(Params);
	if (Method == TEXT("remove_event_graph")) return HandleRemoveEventGraph(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UBlueprint* FUnrealMCPBlueprintHandler::LoadBlueprint(const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	BlueprintLoadCode = TEXT("AssetNotFound");
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString LevelCode;
	FString LevelError;
	if (UBlueprint* LevelBlueprint = _BlueprintHandler::TryResolveLevelBlueprint(Path, bCreateMissingLevelBlueprint, LevelCode, LevelError))
	{
		return LevelBlueprint;
	}
	if (!LevelCode.IsEmpty())
	{
		BlueprintLoadCode = LevelCode;
		OutError = LevelError;
		return nullptr;
	}

	UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
	if (!Asset)
	{
		return nullptr;
	}
	UBlueprint* Blueprint = FUnrealMCPUtils::ResolveBlueprintObject(Asset);
	if (!Blueprint)
	{
		OutError = FString::Printf(TEXT("Asset is not a Blueprint: %s"), *Path);
		return nullptr;
	}
	return Blueprint;
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::LoadFailed(const FString& Error) const
{
	return FUnrealMCPResult::Error(BlueprintLoadCode.IsEmpty() ? FString(TEXT("AssetNotFound")) : BlueprintLoadCode, Error);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::FinishBlueprintWrite(UBlueprint* Blueprint, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& ExtraResult, bool bNewAsset) const
{
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

	TSharedPtr<FJsonObject> Payload = ExtraResult.IsValid() ? ExtraResult : MakeShared<FJsonObject>();
	const bool bCompile = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
	if (bCompile)
	{
		Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(Blueprint));
	}

	FString Error;
	FString SaveCode = TEXT("SaveFailed");
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	const bool bSaved = bNewAsset
		? FUnrealMCPUtils::SaveNewAsset(Blueprint, bSave, Error)
		: FUnrealMCPUtils::CheckoutAndSave(Blueprint, bSave, Error, &SaveCode);
	if (!bSaved)
	{
		return FUnrealMCPResult::Error(SaveCode, Error);
	}
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

UObject* FUnrealMCPBlueprintHandler::ResolvePropertyTarget(UBlueprint* Blueprint, const FString& TargetName, bool bCreateOverride, bool& bOutInherited, FString& OutError, bool* bOutNative, FString* OutCode, bool* bOutConstruction) const
{
	bOutInherited = false;
	if (bOutNative)
	{
		*bOutNative = false;
	}
	if (bOutConstruction)
	{
		*bOutConstruction = false;
	}
	if (TargetName.IsEmpty() || TargetName.Equals(TEXT("Default"), ESearchCase::IgnoreCase) || TargetName.Equals(TEXT("CDO"), ESearchCase::IgnoreCase))
	{
		UClass* GeneratedClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
		if (!GeneratedClass)
		{
			OutError = TEXT("Blueprint has no generated class; compile it first");
			return nullptr;
		}
		return GeneratedClass->GetDefaultObject();
	}

	if (Blueprint->SimpleConstructionScript)
	{
		if (USCS_Node* Node = Blueprint->SimpleConstructionScript->FindSCSNode(*TargetName))
		{
			return Node->ComponentTemplate;
		}
	}

	for (UActorComponent* Template : Blueprint->ComponentTemplates)
	{
		if (Template && Template->GetName().Equals(TargetName, ESearchCase::IgnoreCase))
		{
			if (bOutConstruction)
			{
				*bOutConstruction = true;
			}
			return Template;
		}
	}

	UBlueprint* ParentBP = UBlueprint::GetBlueprintFromClass(Blueprint->ParentClass);
	while (ParentBP)
	{
		if (ParentBP->SimpleConstructionScript)
		{
			if (USCS_Node* Node = ParentBP->SimpleConstructionScript->FindSCSNode(*TargetName))
			{
				bOutInherited = true;
				if (UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(bCreateOverride))
				{
					const FComponentKey Key(Node);
					UActorComponent* Overridden = Handler->GetOverridenComponentTemplate(Key);
					if (!Overridden && bCreateOverride)
					{
						Overridden = Handler->CreateOverridenComponentTemplate(Key);
					}
					if (Overridden)
					{
						return Overridden;
					}
				}
				return Node->ComponentTemplate;
			}
		}
		ParentBP = UBlueprint::GetBlueprintFromClass(ParentBP->ParentClass);
	}

	bool bNativeNotEditable = false;
	if (UActorComponent* NativeComponent = _BlueprintHandler::FindBlueprintNativeComponent(Blueprint, *TargetName, bNativeNotEditable))
	{
		bOutInherited = true;
		if (bOutNative)
		{
			*bOutNative = true;
		}
		return NativeComponent;
	}
	if (bNativeNotEditable)
	{
		if (OutCode)
		{
			*OutCode = TEXT("ComponentNotEditable");
		}
		OutError = FString::Printf(TEXT("Native component '%s' is not editable"), *TargetName);
		return nullptr;
	}

	OutError = FString::Printf(TEXT("Component or CDO target '%s' not found"), *TargetName);
	return nullptr;
}

void FUnrealMCPBlueprintHandler::CollectScsNodes(UBlueprint* Blueprint, bool bInherited, TArray<TSharedPtr<FJsonValue>>& OutComponents) const
{
	if (!Blueprint || !Blueprint->SimpleConstructionScript)
	{
		return;
	}

	USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
	for (USCS_Node* Node : SCS->GetAllNodes())
	{
		USCS_Node* Parent = SCS->FindParentNode(Node);
		OutComponents.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::ComponentNodeToJson(Node, Parent, bInherited))));
	}
}
