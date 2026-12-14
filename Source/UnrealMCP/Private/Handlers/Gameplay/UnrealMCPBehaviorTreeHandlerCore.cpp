// Methods split out of UnrealMCPBehaviorTreeHandler.cpp as an independent translation unit.
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandler.h"

#include "AIGraph.h"
#include "AIGraphTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "BehaviorTree/BTCompositeNode.h"
#include "BehaviorTree/BTDecorator.h"
#include "BehaviorTree/BTNode.h"
#include "BehaviorTree/BTService.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BrainComponent.h"
#include "BehaviorTree/Composites/BTComposite_SimpleParallel.h"
#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "BehaviorTreeEditorModule.h"
#include "BehaviorTreeEditorTypes.h"
#include "BehaviorTreeGraph.h"
#include "BehaviorTreeGraphNode.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_CompositeDecorator.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Root.h"
#include "BehaviorTreeGraphNode_Service.h"
#include "BehaviorTreeGraphNode_SimpleParallel.h"
#include "BehaviorTreeGraphNode_SubtreeTask.h"
#include "BehaviorTreeGraphNode_Task.h"
#include "BehaviorTreeDecoratorGraphNode.h"
#include "BehaviorTreeDecoratorGraphNode_Decorator.h"
#include "BehaviorTreeDecoratorGraphNode_Logic.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_BehaviorTree.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandlerShared.h"

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_BehaviorTreeHandler::BuildInfo(Tree, _BehaviorTreeHandler::Graph(Tree)));
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleGetTree(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	const FUnrealMCPResult Required = _BehaviorTreeHandler::RequireGraph(Tree, Graph, Root);
	if (!Required.bOk)
	{
		return Required;
	}

	_BehaviorTreeHandler::FUnrealMCPBehaviorTreeTreeContext Context;
	int32 MaxDepthValue = 3;
	int32 MaxNodesValue = 500;
	FUnrealMCPResult DepthError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("depth"), 3, 0, 50, MaxDepthValue, DepthError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 500, 1, _BehaviorTreeHandler::MaxScanNodes, MaxNodesValue, DepthError))
	{
		return DepthError;
	}
	Context.MaxDepth = MaxDepthValue;
	Context.MaxNodes = MaxNodesValue;
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	Context.Deadline = FPlatformTime::Seconds() + MaxSeconds;
	const bool bIncludeDecorators = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_decorators"), true);
	const bool bIncludeServices = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_services"), true);
	int32 MaxDepthSeen = 0;

	TFunction<TSharedPtr<FJsonObject>(UBehaviorTreeGraphNode*, UBehaviorTreeGraphNode*, int32, int32)> Build;
	Build = [&](UBehaviorTreeGraphNode* Node, UBehaviorTreeGraphNode* Parent, int32 ChildIndex, int32 Depth) -> TSharedPtr<FJsonObject>
	{
		if (!Node || Context.Returned >= Context.MaxNodes || FPlatformTime::Seconds() > Context.Deadline)
		{
			Context.bTruncated = true;
			if (Context.StoppedReason.IsEmpty())
			{
				Context.StoppedReason = Context.Returned >= Context.MaxNodes ? TEXT("nodes") : TEXT("time");
			}
			return nullptr;
		}
		++Context.Returned;
		MaxDepthSeen = FMath::Max(MaxDepthSeen, Depth);
		TSharedPtr<FJsonObject> Row = _BehaviorTreeHandler::DescribeNode(Node, Parent, ChildIndex, Depth);

		if (bIncludeDecorators)
		{
			TArray<TSharedPtr<FJsonValue>> DecoratorRows;
			for (int32 DecoratorIndex = 0; DecoratorIndex < Node->Decorators.Num(); ++DecoratorIndex)
			{
				DecoratorRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
					Node->Decorators[DecoratorIndex], Node, DecoratorIndex, Depth + 1)));
			}
			Row->SetArrayField(TEXT("decorators"), DecoratorRows);
		}
		if (bIncludeServices)
		{
			TArray<TSharedPtr<FJsonValue>> ServiceRows;
			for (int32 ServiceIndex = 0; ServiceIndex < Node->Services.Num(); ++ServiceIndex)
			{
				ServiceRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
					Node->Services[ServiceIndex], Node, ServiceIndex, Depth + 1)));
			}
			Row->SetArrayField(TEXT("services"), ServiceRows);
		}

		TArray<UBehaviorTreeGraphNode*> Children;
		_BehaviorTreeHandler::SortedChildren(Node, Children);
		if (Children.Num() > 0)
		{
			if (Depth >= Context.MaxDepth)
			{
				Context.bTruncated = true;
				if (Context.StoppedReason.IsEmpty())
				{
					Context.StoppedReason = TEXT("depth");
				}
			}
			else
			{
				TArray<TSharedPtr<FJsonValue>> ChildRows;
				for (int32 ChildIndexValue = 0; ChildIndexValue < Children.Num(); ++ChildIndexValue)
				{
					TSharedPtr<FJsonObject> ChildRow = Build(Children[ChildIndexValue], Node, ChildIndexValue, Depth + 1);
					if (!ChildRow.IsValid())
					{
						break;
					}
					ChildRows.Add(MakeShared<FJsonValueObject>(ChildRow));
				}
				Row->SetArrayField(TEXT("children"), ChildRows);
			}
		}
		return Row;
	};

	TArray<UBehaviorTreeGraphNode*> RootChildNodes;
	_BehaviorTreeHandler::SortedChildren(Root, RootChildNodes);
	TSharedPtr<FJsonObject> RootJson = _BehaviorTreeHandler::DescribeNode(Root, nullptr, -1, 0);
	++Context.Returned;
	TArray<TSharedPtr<FJsonValue>> ChildRows;
	if (Context.MaxDepth >= 1)
	{
		for (int32 ChildIndexValue = 0; ChildIndexValue < RootChildNodes.Num(); ++ChildIndexValue)
		{
			TSharedPtr<FJsonObject> ChildRow = Build(RootChildNodes[ChildIndexValue], Root, ChildIndexValue, 1);
			if (!ChildRow.IsValid())
			{
				break;
			}
			ChildRows.Add(MakeShared<FJsonValueObject>(ChildRow));
		}
	}
	else if (RootChildNodes.Num() > 0)
	{
		Context.bTruncated = true;
		Context.StoppedReason = TEXT("depth");
	}
	RootJson->SetArrayField(TEXT("children"), ChildRows);
	if (bIncludeDecorators)
	{
		TArray<TSharedPtr<FJsonValue>> RootDecorators;
		for (int32 DecoratorIndex = 0; DecoratorIndex < Root->Decorators.Num(); ++DecoratorIndex)
		{
			RootDecorators.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
				Root->Decorators[DecoratorIndex], Root, DecoratorIndex, 1)));
		}
		RootJson->SetArrayField(TEXT("decorators"), RootDecorators);
	}
	if (bIncludeServices)
	{
		TArray<TSharedPtr<FJsonValue>> RootServices;
		for (int32 ServiceIndex = 0; ServiceIndex < Root->Services.Num(); ++ServiceIndex)
		{
			RootServices.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
				Root->Services[ServiceIndex], Root, ServiceIndex, 1)));
		}
		RootJson->SetArrayField(TEXT("services"), RootServices);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("root"), RootJson);
	Payload->SetNumberField(TEXT("nodes_returned"), Context.Returned);
	Payload->SetNumberField(TEXT("depth_reached"), MaxDepthSeen);
	Payload->SetBoolField(TEXT("truncated"), Context.bTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), Context.StoppedReason);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleListNodes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	const FUnrealMCPResult Required = _BehaviorTreeHandler::RequireGraph(Tree, Graph, Root);
	if (!Required.bOk)
	{
		return Required;
	}

	const FString KindFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"), TEXT("all")).ToLower();
	if (KindFilter != TEXT("all")
		&& KindFilter != TEXT("root")
		&& KindFilter != TEXT("composite")
		&& KindFilter != TEXT("simple_parallel")
		&& KindFilter != TEXT("task")
		&& KindFilter != TEXT("subtree")
		&& KindFilter != TEXT("decorator")
		&& KindFilter != TEXT("composite_decorator")
		&& KindFilter != TEXT("service"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("kind must be all, root, composite, simple_parallel, task, subtree, decorator, composite_decorator, or service"));
	}
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name_contains")).TrimStartAndEnd();
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Deadline = FPlatformTime::Seconds() + MaxSeconds;
	const double Started = FPlatformTime::Seconds();

	FUnrealMCPJsonFieldSet Fields;
	bool bHasFields = false;
	if (Params->HasField(TEXT("fields")))
	{
		FString FieldsError;
		static const TArray<FString> AllowedFields = {
			TEXT("guid"),
			TEXT("kind"),
			TEXT("graph_node"),
			TEXT("class"),
			TEXT("name"),
			TEXT("title"),
			TEXT("description"),
			TEXT("parent_guid"),
			TEXT("child_index"),
			TEXT("depth"),
			TEXT("execution_index"),
			TEXT("x"),
			TEXT("y"),
			TEXT("injected"),
			TEXT("read_only"),
			TEXT("has_errors"),
			TEXT("error_message"),
		};
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
		bHasFields = true;
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	bool bScanTruncated = false;
	FString StoppedReason;
	TFunction<void(UBehaviorTreeGraphNode*, UBehaviorTreeGraphNode*, int32, int32)> Walk;
	Walk = [&](UBehaviorTreeGraphNode* Node, UBehaviorTreeGraphNode* Parent, int32 ChildIndex, int32 Depth)
	{
		if (!Node || Rows.Num() >= _BehaviorTreeHandler::MaxScanNodes)
		{
			bScanTruncated = true;
			StoppedReason = TEXT("nodes");
			return;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			bScanTruncated = true;
			StoppedReason = TEXT("time");
			return;
		}
		const FString Kind = _BehaviorTreeHandler::NodeKind(Node);
		const bool bKindMatches = KindFilter == TEXT("all") || KindFilter == Kind;
		const FString Name = _BehaviorTreeHandler::NodeName(Node);
		const FString Description = _BehaviorTreeHandler::NodeDescription(Node);
		const FString ClassName = _BehaviorTreeHandler::InstanceClass(Node)
			? _BehaviorTreeHandler::InstanceClass(Node)->GetName()
			: FString();
		const bool bNameMatches = NameFilter.IsEmpty()
			|| Name.Contains(NameFilter)
			|| Description.Contains(NameFilter)
			|| ClassName.Contains(NameFilter);
		if (bKindMatches && bNameMatches)
		{
			TSharedPtr<FJsonObject> Row = _BehaviorTreeHandler::DescribeNode(Node, Parent, ChildIndex, Depth);
			Rows.Add(MakeShared<FJsonValueObject>(bHasFields ? FUnrealMCPUtils::ProjectObject(Row, Fields) : Row));
		}

		for (int32 DecoratorIndex = 0; DecoratorIndex < Node->Decorators.Num(); ++DecoratorIndex)
		{
			UBehaviorTreeGraphNode* Decorator = Node->Decorators[DecoratorIndex];
			const FString DecoratorKind = _BehaviorTreeHandler::NodeKind(Decorator);
			if (KindFilter != TEXT("all") && KindFilter != DecoratorKind)
			{
				continue;
			}
			const FString DecoratorName = _BehaviorTreeHandler::NodeName(Decorator);
			if (!NameFilter.IsEmpty() && !DecoratorName.Contains(NameFilter))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = _BehaviorTreeHandler::DescribeNode(Decorator, Node, DecoratorIndex, Depth + 1);
			Rows.Add(MakeShared<FJsonValueObject>(bHasFields ? FUnrealMCPUtils::ProjectObject(Row, Fields) : Row));
		}
		for (int32 ServiceIndex = 0; ServiceIndex < Node->Services.Num(); ++ServiceIndex)
		{
			UBehaviorTreeGraphNode* Service = Node->Services[ServiceIndex];
			if (KindFilter != TEXT("all") && KindFilter != TEXT("service"))
			{
				continue;
			}
			const FString ServiceName = _BehaviorTreeHandler::NodeName(Service);
			if (!NameFilter.IsEmpty() && !ServiceName.Contains(NameFilter))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = _BehaviorTreeHandler::DescribeNode(Service, Node, ServiceIndex, Depth + 1);
			Rows.Add(MakeShared<FJsonValueObject>(bHasFields ? FUnrealMCPUtils::ProjectObject(Row, Fields) : Row));
		}

		TArray<UBehaviorTreeGraphNode*> Children;
		_BehaviorTreeHandler::SortedChildren(Node, Children);
		for (int32 ChildIndexValue = 0; ChildIndexValue < Children.Num(); ++ChildIndexValue)
		{
			Walk(Children[ChildIndexValue], Node, ChildIndexValue, Depth + 1);
		}
	};
	Walk(Root, nullptr, -1, 0);

	int32 Total = Rows.Num();
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Rows, Offset, Limit, &Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Page.Num() < Total);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetArrayField(TEXT("nodes"), Page);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleGetNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	const FUnrealMCPResult Required = _BehaviorTreeHandler::RequireGraph(Tree, Graph, Root);
	if (!Required.bOk)
	{
		return Required;
	}

	const FString GuidText = FUnrealMCPUtils::GetStringParam(Params, TEXT("guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Node = _BehaviorTreeHandler::ResolveNode(Graph, GuidText, Candidates, Error);
	if (!Node)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, GuidText);
	}

	int32 Depth = 0;
	for (UBehaviorTreeGraphNode* It = _BehaviorTreeHandler::FindOwnerNode(Graph, Node);
		It;
		It = _BehaviorTreeHandler::FindOwnerNode(Graph, It))
	{
		++Depth;
	}
	UBehaviorTreeGraphNode* Parent = _BehaviorTreeHandler::FindOwnerNode(Graph, Node);
	TSharedPtr<FJsonObject> Row = _BehaviorTreeHandler::DescribeNode(
		Node, Parent, Parent ? _BehaviorTreeHandler::ChildIndexOf(Parent, Node) : -1, Depth);
	TArray<TSharedPtr<FJsonValue>> SelectorRows = _BehaviorTreeHandler::SelectorRows(Node->NodeInstance);
	const UBlackboardData* NodeBlackboard = Tree->GetBlackboardAsset();
	for (const TSharedPtr<FJsonValue>& SelectorValue : SelectorRows)
	{
		TSharedPtr<FJsonObject> SelectorRow = SelectorValue.IsValid() ? SelectorValue->AsObject() : nullptr;
		if (SelectorRow.IsValid())
		{
			const FString KeyName = SelectorRow->GetStringField(TEXT("key"));
			SelectorRow->SetBoolField(
				TEXT("stale"),
				!KeyName.IsEmpty()
					&& (!NodeBlackboard || NodeBlackboard->GetKeyID(FName(*KeyName)) == FBlackboard::InvalidKey));
		}
	}
	Row->SetArrayField(TEXT("blackboard_selectors"), SelectorRows);

	TArray<UBehaviorTreeGraphNode*> Children;
	_BehaviorTreeHandler::SortedChildren(Node, Children);
	TArray<TSharedPtr<FJsonValue>> ChildRows;
	for (int32 ChildIndexValue = 0; ChildIndexValue < Children.Num(); ++ChildIndexValue)
	{
		ChildRows.Add(MakeShared<FJsonValueObject>(
			_BehaviorTreeHandler::DescribeNode(Children[ChildIndexValue], Node, ChildIndexValue, Depth + 1)));
	}
	Row->SetArrayField(TEXT("children"), ChildRows);

	TArray<TSharedPtr<FJsonValue>> DecoratorRows;
	for (int32 DecoratorIndex = 0; DecoratorIndex < Node->Decorators.Num(); ++DecoratorIndex)
	{
		DecoratorRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
			Node->Decorators[DecoratorIndex], Node, DecoratorIndex, Depth + 1)));
	}
	Row->SetArrayField(TEXT("decorators"), DecoratorRows);
	TArray<TSharedPtr<FJsonValue>> ServiceRows;
	for (int32 ServiceIndex = 0; ServiceIndex < Node->Services.Num(); ++ServiceIndex)
	{
		ServiceRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::DescribeNode(
			Node->Services[ServiceIndex], Node, ServiceIndex, Depth + 1)));
	}
	Row->SetArrayField(TEXT("services"), ServiceRows);

	if (Node->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
	{
		const UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
			static_cast<const UBehaviorTreeGraphNode_CompositeDecorator*>(Node);
		TSharedPtr<FJsonObject> Composite = MakeShared<FJsonObject>();
		Composite->SetStringField(TEXT("name"), CompositeDecorator->CompositeName);
		Composite->SetBoolField(TEXT("show_operations"), CompositeDecorator->bShowOperations != 0);
		Composite->SetBoolField(TEXT("broken"), CompositeDecorator->HasErrors());
		TArray<TSharedPtr<FJsonValue>> InnerRows;
		if (CompositeDecorator->BoundGraph)
		{
			UClass* DecoratorGraphNodeClass = _BehaviorTreeHandler::Classes().DecoratorGraphNode;
			for (UEdGraphNode* InnerNode : CompositeDecorator->BoundGraph->Nodes)
			{
				TSharedPtr<FJsonObject> InnerRow = MakeShared<FJsonObject>();
				InnerRow->SetStringField(TEXT("guid"), InnerNode ? InnerNode->NodeGuid.ToString() : FString());
				InnerRow->SetStringField(
					TEXT("class"), InnerNode ? InnerNode->GetClass()->GetName() : FString());
				InnerRow->SetStringField(
					TEXT("title"),
					InnerNode ? InnerNode->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
				if (InnerNode && DecoratorGraphNodeClass && InnerNode->IsA(DecoratorGraphNodeClass))
				{
					UBehaviorTreeDecoratorGraphNode_Decorator* InnerDecorator =
						static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(InnerNode);
					if (const UBTNode* Instance = Cast<UBTNode>(InnerDecorator->NodeInstance))
					{
						InnerRow->SetStringField(TEXT("instance_class"), Instance->GetClass()->GetName());
					}
				}
				InnerRows.Add(MakeShared<FJsonValueObject>(InnerRow));
			}
		}
		Composite->SetArrayField(TEXT("inner_nodes"), InnerRows);
		Row->SetObjectField(TEXT("composite"), Composite);
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false) && Node->NodeInstance)
	{
		TSharedPtr<FJsonObject> Properties = _BehaviorTreeHandler::WritableJson(Node->NodeInstance);
		if (Properties.IsValid() && Properties->Values.Num() > 0)
		{
			Row->SetObjectField(TEXT("properties"), Properties);
		}
		TSharedPtr<FJsonObject> Keys = _BehaviorTreeHandler::SelectorKeysJson(Node->NodeInstance);
		if (Keys->Values.Num() > 0)
		{
			Row->SetObjectField(TEXT("blackboard_keys"), Keys);
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("node"), Row);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleListNodeClasses(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"), TEXT("all")).ToLower();
	if (Kind != TEXT("all")
		&& Kind != TEXT("composite")
		&& Kind != TEXT("task")
		&& Kind != TEXT("decorator")
		&& Kind != TEXT("service"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("kind must be all, composite, task, decorator, or service"));
	}
	const FString Filter = FUnrealMCPUtils::GetStringParam(Params, TEXT("filter")).TrimStartAndEnd();
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 Limit = 100;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, _BehaviorTreeHandler::MaxClasses, Limit, ParamReadError0))
	{
		return ParamReadError0;
	}

	struct FClassKindRequest
	{
		const TCHAR* KindName;
		UClass* BaseClass;
	};
	TArray<FClassKindRequest> Requests;
	if (Kind == TEXT("all") || Kind == TEXT("composite"))
	{
		Requests.Add({TEXT("composite"), UBTCompositeNode::StaticClass()});
	}
	if (Kind == TEXT("all") || Kind == TEXT("task"))
	{
		Requests.Add({TEXT("task"), UBTTaskNode::StaticClass()});
	}
	if (Kind == TEXT("all") || Kind == TEXT("decorator"))
	{
		Requests.Add({TEXT("decorator"), UBTDecorator::StaticClass()});
	}
	if (Kind == TEXT("all") || Kind == TEXT("service"))
	{
		Requests.Add({TEXT("service"), UBTService::StaticClass()});
	}

	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 5.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.1, 30.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Deadline = Started + MaxSeconds;
	bool bScanTruncated = false;
	FString StoppedReason;

	FAssetRegistryModule* RegistryModule =
		FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> BlueprintAssets;
	if (RegistryModule)
	{
		RegistryModule->Get().GetAssetsByClass(
			UBlueprint::StaticClass()->GetFName(), BlueprintAssets, true);
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FClassKindRequest& Request : Requests)
	{
		TSet<FString> KnownClasses;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				bScanTruncated = true;
				StoppedReason = TEXT("time");
				break;
			}
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				bScanTruncated = true;
				StoppedReason = TEXT("cancelled");
				break;
			}
			UClass* ResolvedClass = *It;
			if (!ResolvedClass
				|| !ResolvedClass->IsChildOf(Request.BaseClass)
				|| ResolvedClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated)
				|| ResolvedClass->HasMetaData(TEXT("HiddenNode")))
			{
				continue;
			}
			const FString ClassName = ResolvedClass->GetName();
			const FString DisplayName = ResolvedClass->GetDisplayNameText().ToString();
			const FString Category = ResolvedClass->GetMetaData(TEXT("Category"));
			if (!Filter.IsEmpty()
				&& !ClassName.Contains(Filter)
				&& !DisplayName.Contains(Filter)
				&& !Category.Contains(Filter))
			{
				continue;
			}
			FString GraphNode = TEXT("UBehaviorTreeGraphNode");
			if (FString(Request.KindName) == TEXT("composite"))
			{
				GraphNode = ResolvedClass->IsChildOf(UBTComposite_SimpleParallel::StaticClass())
					? TEXT("UBehaviorTreeGraphNode_SimpleParallel")
					: TEXT("UBehaviorTreeGraphNode_Composite");
			}
			else if (FString(Request.KindName) == TEXT("task"))
			{
				GraphNode = ResolvedClass->IsChildOf(UBTTask_RunBehavior::StaticClass())
					? TEXT("UBehaviorTreeGraphNode_SubtreeTask")
					: TEXT("UBehaviorTreeGraphNode_Task");
			}
			else if (FString(Request.KindName) == TEXT("decorator"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Decorator");
			}
			else if (FString(Request.KindName) == TEXT("service"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Service");
			}

			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("class"), ClassName);
			Row->SetStringField(TEXT("class_path"), ResolvedClass->GetPathName());
			Row->SetStringField(TEXT("display_name"), DisplayName);
			Row->SetStringField(TEXT("category"), Category);
			Row->SetStringField(TEXT("kind"), Request.KindName);
			Row->SetStringField(TEXT("graph_node"), GraphNode);
			Row->SetBoolField(TEXT("abstract"), false);
			Row->SetBoolField(TEXT("deprecated"), false);
			Row->SetBoolField(TEXT("blueprint"), ResolvedClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
			Row->SetBoolField(TEXT("resolved"), true);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			KnownClasses.Add(ClassName);
		}

		if (!RegistryModule)
		{
			continue;
		}
		TArray<FName> BaseClassNames;
		BaseClassNames.Add(Request.BaseClass->GetFName());
		TSet<FName> ExcludedClassNames;
		TSet<FName> DerivedNames;
		RegistryModule->Get().GetDerivedClassNames(
			BaseClassNames, ExcludedClassNames, DerivedNames);
		for (const FAssetData& AssetData : BlueprintAssets)
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				bScanTruncated = true;
				StoppedReason = TEXT("time");
				break;
			}
			FString ParentClassPath;
			if (!AssetData.GetTagValue(TEXT("ParentClass"), ParentClassPath) || ParentClassPath.IsEmpty())
			{
				continue;
			}
			const FString ParentName = FPackageName::ObjectPathToObjectName(ParentClassPath);
			if (ParentName != Request.BaseClass->GetName() && !DerivedNames.Contains(FName(*ParentName)))
			{
				continue;
			}
			const FString GeneratedClassName = AssetData.AssetName.ToString() + TEXT("_C");
			if (KnownClasses.Contains(GeneratedClassName))
			{
				continue;
			}
			const FString DisplayName = AssetData.AssetName.ToString();
			if (!Filter.IsEmpty()
				&& !GeneratedClassName.Contains(Filter)
				&& !DisplayName.Contains(Filter))
			{
				continue;
			}
			FString GraphNode = TEXT("UBehaviorTreeGraphNode");
			if (FString(Request.KindName) == TEXT("composite"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Composite");
			}
			else if (FString(Request.KindName) == TEXT("task"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Task");
			}
			else if (FString(Request.KindName) == TEXT("decorator"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Decorator");
			}
			else if (FString(Request.KindName) == TEXT("service"))
			{
				GraphNode = TEXT("UBehaviorTreeGraphNode_Service");
			}

			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("class"), GeneratedClassName);
			Row->SetStringField(
				TEXT("class_path"), AssetData.ObjectPath.ToString() + TEXT("_C"));
			Row->SetStringField(TEXT("display_name"), DisplayName);
			Row->SetStringField(TEXT("category"), FString());
			Row->SetStringField(TEXT("kind"), Request.KindName);
			Row->SetStringField(TEXT("graph_node"), GraphNode);
			Row->SetBoolField(TEXT("abstract"), false);
			Row->SetBoolField(TEXT("deprecated"), false);
			Row->SetBoolField(TEXT("blueprint"), true);
			Row->SetBoolField(
				TEXT("resolved"),
				FindObject<UClass>(nullptr, *GeneratedClassName) != nullptr);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			KnownClasses.Add(GeneratedClassName);
		}
		if (bScanTruncated)
		{
			break;
		}
	}

	Rows.Sort([](const TSharedPtr<FJsonValue>& Left, const TSharedPtr<FJsonValue>& Right)
	{
		const FString LeftClass = Left->AsObject()->GetStringField(TEXT("class"));
		const FString RightClass = Right->AsObject()->GetStringField(TEXT("class"));
		return LeftClass.Compare(RightClass) < 0;
	});

	int32 Total = Rows.Num();
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Rows, Offset, Limit, &Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Page.Num() < Total);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetArrayField(TEXT("classes"), Page);
	return FUnrealMCPResult::Ok(Payload);
}
