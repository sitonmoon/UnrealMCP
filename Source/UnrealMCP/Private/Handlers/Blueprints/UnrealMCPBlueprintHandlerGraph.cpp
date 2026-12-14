// Methods split out of UnrealMCPBlueprintHandler.cpp as an independent translation unit.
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
#include "Handlers/Blueprints/UnrealMCPBlueprintHandlerShared.h"

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListFunctions(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TArray<TSharedPtr<FJsonValue>> Functions;
	for (UEdGraph* Graph : Blueprint->FunctionGraphs)
	{
		if (Graph)
		{
			Functions.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("function")))));
		}
	}
	for (UEdGraph* Graph : Blueprint->MacroGraphs)
	{
		if (Graph)
		{
			Functions.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("macro")))));
		}
	}

	for (UEdGraph* Graph : Blueprint->UbergraphPages)
	{
		if (!Graph)
		{
			continue;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(Node))
			{
				Functions.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeCustomEvent(CustomEvent, Graph))));
			}
			else if (UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
			{
				TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
				Json->SetStringField(TEXT("name"), Event->GetFunctionName().ToString());
				Json->SetStringField(TEXT("kind"), TEXT("event"));
				Json->SetStringField(TEXT("graph"), Graph->GetName());
				Json->SetStringField(TEXT("guid"), Event->NodeGuid.ToString());
				Json->SetBoolField(TEXT("editable"), false);
				Functions.Add(MakeShareable(new FJsonValueObject(Json)));
			}
		}
	}

	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Functions, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("functions"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleOpenFunction(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = FUnrealMCPUtils::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	const FString FunctionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function")).TrimStartAndEnd();
	if (FunctionName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("function is required"));
	}

	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const UObject* FocusTarget = nullptr;
	FString Kind;
	FString GraphName;
	if (UEdGraph* FunctionGraph = _BlueprintHandler::FindNamedGraph(Blueprint->FunctionGraphs, FunctionName))
	{
		FocusTarget = FunctionGraph;
		Kind = TEXT("function");
		GraphName = FunctionGraph->GetName();
	}
	else if (UEdGraph* MacroGraph = _BlueprintHandler::FindNamedGraph(Blueprint->MacroGraphs, FunctionName))
	{
		FocusTarget = MacroGraph;
		Kind = TEXT("macro");
		GraphName = MacroGraph->GetName();
	}
	else
	{
		UEdGraph* EventGraph = nullptr;
		if (UK2Node_CustomEvent* CustomEvent = _BlueprintHandler::FindCustomEvent(Blueprint, FunctionName, EventGraph))
		{
			FocusTarget = CustomEvent;
			Kind = TEXT("event");
			GraphName = EventGraph ? EventGraph->GetName() : FString();
		}
		else
		{
			for (UEdGraph* UberGraph : Blueprint->UbergraphPages)
			{
				if (!UberGraph)
				{
					continue;
				}
				for (UEdGraphNode* Node : UberGraph->Nodes)
				{
					UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
					if (!Event || Cast<UK2Node_CustomEvent>(Event))
					{
						continue;
					}
					if (Event->GetFunctionName().ToString() == FunctionName)
					{
						FocusTarget = Event;
						Kind = TEXT("event");
						GraphName = UberGraph->GetName();
						break;
					}
				}
				if (FocusTarget)
				{
					break;
				}
			}
		}
	}

	if (!FocusTarget)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Function '%s' not found"), *FunctionName),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				FunctionName,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::CallableCandidates(Blueprint)));
	}

	FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(FocusTarget);
	if (!FKismetEditorUtilities::GetIBlueprintEditorForObject(FocusTarget, false).IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("OpenFailed"), FString::Printf(TEXT("Failed to open Blueprint editor for '%s'"), *FunctionName));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), FUnrealMCPUtils::GetStringParam(Params, TEXT("path")));
	Payload->SetStringField(TEXT("function"), FunctionName);
	Payload->SetStringField(TEXT("kind"), Kind);
	Payload->SetStringField(TEXT("graph"), GraphName);
	Payload->SetBoolField(TEXT("opened"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListGraphs(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TArray<TSharedPtr<FJsonValue>> Graphs;
	auto AddGraphs = [&Graphs](const TArray<UEdGraph*>& Source, const FString& TypeName)
	{
		for (UEdGraph* Graph : Source)
		{
			if (!Graph)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("name"), Graph->GetName());
			Json->SetStringField(TEXT("type"), TypeName);
			Json->SetNumberField(TEXT("node_count"), Graph->Nodes.Num());
			Graphs.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	};

	AddGraphs(Blueprint->UbergraphPages, TEXT("event_graph"));
	AddGraphs(Blueprint->FunctionGraphs, TEXT("function"));
	AddGraphs(Blueprint->MacroGraphs, TEXT("macro"));

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("graphs"), Graphs);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("graphs"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListNodes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString GraphName = FUnrealMCPUtils::GetStringParam(Params, TEXT("graph"));
	FString GraphError;
	UEdGraph* TargetGraph = _BlueprintHandler::FindGraphByName(Blueprint, GraphName, GraphError);
	if (!TargetGraph)
	{
		return _BlueprintHandler::GraphNotFoundError(Blueprint, GraphName, GraphError);
	}

	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = Started + MaxSeconds;
	int32 MaxNodes = 5000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 5000, 1, 100000, MaxNodes, ParamReadError1))
	{
		return ParamReadError1;
	}

	TArray<UEdGraphNode*> ValidNodes;
	int32 Scanned = 0;
	FString Stopped;
	for (UEdGraphNode* Node : TargetGraph->Nodes)
	{
		if ((Scanned & 0x3F) == 0 && Scanned > 0 && FPlatformTime::Seconds() > Deadline)
		{
			Stopped = TEXT("time");
			break;
		}
		++Scanned;
		if (!Node)
		{
			continue;
		}
		if (ValidNodes.Num() >= MaxNodes)
		{
			Stopped = TEXT("nodes");
			break;
		}
		ValidNodes.Add(Node);
	}

	int32 Offset = 0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("offset"), 0, 0, ValidNodes.Num(), Offset, ParamReadError2))
	{
		return ParamReadError2;
	}
	int32 Limit = 0;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 0, 0, 2000, Limit, ParamReadError3))
	{
		return ParamReadError3;
	}
	const int32 Count = Limit > 0 ? FMath::Min(Limit, ValidNodes.Num() - Offset) : ValidNodes.Num() - Offset;
	const bool bPageTruncated = Offset + Count < ValidNodes.Num();
	const bool bScanTruncated = !Stopped.IsEmpty();

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (Params.IsValid() && Params->HasField(TEXT("node_fields")))
	{
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("node_fields"), _BlueprintHandler::NodeFieldNames(), Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
	}
	else
	{
		Fields.bAll = false;
		Fields.Fields.Add(TEXT("guid"));
		Fields.Fields.Add(TEXT("class"));
		Fields.Fields.Add(TEXT("title"));
	}

	TArray<TSharedPtr<FJsonValue>> Nodes;
	Nodes.Reserve(Count);
	for (int32 Index = Offset; Index < Offset + Count; ++Index)
	{
		Nodes.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeNode(ValidNodes[Index], false, &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("graph"), TargetGraph->GetName());
	Payload->SetNumberField(TEXT("total"), ValidNodes.Num());
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Nodes.Num());
	Payload->SetBoolField(TEXT("truncated"), bPageTruncated || bScanTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetNumberField(TEXT("scanned_nodes"), Scanned);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetArrayField(TEXT("nodes"), Nodes);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddFunction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_BlueprintHandler::PreparseSignature(Params, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->Modify();
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, *Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("AddFunctionFailed"), TEXT("Failed to create function graph"));
	}
	FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, true, static_cast<UClass*>(nullptr));

	UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(_BlueprintHandler::FindGraphEntry(Graph));
	if (!Entry || !_BlueprintHandler::ApplyEntryFlags(Entry, Params, Error) || !_BlueprintHandler::ApplyFunctionSignature(Graph, Params, false, Error))
	{
		FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
		return _BlueprintHandler::PinListError(Error.IsEmpty() ? TEXT("Failed to create function entry") : Error);
	}
	_BlueprintHandler::ApplyGraphMeta(Graph, Params);
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("function")));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveFunction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindNamedGraph(Blueprint->FunctionGraphs, Name);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Function '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::GraphCandidates(Blueprint->FunctionGraphs)));
	}
	if (_BlueprintHandler::IsConstructionScript(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("UserConstructionScript cannot be removed"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetFunction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindNamedGraph(Blueprint->FunctionGraphs, Name);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Function '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::GraphCandidates(Blueprint->FunctionGraphs)));
	}
	if (_BlueprintHandler::IsConstructionScript(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("UserConstructionScript cannot be modified"));
	}
	UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(_BlueprintHandler::FindGraphEntry(Graph));
	if (!Entry || !Entry->IsEditable())
	{
		return FUnrealMCPResult::Error(TEXT("FunctionNotEditable"), FString::Printf(TEXT("Function '%s' cannot be edited"), *Name));
	}
	if (!_BlueprintHandler::PreparseSignature(Params, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}

	FString NewName;
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	if (bHasNewName)
	{
		Params->TryGetStringField(TEXT("new_name"), NewName);
		NewName = NewName.TrimStartAndEnd();
		if (NewName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
		}
		if (NewName != Graph->GetName())
		{
			FString Code;
			if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bHasNewName && NewName != Graph->GetName())
	{
		FBlueprintEditorUtils::RenameGraph(Graph, NewName);
	}
	if (!_BlueprintHandler::ApplyEntryFlags(Entry, Params, Error) || !_BlueprintHandler::ApplyFunctionSignature(Graph, Params, false, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	_BlueprintHandler::ApplyGraphMeta(Graph, Params);
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("function")));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<_BlueprintHandler::SignaturePin> Parameters;
	bool bHasParameters = false;
	if (!_BlueprintHandler::ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Event graph is not a K2 graph"));
	}
	if (!_BlueprintHandler::ValidateEventFlags(Params, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	double X = 0.0;
	double Y = 0.0;
	Params->TryGetNumberField(TEXT("x"), X);
	Params->TryGetNumberField(TEXT("y"), Y);

	Graph->Modify();
	UK2Node_CustomEvent* Event = NewObject<UK2Node_CustomEvent>(Graph);
	Event->CustomFunctionName = *Name;
	Event->bIsEditable = true;
	Event->FunctionFlags = FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public;
	Event->NodePosX = FMath::RoundToInt(X);
	Event->NodePosY = FMath::RoundToInt(Y);
	Event->SetFlags(RF_Transactional);
	Graph->AddNode(Event, true, false);
	Event->CreateNewGuid();
	Event->PostPlacedNewNode();
	Event->CustomFunctionName = *Name;
	Event->AllocateDefaultPins();
	if (!_BlueprintHandler::ApplyEventFlags(Event, Params, Error) || (bHasParameters && !_BlueprintHandler::ApplySignaturePins(Event, Parameters, EGPD_Output, Error)))
	{
		FBlueprintEditorUtils::RemoveNode(Blueprint, Event, true);
		return _BlueprintHandler::PinListError(Error.IsEmpty() ? TEXT("Failed to configure custom event") : Error);
	}
	if (!bHasParameters)
	{
		Event->ReconstructNode();
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeCustomEvent(Event, Graph));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveEvent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = nullptr;
	UK2Node_CustomEvent* Event = _BlueprintHandler::FindCustomEvent(Blueprint, Name, Graph);
	if (!Event)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Custom event '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::CustomEventCandidates(Blueprint)));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RemoveNode(Blueprint, Event, true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetEvent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = nullptr;
	UK2Node_CustomEvent* Event = _BlueprintHandler::FindCustomEvent(Blueprint, Name, Graph);
	if (!Event)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Custom event '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::CustomEventCandidates(Blueprint)));
	}
	if (Event->IsOverride())
	{
		return FUnrealMCPResult::Error(TEXT("FunctionNotEditable"), FString::Printf(TEXT("Custom event '%s' is an override"), *Name));
	}
	TArray<_BlueprintHandler::SignaturePin> Parameters;
	bool bHasParameters = false;
	if (!_BlueprintHandler::ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	FString NewName;
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	if (bHasNewName)
	{
		Params->TryGetStringField(TEXT("new_name"), NewName);
		NewName = NewName.TrimStartAndEnd();
		if (NewName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
		}
		if (NewName != Event->CustomFunctionName.ToString())
		{
			FString Code;
			if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bHasNewName && NewName != Event->CustomFunctionName.ToString())
	{
		Event->OnRenameNode(NewName);
	}
	if (!_BlueprintHandler::ApplyEventFlags(Event, Params, Error) || (bHasParameters && !_BlueprintHandler::ApplySignaturePins(Event, Parameters, EGPD_Output, Error)))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	if (!bHasParameters)
	{
		Event->ReconstructNode();
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeCustomEvent(Event, Graph));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddMacro(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_BlueprintHandler::PreparseSignature(Params, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->Modify();
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, *Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("AddFunctionFailed"), TEXT("Failed to create macro graph"));
	}
	FBlueprintEditorUtils::AddMacroGraph(Blueprint, Graph, true, nullptr);
	if (!_BlueprintHandler::FindGraphEntry(Graph) || !_BlueprintHandler::ApplyFunctionSignature(Graph, Params, true, Error))
	{
		FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
		return _BlueprintHandler::PinListError(Error.IsEmpty() ? TEXT("Failed to create macro entry") : Error);
	}
	_BlueprintHandler::ApplyGraphMeta(Graph, Params);
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("macro")));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveMacro(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindNamedGraph(Blueprint->MacroGraphs, Name);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Macro '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::GraphCandidates(Blueprint->MacroGraphs)));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetMacro(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindNamedGraph(Blueprint->MacroGraphs, Name);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(
			TEXT("FunctionNotFound"),
			FString::Printf(TEXT("Macro '%s' not found"), *Name),
			FUnrealMCPUtils::FunctionNotFoundDetails(
				Name,
				Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetName() : FString(),
				_BlueprintHandler::GraphCandidates(Blueprint->MacroGraphs)));
	}
	UK2Node_EditablePinBase* Entry = _BlueprintHandler::FindGraphEntry(Graph);
	if (!Entry || !Entry->IsEditable())
	{
		return FUnrealMCPResult::Error(TEXT("FunctionNotEditable"), FString::Printf(TEXT("Macro '%s' cannot be edited"), *Name));
	}
	if (!_BlueprintHandler::PreparseSignature(Params, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	FString NewName;
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	if (bHasNewName)
	{
		Params->TryGetStringField(TEXT("new_name"), NewName);
		NewName = NewName.TrimStartAndEnd();
		if (NewName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
		}
		if (NewName != Graph->GetName())
		{
			FString Code;
			if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bHasNewName && NewName != Graph->GetName())
	{
		FBlueprintEditorUtils::RenameGraph(Graph, NewName);
	}
	if (!_BlueprintHandler::ApplyFunctionSignature(Graph, Params, true, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	_BlueprintHandler::ApplyGraphMeta(Graph, Params);
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("macro")));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString GraphName = FUnrealMCPUtils::GetStringParam(Params, TEXT("graph"));
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, GraphName, Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("node_class"));
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("node_class is required"));
	}
	UClass* NodeClass = _BlueprintHandler::ResolveNodeClass(ClassName, Error);
	if (!NodeClass)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UFunction* Function = nullptr;
	FName VariableName = NAME_None;
	FGuid LocalVariableGuid;
	bool bLocalVariable = false;
	UClass* CastTarget = nullptr;
	UEdGraph* MacroGraph = nullptr;
	FMulticastDelegateProperty* DelegateProperty = nullptr;
	FName CreateDelegateFunction = NAME_None;
	const bool bMacro = NodeClass->IsChildOf(UK2Node_MacroInstance::StaticClass());
	const bool bCast = NodeClass->IsChildOf(UK2Node_DynamicCast::StaticClass());
	const bool bGet = NodeClass->IsChildOf(UK2Node_VariableGet::StaticClass());
	const bool bSet = NodeClass->IsChildOf(UK2Node_VariableSet::StaticClass());
	const bool bCall = NodeClass->IsChildOf(UK2Node_CallFunction::StaticClass());
	const bool bDelegate = NodeClass->IsChildOf(UK2Node_BaseMCDelegate::StaticClass());
	const bool bCreateDelegate = NodeClass->IsChildOf(UK2Node_CreateDelegate::StaticClass());
	if (bMacro)
	{
		const FString MacroPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("macro_path"));
		const FString MacroName = FUnrealMCPUtils::GetStringParam(Params, TEXT("macro_name"));
		if (MacroPath.IsEmpty() || MacroName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("macro_path and macro_name are required"));
		}
		UObject* MacroAsset = FUnrealMCPUtils::LoadAsset(MacroPath, Error);
		UBlueprint* MacroBlueprint = FUnrealMCPUtils::ResolveBlueprintObject(MacroAsset);
		if (!MacroBlueprint)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("macro_path is not a Blueprint") : Error);
		}
		MacroGraph = _BlueprintHandler::FindNamedGraph(MacroBlueprint->MacroGraphs, MacroName);
		if (!MacroGraph)
		{
			const TArray<FString> Candidates =
				_BlueprintHandler::GraphCandidates(MacroBlueprint->MacroGraphs);
			return FUnrealMCPResult::Error(
				TEXT("FunctionNotFound"),
				FString::Printf(TEXT("Macro '%s' not found"), *MacroName)
					+ FUnrealMCPUtils::SuggestNames(Candidates, MacroName, 5),
				FUnrealMCPUtils::FunctionNotFoundDetails(
					MacroName,
					MacroBlueprint->GetName(),
					FUnrealMCPUtils::SuggestNameMatches(Candidates, MacroName, 5)));
		}
	}
	else if (bCast)
	{
		const FString ClassPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
		if (ClassPath.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("class is required"));
		}
		CastTarget = FUnrealMCPUtils::ResolveClass(ClassPath, Error);
		if (!CastTarget)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
		}
	}
	else if (bGet || bSet)
	{
		const FString Variable = FUnrealMCPUtils::GetStringParam(Params, TEXT("variable"));
		if (Variable.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("variable is required"));
		}
		VariableName = *Variable;
		if (const FBPVariableDescription* LocalVariable = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, VariableName))
		{
			bLocalVariable = true;
			LocalVariableGuid = LocalVariable->VarGuid;
		}
	}
	else if (bCall)
	{
		const FString FunctionSpec = FUnrealMCPUtils::GetStringParam(Params, TEXT("function"));
		if (FunctionSpec.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("function is required"));
		}
		TArray<FString> FunctionCandidates;
		Function = _BlueprintHandler::ResolveFunctionSpec(Blueprint, FunctionSpec, Error, &FunctionCandidates);
		if (!Function)
		{
			FString SpecClass;
			FString SpecFunction;
			FunctionSpec.Split(TEXT(":"), &SpecClass, &SpecFunction);
			if (SpecFunction.IsEmpty())
			{
				SpecFunction = FunctionSpec;
			}
			return FUnrealMCPResult::Error(
				TEXT("FunctionNotFound"),
				Error + FUnrealMCPUtils::SuggestNames(FunctionCandidates, SpecFunction, 5),
				FUnrealMCPUtils::FunctionNotFoundDetails(
					SpecFunction,
					SpecClass,
					FUnrealMCPUtils::SuggestNameMatches(FunctionCandidates, SpecFunction, 5)));
		}
	}
	else if (bDelegate)
	{
		const FString DelegateName = FUnrealMCPUtils::GetStringParam(Params, TEXT("delegate")).TrimStartAndEnd();
		if (DelegateName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("delegate is required"));
		}
		UClass* OwnerClass = Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
		DelegateProperty = OwnerClass ? FindFProperty<FMulticastDelegateProperty>(OwnerClass, *DelegateName) : nullptr;
		if (!DelegateProperty)
		{
			return FUnrealMCPResult::Error(TEXT("DispatcherNotFound"), FString::Printf(TEXT("Event dispatcher '%s' was not found"), *DelegateName));
		}
	}
	else if (bCreateDelegate)
	{
		FString FunctionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function")).TrimStartAndEnd();
		if (FunctionName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("NodeSetupRequired"), TEXT("function is required"));
		}
		FString ClassPart;
		FString FunctionPart;
		if (FunctionName.Split(TEXT(":"), &ClassPart, &FunctionPart) && !FunctionPart.IsEmpty())
		{
			FunctionName = FunctionPart;
		}
		CreateDelegateFunction = *FunctionName;
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	double X = 0.0;
	double Y = 0.0;
	Params->TryGetNumberField(TEXT("x"), X);
	Params->TryGetNumberField(TEXT("y"), Y);
	UK2Node* Created = Cast<UK2Node>(FEdGraphSchemaAction_K2NewNode::CreateNode(
		Graph,
		TArrayView<UEdGraphPin*>(),
		FVector2D(X, Y),
		[NodeClass](UEdGraph* ParentGraph) -> UK2Node*
		{
			return NewObject<UK2Node>(ParentGraph, NodeClass);
		},
		[&](UK2Node* Node)
		{
			if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
			{
				if (Function)
				{
					CallNode->SetFromFunction(Function);
				}
			}
			if (!VariableName.IsNone())
			{
				if (UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node))
				{
					if (bLocalVariable)
					{
						VariableNode->VariableReference.SetLocalMember(VariableName, Graph->GetName(), LocalVariableGuid);
					}
					else
					{
						VariableNode->VariableReference.SetSelfMember(VariableName);
					}
				}
			}
			if (UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node))
			{
				if (CastTarget)
				{
					CastNode->TargetType = CastTarget;
				}
			}
			if (UK2Node_MacroInstance* MacroNode = Cast<UK2Node_MacroInstance>(Node))
			{
				if (MacroGraph)
				{
					MacroNode->SetMacroGraph(MacroGraph);
				}
			}
			if (DelegateProperty)
			{
				if (UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
				{
					DelegateNode->SetFromProperty(DelegateProperty, true, DelegateProperty->GetOwnerClass());
				}
			}
			if (!CreateDelegateFunction.IsNone())
			{
				if (UK2Node_CreateDelegate* CreateDelegate = Cast<UK2Node_CreateDelegate>(Node))
				{
					CreateDelegate->SetFunction(CreateDelegateFunction);
				}
			}
		},
		EK2NewNodeFlags::None));
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to create node"));
	}
	if (bMacro || bCast || bGet || bSet || bCall || bDelegate || bCreateDelegate)
	{
		Created->ReconstructNode();
	}

	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	if (!Node->CanUserDeleteNode())
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotDeletable"), TEXT("Node cannot be deleted"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString Guid = Node->NodeGuid.ToString();
	FBlueprintEditorUtils::RemoveNode(Blueprint, Node, true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Guid);
	Payload->SetBoolField(TEXT("removed"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleConnectPins(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* FromNode = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_node")), Error);
	if (!FromNode)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_node")), Error, false);
	}
	UEdGraphNode* ToNode = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_node")), Error);
	if (!ToNode)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_node")), Error, false);
	}
	UEdGraphPin* FromPin = _BlueprintHandler::FindPinOnNode(FromNode, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_pin")), EGPD_Output);
	UEdGraphPin* ToPin = _BlueprintHandler::FindPinOnNode(ToNode, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_pin")), EGPD_Input);
	if (!FromPin || !ToPin)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pin was not found"));
	}
	const UEdGraphSchema* Schema = Graph->GetSchema();
	const FPinConnectionResponse Response = Schema->CanCreateConnection(FromPin, ToPin);
	if (Response.Response == CONNECT_RESPONSE_DISALLOW)
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionRejected"), Response.Message.ToString());
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Schema->TryCreateConnection(FromPin, ToPin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect pins"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("connected"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleBreakPinLinks(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error, false);
	}
	UEdGraphPin* Pin = _BlueprintHandler::FindPinOnNode(Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("pin")), EGPD_MAX);
	if (!Pin)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pin was not found"));
	}
	const bool bHasOther = Params->HasField(TEXT("to_node")) || Params->HasField(TEXT("to_pin"));
	UEdGraphPin* OtherPin = nullptr;
	if (bHasOther)
	{
		UEdGraphNode* OtherNode = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_node")), Error);
		if (!OtherNode)
		{
			return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_node")), Error, false);
		}
		OtherPin = _BlueprintHandler::FindPinOnNode(OtherNode, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_pin")), EGPD_MAX);
		if (!OtherPin)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pin was not found"));
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (OtherPin)
	{
		Pin->BreakLinkTo(OtherPin);
	}
	else
	{
		Pin->BreakAllPinLinks(true);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("broken"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetPinDefault(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error, false);
	}
	UEdGraphPin* Pin = _BlueprintHandler::FindPinOnNode(Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("pin")), EGPD_Input);
	if (!Pin)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pin was not found"));
	}
	if (!Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}
	FString Value;
	if (!Params->TryGetStringField(TEXT("value"), Value))
	{
		double Number = 0.0;
		bool bBool = false;
		if (Params->TryGetNumberField(TEXT("value"), Number))
		{
			Value = FString::SanitizeFloat(Number);
		}
		else if (Params->TryGetBoolField(TEXT("value"), bBool))
		{
			Value = bBool ? TEXT("true") : TEXT("false");
		}
		else
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value must be a string, number, or bool"));
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Graph->GetSchema()->TrySetDefaultValue(*Pin, Value);
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeNode(Node));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleMoveNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error, false);
	}
	if (!Params->HasField(TEXT("x")) || !Params->HasField(TEXT("y")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("x and y are required"));
	}
	double X = 0.0;
	double Y = 0.0;
	if (!Params->TryGetNumberField(TEXT("x"), X) || !Params->TryGetNumberField(TEXT("y"), Y))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("x and y must be numbers"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Node->Modify();
	Node->NodePosX = FMath::RoundToInt(X);
	Node->NodePosY = FMath::RoundToInt(Y);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddComponentEvent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	const FString DelegateName = FUnrealMCPUtils::GetStringParam(Params, TEXT("delegate")).TrimStartAndEnd();
	if (ComponentName.IsEmpty() || DelegateName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component and delegate are required"));
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Event graph is not a K2 graph"));
	}
	FObjectProperty* ComponentProperty = _BlueprintHandler::FindComponentProperty(Blueprint, *ComponentName);
	if (!ComponentProperty || !ComponentProperty->PropertyClass)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), FString::Printf(TEXT("Component '%s' was not found. Compile the Blueprint if it was just added."), *ComponentName));
	}
	FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(ComponentProperty->PropertyClass, *DelegateName);
	if (!DelegateProperty || !DelegateProperty->HasAnyPropertyFlags(CPF_BlueprintAssignable))
	{
		return FUnrealMCPResult::Error(TEXT("DelegateNotFound"), FString::Printf(TEXT("Delegate '%s' was not found on '%s'"), *DelegateName, *ComponentName));
	}
	if (FKismetEditorUtilities::FindBoundEventForComponent(Blueprint, *DelegateName, *ComponentName))
	{
		return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), FString::Printf(TEXT("%s.%s is already bound"), *ComponentName, *DelegateName));
	}
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_ComponentBoundEvent* Event = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_ComponentBoundEvent>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[ComponentProperty, DelegateProperty](UK2Node_ComponentBoundEvent* NewInstance)
		{
			NewInstance->InitializeComponentBoundEventParams(ComponentProperty, DelegateProperty);
		});
	if (!Event)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add component event"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Event);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddComment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	const FString Text = FUnrealMCPUtils::GetStringParam(Params, TEXT("text"));
	bool bHasX = false;
	bool bHasY = false;
	bool bHasWidth = false;
	bool bHasHeight = false;
	double X = 0.0;
	double Y = 0.0;
	double Width = 400.0;
	double Height = 200.0;
	bool bHasColor = false;
	FLinearColor Color = FLinearColor::White;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("width"), bHasWidth, Width, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("height"), bHasHeight, Height, Error)
		|| !_BlueprintHandler::ReadCommentColor(Params, bHasColor, Color, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FGraphNodeCreator<UEdGraphNode_Comment> Creator(*Graph);
	UEdGraphNode_Comment* Comment = Creator.CreateNode(false);
	Comment->NodePosX = static_cast<int32>(bHasX ? X : 0.0);
	Comment->NodePosY = static_cast<int32>(bHasY ? Y : 0.0);
	Creator.Finalize();
	Comment->OnRenameNode(Text);
	Comment->ResizeNode(FVector2D(static_cast<float>(Width), static_cast<float>(Height)));
	if (bHasColor)
	{
		Comment->CommentColor = Color;
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Comment);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetComment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
	if (!Comment)
	{
		return FUnrealMCPResult::Error(TEXT("NotComment"), TEXT("Node is not a comment"));
	}
	const bool bHasText = Params->HasField(TEXT("text"));
	FString Text;
	if (bHasText && !Params->TryGetStringField(TEXT("text"), Text))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text must be a string"));
	}
	bool bHasWidth = false;
	bool bHasHeight = false;
	double Width = Comment->NodeWidth;
	double Height = Comment->NodeHeight;
	bool bHasColor = false;
	FLinearColor Color = Comment->CommentColor;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("width"), bHasWidth, Width, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("height"), bHasHeight, Height, Error)
		|| !_BlueprintHandler::ReadCommentColor(Params, bHasColor, Color, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasText && !bHasWidth && !bHasHeight && !bHasColor)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text, width, height, or color is required"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Comment->Modify();
	if (bHasText)
	{
		Comment->OnRenameNode(Text);
	}
	if (bHasWidth || bHasHeight)
	{
		Comment->ResizeNode(FVector2D(static_cast<float>(Width), static_cast<float>(Height)));
	}
	if (bHasColor)
	{
		Comment->CommentColor = Color;
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Comment);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddPin(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	IK2Node_AddPinInterface* AddPin = Cast<IK2Node_AddPinInterface>(Node);
	UK2Node_Switch* SwitchNode = Cast<UK2Node_Switch>(Node);
	if (!AddPin && !SwitchNode)
	{
		return FUnrealMCPResult::Error(TEXT("PinNotExpandable"), TEXT("This node cannot add a pin"));
	}
	if (AddPin && !AddPin->CanAddPin())
	{
		return FUnrealMCPResult::Error(TEXT("PinNotExpandable"), TEXT("This node cannot add a pin"));
	}
	const int32 PinCount = Node->Pins.Num();
	int32 HiddenPins = 0;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin->bAdvancedView)
		{
			++HiddenPins;
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->Modify();
	Node->Modify();
	if (AddPin)
	{
		AddPin->AddInputPin();
	}
	else
	{
		SwitchNode->AddPinToSwitchNode();
		int32 HiddenAfter = 0;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->bAdvancedView)
			{
				++HiddenAfter;
			}
		}
		if (Node->Pins.Num() == PinCount && HiddenAfter >= HiddenPins)
		{
			return FUnrealMCPResult::Error(TEXT("PinNotExpandable"), TEXT("This node cannot add a pin"));
		}
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemovePin(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	const FString PinName = FUnrealMCPUtils::GetStringParam(Params, TEXT("pin"));
	UEdGraphPin* Pin = _BlueprintHandler::FindPinOnNode(Node, PinName, EGPD_Input);
	if (!Pin)
	{
		TArray<FString> PinCandidates;
		for (UEdGraphPin* Candidate : Node->Pins)
		{
			if (Candidate)
			{
				PinCandidates.Add(Candidate->GetName());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("PinNotFound"),
			FString::Printf(TEXT("Pin '%s' was not found"), *PinName) + FUnrealMCPUtils::SuggestNames(PinCandidates, PinName));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->Modify();
	Node->Modify();
	const int32 PinCount = Node->Pins.Num();
	if (UK2Node_ExecutionSequence* Sequence = Cast<UK2Node_ExecutionSequence>(Node))
	{
		int32 ExecOutputs = 0;
		for (const UEdGraphPin* Existing : Node->Pins)
		{
			if (Existing && Existing->Direction == EGPD_Output && UEdGraphSchema_K2::IsExecPin(*Existing))
			{
				++ExecOutputs;
			}
		}
		if (Pin->Direction != EGPD_Output || !UEdGraphSchema_K2::IsExecPin(*Pin) || ExecOutputs <= 1)
		{
			return FUnrealMCPResult::Error(TEXT("PinNotRemovable"), TEXT("This pin cannot be removed"));
		}
		Sequence->RemovePinFromExecutionNode(Pin);
	}
	else if (UK2Node_Switch* SwitchNode = Cast<UK2Node_Switch>(Node))
	{
		if (!SwitchNode->CanRemoveExecutionPin(Pin))
		{
			return FUnrealMCPResult::Error(TEXT("PinNotRemovable"), TEXT("This pin cannot be removed"));
		}
		SwitchNode->RemovePinFromSwitchNode(Pin);
	}
	else if (UK2Node_MakeContainer* Container = Cast<UK2Node_MakeContainer>(Node))
	{
		Container->RemoveInputPin(Pin);
		if (Node->Pins.Num() == PinCount)
		{
			return FUnrealMCPResult::Error(TEXT("PinNotRemovable"), TEXT("This pin cannot be removed"));
		}
	}
	else if (UK2Node_CommutativeAssociativeBinaryOperator* Operator = Cast<UK2Node_CommutativeAssociativeBinaryOperator>(Node))
	{
		Operator->RemoveInputPin(Pin);
		if (Node->Pins.Num() == PinCount)
		{
			return FUnrealMCPResult::Error(TEXT("PinNotRemovable"), TEXT("This pin cannot be removed"));
		}
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("PinNotRemovable"), TEXT("This node cannot remove a pin"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSplitPin(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	const UEdGraphSchema_K2* Schema = Cast<const UEdGraphSchema_K2>(Graph->GetSchema());
	if (!Schema)
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	const FString PinName = FUnrealMCPUtils::GetStringParam(Params, TEXT("pin"));
	UEdGraphPin* Pin = _BlueprintHandler::FindPinOnNode(Node, PinName, EGPD_Input);
	if (!Pin)
	{
		TArray<FString> PinCandidates;
		for (UEdGraphPin* Candidate : Node->Pins)
		{
			if (Candidate)
			{
				PinCandidates.Add(Candidate->GetName());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("PinNotFound"),
			FString::Printf(TEXT("Pin '%s' was not found"), *PinName) + FUnrealMCPUtils::SuggestNames(PinCandidates, PinName));
	}
	if (!Node->CanSplitPin(Pin))
	{
		return FUnrealMCPResult::Error(TEXT("PinNotSplittable"), TEXT("This pin cannot be split"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blueprint->Modify();
	Schema->SplitPin(Pin);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRecombinePin(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	const UEdGraphSchema_K2* Schema = Cast<const UEdGraphSchema_K2>(Graph->GetSchema());
	if (!Schema)
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	const FString PinName = FUnrealMCPUtils::GetStringParam(Params, TEXT("pin"));
	UEdGraphPin* Pin = _BlueprintHandler::FindPinOnNode(Node, PinName, EGPD_Input);
	if (!Pin)
	{
		TArray<FString> PinCandidates;
		for (UEdGraphPin* Candidate : Node->Pins)
		{
			if (Candidate)
			{
				PinCandidates.Add(Candidate->GetName());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("PinNotFound"),
			FString::Printf(TEXT("Pin '%s' was not found"), *PinName) + FUnrealMCPUtils::SuggestNames(PinCandidates, PinName));
	}
	UEdGraphPin* Target = Pin->ParentPin ? Pin->ParentPin : (Pin->SubPins.Num() > 0 ? Pin : nullptr);
	if (!Target)
	{
		return FUnrealMCPResult::Error(TEXT("PinNotSplittable"), TEXT("This pin is not split"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blueprint->Modify();
	Schema->RecombinePin(Target);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddActorEvent(const TSharedPtr<FJsonObject>& Params) const
{
	AActor* Actor = nullptr;
	const FUnrealMCPResult Resolved = _BlueprintHandler::ResolveLoadedActor(Params, Actor);
	if (!Resolved.bOk)
	{
		return Resolved;
	}
	const FString DelegateName = FUnrealMCPUtils::GetStringParam(Params, TEXT("delegate")).TrimStartAndEnd();
	if (DelegateName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("delegate is required"));
	}
	FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(Actor->GetClass(), *DelegateName);
	if (!DelegateProperty || !DelegateProperty->HasAnyPropertyFlags(CPF_BlueprintAssignable))
	{
		return FUnrealMCPResult::Error(TEXT("DelegateNotFound"), FString::Printf(TEXT("Delegate '%s' was not found on '%s'"), *DelegateName, *Actor->GetName()));
	}
	if (FKismetEditorUtilities::FindBoundEventForActor(Actor, *DelegateName))
	{
		return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), FString::Printf(TEXT("%s.%s is already bound"), *Actor->GetName(), *DelegateName));
	}
	ULevel* Level = Actor->GetLevel();
	ULevelScriptBlueprint* LevelBlueprint = Level ? Level->GetLevelScriptBlueprint(false) : nullptr;
	if (!LevelBlueprint)
	{
		return FUnrealMCPResult::Error(TEXT("LevelBlueprintNotFound"), TEXT("The actor's level has no level Blueprint"));
	}
	FString Error;
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(LevelBlueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			LevelBlueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(LevelBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_ActorBoundEvent* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_ActorBoundEvent>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[Actor, DelegateProperty](UK2Node_ActorBoundEvent* NewInstance)
		{
			NewInstance->InitializeActorBoundEventParams(Actor, DelegateProperty);
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add actor event"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetStringField(TEXT("path"), LevelBlueprint->GetPathName());
	return FinishBlueprintWrite(LevelBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetNodeComment(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeGuidError(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("node")), Error);
	}
	const bool bHasText = Params->HasField(TEXT("text"));
	FString Text;
	if (bHasText && !Params->TryGetStringField(TEXT("text"), Text))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text must be a string"));
	}
	bool bHasBubble = false;
	bool bBubble = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("bubble"), bHasBubble, bBubble, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasText && !bHasBubble)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text or bubble is required"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Node->Modify();
	if (bHasText)
	{
		Node->NodeComment = Text;
	}
	if (bHasBubble)
	{
		Node->bCommentBubbleVisible = bBubble ? 1 : 0;
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddKnot(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Graph is not a K2 graph"));
	}
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_Knot* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Knot>(
		Graph, Location, EK2NewNodeFlags::None, [](UK2Node_Knot*) {});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to add knot"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleCopyNodes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* NodeIds = nullptr;
	if (!Params->TryGetArrayField(TEXT("nodes"), NodeIds) || !NodeIds || NodeIds->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("nodes must be a non-empty array of guids"));
	}
	TSet<UObject*> SourceNodes;
	for (const TSharedPtr<FJsonValue>& Value : *NodeIds)
	{
		FString GuidText;
		if (!Value.IsValid() || !Value->TryGetString(GuidText))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("nodes entries must be guid strings"));
		}
		UEdGraphNode* Node = _BlueprintHandler::FindNodeByGuid(Graph, GuidText, Error);
		if (!Node)
		{
			return _BlueprintHandler::NodeGuidError(Graph, GuidText, Error);
		}
		SourceNodes.Add(Node);
	}
	bool bHasDx = false;
	bool bHasDy = false;
	double Dx = 200.0;
	double Dy = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("dx"), bHasDx, Dx, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("dy"), bHasDy, Dy, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FString Exported;
	FEdGraphUtilities::ExportNodesToText(SourceNodes, Exported);
	if (Exported.IsEmpty() || !FEdGraphUtilities::CanImportNodesFromText(Graph, Exported))
	{
		return FUnrealMCPResult::Error(TEXT("CopyFailed"), TEXT("These nodes cannot be copied"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSet<UEdGraphNode*> Imported;
	FEdGraphUtilities::ImportNodesFromText(Graph, Exported, Imported);
	if (Imported.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("CopyFailed"), TEXT("Failed to copy nodes"));
	}
	TArray<TSharedPtr<FJsonValue>> Guids;
	for (UEdGraphNode* Node : Imported)
	{
		if (!Node)
		{
			continue;
		}
		Node->Modify();
		Node->NodePosX += static_cast<int32>(Dx);
		Node->NodePosY += static_cast<int32>(Dy);
		Guids.Add(MakeShareable(new FJsonValueString(Node->NodeGuid.ToString())));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetArrayField(TEXT("nodes"), Guids);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddEventGraph(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!FBlueprintEditorUtils::DoesSupportEventGraphs(Blueprint))
	{
		return FUnrealMCPResult::Error(TEXT("EventGraphNotSupported"), TEXT("This Blueprint cannot have event graphs"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, *Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("AddGraphFailed"), TEXT("Failed to create event graph"));
	}
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint, Graph);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Graph->GetName());
	Payload->SetStringField(TEXT("kind"), TEXT("event"));
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRenameEventGraph(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindEventGraphByName(Blueprint, Name);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, Name, FString::Printf(TEXT("Event graph '%s' was not found"), *Name));
	}
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name")).TrimStartAndEnd();
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}
	if (NewName.Equals(Graph->GetName(), ESearchCase::CaseSensitive))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is unchanged"));
	}
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RenameGraph(Graph, NewName);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveEventGraph(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UEdGraph* Graph = _BlueprintHandler::FindEventGraphByName(Blueprint, Name);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, Name, FString::Printf(TEXT("Event graph '%s' was not found"), *Name));
	}
	int32 EventGraphCount = 0;
	for (const UEdGraph* Page : Blueprint->UbergraphPages)
	{
		if (Page)
		{
			++EventGraphCount;
		}
	}
	if (!Graph->bAllowDeletion || EventGraphCount <= 1)
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotDeletable"), TEXT("This event graph cannot be deleted"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString RemovedName = Graph->GetName();
	FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), RemovedName);
	Payload->SetBoolField(TEXT("removed"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddSpawnActor(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	UClass* SpawnClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!SpawnClass || SpawnClass->HasAnyClassFlags(CLASS_Abstract) || !SpawnClass->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error.IsEmpty() ? FString::Printf(TEXT("'%s' is not a spawnable Actor class"), *ClassName) : Error);
	}
	UEdGraph* Graph = nullptr;
	FVector2D Location = FVector2D::ZeroVector;
	if (!_BlueprintHandler::PrepareGraphPlacement(Blueprint, Params, Graph, Location, Error))
	{
		const bool bGraphMissing = Error.Contains(TEXT("not found")) || Error.Contains(TEXT("No graphs"));
		if (Error == TEXT("Graph is not a K2 graph"))
		{
			return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), Error);
		}
		return bGraphMissing
			? _BlueprintHandler::GraphNotFoundError(
				Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error)
			: FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UK2Node_SpawnActorFromClass* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_SpawnActorFromClass>(
		Graph, Location, EK2NewNodeFlags::None, [](UK2Node_SpawnActorFromClass*) {});
	if (!_BlueprintHandler::BindConstructClass(Created, SpawnClass, Error))
	{
		if (Created)
		{
			FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
		}
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddCreateWidget(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	UClass* WidgetClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!WidgetClass || WidgetClass->HasAnyClassFlags(CLASS_Abstract) || !WidgetClass->IsChildOf(UUserWidget::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error.IsEmpty() ? FString::Printf(TEXT("'%s' is not a UserWidget class"), *ClassName) : Error);
	}
	UClass* NodeClass = FindObject<UClass>(ANY_PACKAGE, TEXT("K2Node_CreateWidget"));
	if (!NodeClass)
	{
		NodeClass = LoadObject<UClass>(nullptr, TEXT("/Script/UMGEditor.K2Node_CreateWidget"));
	}
	if (!NodeClass)
	{
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("K2Node_CreateWidget is not loaded"));
	}
	UEdGraph* Graph = nullptr;
	FVector2D Location = FVector2D::ZeroVector;
	if (!_BlueprintHandler::PrepareGraphPlacement(Blueprint, Params, Graph, Location, Error))
	{
		const bool bGraphMissing = Error.Contains(TEXT("not found")) || Error.Contains(TEXT("No graphs"));
		if (Error == TEXT("Graph is not a K2 graph"))
		{
			return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), Error);
		}
		return bGraphMissing
			? _BlueprintHandler::GraphNotFoundError(
				Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error)
			: FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UK2Node* CreatedNode = Cast<UK2Node>(FEdGraphSchemaAction_K2NewNode::CreateNode(
		Graph,
		TArrayView<UEdGraphPin*>(),
		Location,
		[NodeClass](UEdGraph* ParentGraph) -> UK2Node*
		{
			return NewObject<UK2Node>(ParentGraph, NodeClass);
		},
		[](UK2Node*) {},
		EK2NewNodeFlags::None));
	UK2Node_ConstructObjectFromClass* Created = Cast<UK2Node_ConstructObjectFromClass>(CreatedNode);
	if (!_BlueprintHandler::BindConstructClass(Created, WidgetClass, Error))
	{
		if (CreatedNode)
		{
			FBlueprintEditorUtils::RemoveNode(Blueprint, CreatedNode, true);
		}
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), Error);
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddGetSubsystem(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	UClass* SubsystemClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	const bool bEngine = SubsystemClass && SubsystemClass->IsChildOf(UEngineSubsystem::StaticClass());
	const bool bGame = SubsystemClass && (SubsystemClass->IsChildOf(UGameInstanceSubsystem::StaticClass()) || SubsystemClass->IsChildOf(UWorldSubsystem::StaticClass()) || SubsystemClass->IsChildOf(ULocalPlayerSubsystem::StaticClass()));
	if (!SubsystemClass || SubsystemClass->HasAnyClassFlags(CLASS_Abstract) || (!bEngine && !bGame))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error.IsEmpty() ? FString::Printf(TEXT("'%s' is not a supported subsystem class"), *ClassName) : Error);
	}
	UEdGraph* Graph = nullptr;
	FVector2D Location = FVector2D::ZeroVector;
	if (!_BlueprintHandler::PrepareGraphPlacement(Blueprint, Params, Graph, Location, Error))
	{
		const bool bGraphMissing = Error.Contains(TEXT("not found")) || Error.Contains(TEXT("No graphs"));
		if (Error == TEXT("Graph is not a K2 graph"))
		{
			return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), Error);
		}
		return bGraphMissing
			? _BlueprintHandler::GraphNotFoundError(
				Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error)
			: FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (FBlueprintEditorUtils::FindUserConstructionScript(Blueprint) == Graph)
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Get Subsystem cannot be placed in the construction script"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UK2Node_GetSubsystem* Created = nullptr;
	if (bEngine)
	{
		// UK2Node_GetEngineSubsystem has no BLUEPRINTGRAPH_API, so SpawnNode's CastChecked cannot link GetPrivateStaticClass.
		UClass* NodeClass = LoadObject<UClass>(nullptr, TEXT("/Script/BlueprintGraph.K2Node_GetEngineSubsystem"));
		if (!NodeClass)
		{
			return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("K2Node_GetEngineSubsystem is not loaded"));
		}
		UK2Node* CreatedNode = Cast<UK2Node>(FEdGraphSchemaAction_K2NewNode::CreateNode(
			Graph,
			TArrayView<UEdGraphPin*>(),
			Location,
			[NodeClass](UEdGraph* ParentGraph) -> UK2Node*
			{
				return NewObject<UK2Node>(ParentGraph, NodeClass);
			},
			[SubsystemClass](UK2Node* NewNode)
			{
				if (UK2Node_GetSubsystem* SubsystemNode = Cast<UK2Node_GetSubsystem>(NewNode))
				{
					SubsystemNode->Initialize(SubsystemClass);
				}
			},
			EK2NewNodeFlags::None));
		Created = Cast<UK2Node_GetSubsystem>(CreatedNode);
	}
	else
	{
		Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_GetSubsystem>(
			Graph, Location, EK2NewNodeFlags::None, [SubsystemClass](UK2Node_GetSubsystem* NewInstance)
			{
				NewInstance->Initialize(SubsystemClass);
			});
	}
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to add get subsystem"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleFindNodes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString TitleFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("title")).TrimStartAndEnd();
	const FString VariableFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("variable")).TrimStartAndEnd();
	const FString FunctionFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("function")).TrimStartAndEnd();
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	UClass* FilterClass = nullptr;
	if (!ClassFilter.IsEmpty())
	{
		FString ClassError;
		FilterClass = FUnrealMCPUtils::ResolveClass(ClassFilter, ClassError);
		if (!FilterClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(ClassFilter, ClassError);
		}
	}
	TArray<UEdGraph*> Graphs;
	const FString GraphName = FUnrealMCPUtils::GetStringParam(Params, TEXT("graph"));
	if (!GraphName.IsEmpty())
	{
		UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, GraphName, Error);
		if (!Graph)
		{
			return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
		}
		Graphs.Add(Graph);
	}
	else
	{
		Graphs.Append(Blueprint->UbergraphPages);
		Graphs.Append(Blueprint->FunctionGraphs);
		Graphs.Append(Blueprint->MacroGraphs);
	}
	struct FFindNodeMatch
	{
		UEdGraphNode* Node = nullptr;
		UEdGraph* Graph = nullptr;
	};
	TArray<FFindNodeMatch> Matches;
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = Started + MaxSeconds;
	int32 MaxNodes = 5000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 5000, 1, 100000, MaxNodes, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 Scanned = 0;
	FString Stopped;
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph || !_BlueprintHandler::IsK2Schema(Graph))
		{
			continue;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				Stopped = TEXT("cancelled");
				break;
			}
			if ((Scanned & 0x3F) == 0 && Scanned > 0 && FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			++Scanned;
			if (!Node)
			{
				continue;
			}
			if (FilterClass && !Node->IsA(FilterClass))
			{
				continue;
			}
			if (!TitleFilter.IsEmpty() && !Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Contains(TitleFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (!VariableFilter.IsEmpty())
			{
				const UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node);
				if (!VariableNode || !VariableNode->VariableReference.GetMemberName().ToString().Contains(VariableFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
			}
			if (!FunctionFilter.IsEmpty())
			{
				const UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node);
				if (!CallNode || !CallNode->FunctionReference.GetMemberName().ToString().Contains(FunctionFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
			}
			if (Matches.Num() >= MaxNodes)
			{
				Stopped = TEXT("nodes");
				break;
			}
			FFindNodeMatch Match;
			Match.Node = Node;
			Match.Graph = Graph;
			Matches.Add(Match);
		}
		if (!Stopped.IsEmpty())
		{
			break;
		}
	}

	const int32 Total = Matches.Num();
	int32 Offset = 0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("offset"), 0, 0, Total, Offset, ParamReadError2))
	{
		return ParamReadError2;
	}
	int32 Limit = 0;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 0, 0, 2000, Limit, ParamReadError3))
	{
		return ParamReadError3;
	}
	const int32 Count = Limit > 0 ? FMath::Min(Limit, Total - Offset) : Total - Offset;
	TArray<TSharedPtr<FJsonValue>> Paged;
	Paged.Reserve(Count);
	for (int32 Index = Offset; Index < Offset + Count; ++Index)
	{
		UEdGraphNode* Node = Matches[Index].Node;
		UEdGraph* Graph = Matches[Index].Graph;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Json->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		Json->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		Json->SetStringField(TEXT("graph"), Graph->GetName());
		Json->SetNumberField(TEXT("x"), Node->NodePosX);
		Json->SetNumberField(TEXT("y"), Node->NodePosY);
		Paged.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Paged.Num());
	Payload->SetBoolField(TEXT("truncated"), Offset + Count < Total || !Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("scanned_nodes"), Scanned);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetNumberField(TEXT("max_seconds"), MaxSeconds);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	Payload->SetArrayField(TEXT("nodes"), Paged);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UEdGraph* Graph = _BlueprintHandler::FindGraphByName(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	TArray<UEdGraphNode*> Candidates;
	UEdGraphNode* Node = FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("guid")), Candidates, Error);
	if (!Node)
	{
		return _BlueprintHandler::NodeLookupError(
			Error, Candidates, FUnrealMCPUtils::GetStringParam(Params, TEXT("guid")));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetObjectField(TEXT("node"), _BlueprintHandler::DescribeNode(Node, true));
	return FUnrealMCPResult::Ok(Payload);
}
