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

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListLinks(const TSharedPtr<FJsonObject>& Params) const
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

	const FString Direction = FUnrealMCPUtils::GetStringParam(Params, TEXT("direction"), TEXT("both")).ToLower();
	if (Direction != TEXT("both") && Direction != TEXT("in") && Direction != TEXT("out"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("direction must be both, in, or out"));
	}
	const FString PinFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("pin")).TrimStartAndEnd();
	if (!PinFilter.IsEmpty())
	{
		bool bPinFound = false;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->GetName().Equals(PinFilter, ESearchCase::IgnoreCase))
			{
				bPinFound = true;
				break;
			}
		}
		if (!bPinFound)
		{
			return FUnrealMCPResult::Error(
				TEXT("PinNotFound"),
				FString::Printf(TEXT("Pin '%s' not found on node '%s'"), *PinFilter, *Node->NodeGuid.ToString()),
				_BlueprintHandler::PinNameList(Node));
		}
	}

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	const TArray<FString> AllowedFields = {
		TEXT("direction"),
		TEXT("from"),
		TEXT("to"),
		TEXT("pin_kind"),
		TEXT("hidden")};
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<TSharedPtr<FJsonValue>> Edges;
	auto AddEdge = [&Edges, &Fields](UEdGraphPin* QueriedPin, UEdGraphPin* From, UEdGraphPin* To, const TCHAR* EdgeDirection)
	{
		if (!From || !To || !From->GetOwningNode() || !To->GetOwningNode())
		{
			return;
		}
		TSharedPtr<FJsonObject> Edge = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("direction")))
		{
			Edge->SetStringField(TEXT("direction"), EdgeDirection);
		}
		if (Fields.Matches(TEXT("from")))
		{
			Edge->SetObjectField(TEXT("from"), _BlueprintHandler::DescribePinEndpoint(From));
		}
		if (Fields.Matches(TEXT("to")))
		{
			Edge->SetObjectField(TEXT("to"), _BlueprintHandler::DescribePinEndpoint(To));
		}
		if (Fields.Matches(TEXT("pin_kind")))
		{
			Edge->SetStringField(TEXT("pin_kind"), _BlueprintHandler::PinKind(QueriedPin));
		}
		if (Fields.Matches(TEXT("hidden")))
		{
			Edge->SetBoolField(TEXT("hidden"), From->bHidden || To->bHidden);
		}
		Edges.Add(MakeShareable(new FJsonValueObject(Edge)));
	};

	if (Direction == TEXT("both") || Direction == TEXT("out"))
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Output)
			{
				continue;
			}
			if (!PinFilter.IsEmpty() && !Pin->GetName().Equals(PinFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				AddEdge(Pin, Pin, Linked, TEXT("out"));
			}
		}
	}
	if (Direction == TEXT("both") || Direction == TEXT("in"))
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Input)
			{
				continue;
			}
			if (!PinFilter.IsEmpty() && !Pin->GetName().Equals(PinFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				AddEdge(Pin, Linked, Pin, TEXT("in"));
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetObjectField(TEXT("node"), _BlueprintHandler::DescribeNodeSummary(Node));
	Payload->SetStringField(TEXT("direction"), Direction);
	Payload->SetStringField(TEXT("pin"), PinFilter);
	Payload->SetArrayField(TEXT("edges"), Edges);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("edges"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleTraceFlow(const TSharedPtr<FJsonObject>& Params) const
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
	UEdGraphNode* StartNode = FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(Graph, FUnrealMCPUtils::GetStringParam(Params, TEXT("guid")), Candidates, Error);
	if (!StartNode)
	{
		return _BlueprintHandler::NodeLookupError(
			Error, Candidates, FUnrealMCPUtils::GetStringParam(Params, TEXT("guid")));
	}

	_BlueprintHandler::TraceContext Context;
	const FString Direction = FUnrealMCPUtils::GetStringParam(Params, TEXT("direction"), TEXT("down")).ToLower();
	if (Direction != TEXT("down") && Direction != TEXT("up"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("direction must be down or up"));
	}
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	Context.Deadline = Started + MaxSeconds;
	Context.bDown = Direction == TEXT("down");
	Context.StartNode = StartNode;
	int32 MaxNodesValue = 200;
	int32 MaxDepthValue = 50;
	FUnrealMCPResult DepthError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 200, 1, 1000, MaxNodesValue, DepthError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 50, 1, 100, MaxDepthValue, DepthError))
	{
		return DepthError;
	}
	Context.MaxNodes = MaxNodesValue;
	Context.MaxDepth = MaxDepthValue;

	const FString StartPinName = FUnrealMCPUtils::GetStringParam(Params, TEXT("start_pin")).TrimStartAndEnd();
	if (!StartPinName.IsEmpty())
	{
		const EEdGraphPinDirection PinDirection = Context.bDown ? EGPD_Output : EGPD_Input;
		Context.StartPin = _BlueprintHandler::FindPinByName(StartNode, StartPinName, PinDirection);
		if (!Context.StartPin)
		{
			return FUnrealMCPResult::Error(
				TEXT("PinNotFound"),
				FString::Printf(TEXT("Pin '%s' not found on node '%s'"), *StartPinName, *StartNode->NodeGuid.ToString()),
				_BlueprintHandler::PinNameList(StartNode));
		}
	}

	TMap<FGuid, int32> PathCounts;
	_BlueprintHandler::TraceVisit(Context, StartNode, nullptr, 0, PathCounts);

	TSharedPtr<FJsonObject> Start = _BlueprintHandler::DescribeNodeSummary(StartNode);
	Start->SetStringField(TEXT("pin"), Context.StartPin ? Context.StartPin->GetName() : FString());

	TSharedPtr<FJsonObject> Limits = MakeShared<FJsonObject>();
	Limits->SetNumberField(TEXT("max_nodes"), Context.MaxNodes);
	Limits->SetNumberField(TEXT("max_depth"), Context.MaxDepth);
	Limits->SetNumberField(TEXT("max_seconds"), MaxSeconds);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetStringField(TEXT("direction"), Direction);
	Payload->SetObjectField(TEXT("start"), Start);
	Payload->SetObjectField(TEXT("limits"), Limits);
	Payload->SetArrayField(TEXT("steps"), Context.Steps);
	Payload->SetNumberField(TEXT("step_count"), Context.Steps.Num());
	Payload->SetBoolField(TEXT("truncated"), Context.bTruncated);
	Payload->SetArrayField(TEXT("stop_reasons"), Context.StopReasons);
	Payload->SetStringField(TEXT("stopped_reason"), Context.StoppedReason);
	Payload->SetBoolField(TEXT("total_exact"), Context.StoppedReason.IsEmpty());
	Payload->SetNumberField(TEXT("scanned_nodes"), Context.ScannedNodes);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleFindNodeReferences(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString FunctionFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("function")).TrimStartAndEnd();
	const FString VariableFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("variable")).TrimStartAndEnd();
	const FString EventFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("event")).TrimStartAndEnd();
	if (FunctionFilter.IsEmpty() && VariableFilter.IsEmpty() && EventFilter.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("function, variable, or event is required"));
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

	struct FNodeMatch
	{
		UEdGraphNode* Node = nullptr;
		UEdGraph* Graph = nullptr;
		FString MatchType;
		FString MatchValue;
	};
	TArray<FNodeMatch> Matches;
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 60.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = Started + MaxSeconds;
	int32 MaxNodes = 100000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 100000, 1, 1000000, MaxNodes, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 ScannedNodes = 0;
	FString Stopped;
	for (UEdGraph* Graph : Graphs)
	{
		if (!Stopped.IsEmpty())
		{
			break;
		}
		if (!Graph || !_BlueprintHandler::IsK2Schema(Graph))
		{
			continue;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				Stopped = TEXT("cancelled");
				break;
			}
			if (ScannedNodes >= MaxNodes)
			{
				Stopped = TEXT("nodes");
				break;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			++ScannedNodes;
			FString MatchType;
			FString MatchValue;

			if (!FunctionFilter.IsEmpty())
			{
				FString Value;
				if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
				{
					Value = CallNode->FunctionReference.GetMemberName().ToString();
					MatchType = TEXT("function_call");
				}
				else if (UK2Node_CreateDelegate* CreateDelegate = Cast<UK2Node_CreateDelegate>(Node))
				{
					Value = CreateDelegate->GetFunctionName().ToString();
					MatchType = TEXT("delegate_create");
				}
				if (!Value.Contains(FunctionFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
				MatchValue = Value;
			}

			if (!VariableFilter.IsEmpty())
			{
				UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node);
				if (!VariableNode)
				{
					continue;
				}
				const FString Value = VariableNode->VariableReference.GetMemberName().ToString();
				if (!Value.Contains(VariableFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
				MatchType = Cast<UK2Node_VariableSet>(Node) ? TEXT("variable_set") : TEXT("variable_get");
				MatchValue = Value;
			}

			if (!EventFilter.IsEmpty())
			{
				FString Value;
				FString Type;
				if (UK2Node_ComponentBoundEvent* ComponentEvent = Cast<UK2Node_ComponentBoundEvent>(Node))
				{
					Value = ComponentEvent->DelegatePropertyName.ToString();
					Type = TEXT("component_event");
				}
				else if (UK2Node_ActorBoundEvent* ActorEvent = Cast<UK2Node_ActorBoundEvent>(Node))
				{
					Value = ActorEvent->DelegatePropertyName.ToString();
					Type = TEXT("actor_event");
				}
				else if (UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(Node))
				{
					Value = CustomEvent->CustomFunctionName.ToString();
					Type = TEXT("custom_event");
				}
				else if (UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
				{
					Value = DelegateNode->GetPropertyName().ToString();
					Type = TEXT("delegate");
				}
				else if (UK2Node_Event* EventNode = Cast<UK2Node_Event>(Node))
				{
					Value = EventNode->EventReference.GetMemberName().ToString();
					Type = TEXT("event");
				}
				if (!Value.Contains(EventFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
				MatchType = Type;
				MatchValue = Value;
			}

			FNodeMatch Match;
			Match.Node = Node;
			Match.Graph = Graph;
			Match.MatchType = MatchType;
			Match.MatchValue = MatchValue;
			Matches.Add(Match);
		}
		if (!Stopped.IsEmpty())
		{
			break;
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
	const int32 Total = Matches.Num();
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	const int32 EffectiveLimit = Limit <= 0 ? Total - EffectiveOffset : Limit;
	const int32 PageEnd = FMath::Min(Total, EffectiveOffset + EffectiveLimit);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, PageEnd - EffectiveOffset));
	for (int32 Index = EffectiveOffset; Index < PageEnd; ++Index)
	{
		const FNodeMatch& Match = Matches[Index];
		TSharedPtr<FJsonObject> Json = _BlueprintHandler::DescribeNodeSummary(Match.Node);
		Json->SetStringField(TEXT("graph"), Match.Graph->GetName());
		Json->SetStringField(TEXT("match"), Match.MatchType);
		Json->SetStringField(TEXT("value"), Match.MatchValue);
		Page.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Filters = MakeShared<FJsonObject>();
	Filters->SetStringField(TEXT("function"), FunctionFilter);
	Filters->SetStringField(TEXT("variable"), VariableFilter);
	Filters->SetStringField(TEXT("event"), EventFilter);
	Filters->SetStringField(TEXT("graph"), GraphName);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetObjectField(TEXT("filters"), Filters);
	Payload->SetArrayField(TEXT("nodes"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_nodes"), ScannedNodes);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}
