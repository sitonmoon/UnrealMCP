#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandler.h"
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandlerShared.h"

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

namespace _BehaviorTreeHandler
{











	UClass* LoadEditorClass(const TCHAR* ClassName){
		const FString Path = FString::Printf(TEXT("/Script/BehaviorTreeEditor.%s"), ClassName);
		return LoadClass<UObject>(nullptr, *Path);
	}

	const FUnrealMCPBehaviorTreeEditorClasses& Classes(){
		static FUnrealMCPBehaviorTreeEditorClasses Classes;
		if (!Classes.GraphNode)
		{
			Classes.Graph = LoadEditorClass(TEXT("BehaviorTreeGraph"));
			Classes.Schema = LoadEditorClass(TEXT("EdGraphSchema_BehaviorTree"));
			Classes.Root = LoadEditorClass(TEXT("BehaviorTreeGraphNode_Root"));
			Classes.Composite = LoadEditorClass(TEXT("BehaviorTreeGraphNode_Composite"));
			Classes.SimpleParallel = LoadEditorClass(TEXT("BehaviorTreeGraphNode_SimpleParallel"));
			Classes.Task = LoadEditorClass(TEXT("BehaviorTreeGraphNode_Task"));
			Classes.Subtree = LoadEditorClass(TEXT("BehaviorTreeGraphNode_SubtreeTask"));
			Classes.Decorator = LoadEditorClass(TEXT("BehaviorTreeGraphNode_Decorator"));
			Classes.CompositeDecorator = LoadEditorClass(TEXT("BehaviorTreeGraphNode_CompositeDecorator"));
			Classes.Service = LoadEditorClass(TEXT("BehaviorTreeGraphNode_Service"));
			Classes.GraphNode = LoadEditorClass(TEXT("BehaviorTreeGraphNode"));
			Classes.DecoratorGraphNode = LoadEditorClass(TEXT("BehaviorTreeDecoratorGraphNode_Decorator"));
			Classes.DecoratorGraphLogic = LoadEditorClass(TEXT("BehaviorTreeDecoratorGraphNode_Logic"));
		}
		return Classes;
	}

	bool IsBTNode(const UEdGraphNode* Node){
		return Node && Node->IsA(Classes().GraphNode);
	}

	UBehaviorTreeGraphNode* AsBTNode(UEdGraphNode* Node){
		return IsBTNode(Node) ? static_cast<UBehaviorTreeGraphNode*>(Node) : nullptr;
	}

	const UBehaviorTreeGraphNode* AsBTNode(const UEdGraphNode* Node){
		return IsBTNode(Node) ? static_cast<const UBehaviorTreeGraphNode*>(Node) : nullptr;
	}

	void UpdateAsset(UBehaviorTreeGraph* Graph, int32 UpdateFlags){
		if (UAIGraph* AIGraph = Graph)
		{
			AIGraph->UpdateAsset(UpdateFlags);
		}
	}

	FUnrealMCPResult Ok(){
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	void EnsureEditorModule(){
		FModuleManager::LoadModuleChecked<FBehaviorTreeEditorModule>(TEXT("BehaviorTreeEditor"));
	}

	FUnrealMCPResult RejectIfPlaying(){
		if (FUnrealMCPUtils::IsPlayActive())
		{
			return FUnrealMCPResult::Error(
				TEXT("EditorInPlay"),
				TEXT("Behavior tree writes are not allowed during Play or Simulate"));
		}
		return Ok();
	}

	UBehaviorTree* LoadBT(
		const TSharedPtr<FJsonObject>& Params,
		FString& OutCode,
		FString& OutError){
		return FUnrealMCPUtils::LoadExactAsset<UBehaviorTree>(
			Params, TEXT("NotBehaviorTree"), OutCode, OutError);
	}

	UBehaviorTreeGraph* Graph(UBehaviorTree* Tree){
		if (!Tree || !Tree->BTGraph)
		{
			return nullptr;
		}
		UClass* GraphClass = Classes().Graph;
		return (GraphClass && Tree->BTGraph->IsA(GraphClass))
			? static_cast<UBehaviorTreeGraph*>(Tree->BTGraph)
			: nullptr;
	}

	UBehaviorTreeGraphNode_Root* FindRoot(UBehaviorTreeGraph* Graph){
		if (Graph)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (IsBTNode(Node) && Node->IsA(Classes().Root))
				{
					return static_cast<UBehaviorTreeGraphNode_Root*>(Node);
				}
			}
		}
		return nullptr;
	}

	FUnrealMCPResult EnsureGraph(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph*& OutGraph,
		UBehaviorTreeGraphNode_Root*& OutRoot,
		bool& bOutCreated){
		bOutCreated = false;
		UBehaviorTreeGraph* Graph = _BehaviorTreeHandler::Graph(Tree);
		if (!Graph)
		{
			EnsureEditorModule();
			const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
			if (!EditorClasses.Graph || !EditorClasses.Schema)
			{
				return FUnrealMCPResult::Error(
					TEXT("GraphMissing"), TEXT("BehaviorTreeEditor graph classes are unavailable"));
			}
			Tree->BTGraph = FBlueprintEditorUtils::CreateNewGraph(
				Tree,
				TEXT("Behavior Tree"),
				EditorClasses.Graph,
				EditorClasses.Schema);
			Graph = _BehaviorTreeHandler::Graph(Tree);
			if (!Graph)
			{
				return FUnrealMCPResult::Error(TEXT("GraphMissing"), TEXT("Failed to create the behavior tree graph"));
			}
			const UEdGraphSchema* Schema = Graph->GetSchema();
			if (Schema)
			{
				Schema->CreateDefaultNodesForGraph(*Graph);
			}
			Graph->OnCreated();
			Graph->Initialize();
			bOutCreated = true;
		}

		UBehaviorTreeGraphNode_Root* Root = FindRoot(Graph);
		if (!Root)
		{
			return FUnrealMCPResult::Error(TEXT("GraphMissing"), TEXT("Behavior tree graph has no root node"));
		}
		if (bOutCreated)
		{
			Root->BlackboardAsset = Tree->BlackboardAsset;
		}
		OutGraph = Graph;
		OutRoot = Root;
		return Ok();
	}

	FUnrealMCPResult RequireGraph(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph*& OutGraph,
		UBehaviorTreeGraphNode_Root*& OutRoot){
		OutGraph = _BehaviorTreeHandler::Graph(Tree);
		if (!OutGraph)
		{
			return FUnrealMCPResult::Error(
				TEXT("GraphMissing"),
				FString::Printf(TEXT("Behavior tree '%s' has no graph"), *Tree->GetPathName()));
		}
		OutRoot = FindRoot(OutGraph);
		if (!OutRoot)
		{
			return FUnrealMCPResult::Error(TEXT("GraphMissing"), TEXT("Behavior tree graph has no root node"));
		}
		return Ok();
	}

	FString NodeKind(const UEdGraphNode* Node){
		if (!Node)
		{
			return TEXT("unknown");
		}
		const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
		if (Node->IsA(EditorClasses.Root)) return TEXT("root");
		if (Node->IsA(EditorClasses.SimpleParallel)) return TEXT("simple_parallel");
		if (Node->IsA(EditorClasses.Composite)) return TEXT("composite");
		if (Node->IsA(EditorClasses.Subtree)) return TEXT("subtree");
		if (Node->IsA(EditorClasses.Task)) return TEXT("task");
		if (Node->IsA(EditorClasses.CompositeDecorator)) return TEXT("composite_decorator");
		if (Node->IsA(EditorClasses.Decorator)) return TEXT("decorator");
		if (Node->IsA(EditorClasses.Service)) return TEXT("service");
		return TEXT("unknown");
	}

	bool IsTreeKind(const FString& Kind){
		return Kind == TEXT("root")
			|| Kind == TEXT("composite")
			|| Kind == TEXT("simple_parallel")
			|| Kind == TEXT("task")
			|| Kind == TEXT("subtree");
	}

	bool IsAuxKind(const FString& Kind){
		return Kind == TEXT("decorator") || Kind == TEXT("composite_decorator") || Kind == TEXT("service");
	}

	UClass* InstanceClass(const UBehaviorTreeGraphNode* Node){
		if (!Node)
		{
			return nullptr;
		}
		return Node->NodeInstance ? Node->NodeInstance->GetClass() : Node->GetClass();
	}

	FString NodeName(const UBehaviorTreeGraphNode* Node){
		if (!Node)
		{
			return FString();
		}
		if (const UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
		{
			return BTNode->GetNodeName();
		}
		return Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
	}

	FString NodeDescription(const UBehaviorTreeGraphNode* Node){
		if (!Node)
		{
			return FString();
		}
		if (const UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
		{
			return BTNode->GetStaticDescription();
		}
		return Node->GetDescription().ToString();
	}

	TSharedPtr<FJsonObject> DescribeNodeSummary(const UEdGraphNode* Node){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (!Node)
		{
			return Row;
		}
		const UBehaviorTreeGraphNode* BTNode = AsBTNode(Node);
		const UClass* NodeClass = InstanceClass(BTNode);
		Row->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Row->SetStringField(TEXT("kind"), NodeKind(Node));
		Row->SetStringField(TEXT("graph_node"), Node->GetClass()->GetName());
		Row->SetStringField(TEXT("class"), NodeClass ? NodeClass->GetPathName() : FString());
		Row->SetStringField(TEXT("name"), NodeName(BTNode));
		Row->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		return Row;
	}

	TSharedPtr<FJsonObject> DescribeNode(
		const UBehaviorTreeGraphNode* Node,
		const UBehaviorTreeGraphNode* Parent,
		int32 ChildIndex,
		int32 Depth){
		TSharedPtr<FJsonObject> Row = DescribeNodeSummary(Node);
		if (!Node)
		{
			return Row;
		}
		const UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance);
		Row->SetStringField(TEXT("parent_guid"), Parent ? Parent->NodeGuid.ToString() : FString());
		Row->SetNumberField(TEXT("child_index"), ChildIndex);
		Row->SetNumberField(TEXT("depth"), Depth);
		Row->SetNumberField(TEXT("x"), Node->NodePosX);
		Row->SetNumberField(TEXT("y"), Node->NodePosY);
		Row->SetNumberField(TEXT("execution_index"), BTNode ? static_cast<int32>(BTNode->GetExecutionIndex()) : -1);
		Row->SetBoolField(TEXT("injected"), Node->bInjectedNode != 0);
		Row->SetBoolField(TEXT("read_only"), Node->bIsReadOnly != 0);
		Row->SetStringField(TEXT("description"), NodeDescription(Node));
		Row->SetBoolField(TEXT("has_errors"), Node->HasErrors());
		Row->SetStringField(TEXT("error_message"), Node->ErrorMessage);
		return Row;
	}

	TArray<TSharedPtr<FJsonValue>> SelectorRows(UObject* Instance){
		TArray<TSharedPtr<FJsonValue>> Rows;
		if (!Instance)
		{
			return Rows;
		}
		for (TFieldIterator<FStructProperty> It(Instance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FStructProperty* Property = *It;
			if (!Property->Struct || Property->Struct != FBlackboardKeySelector::StaticStruct())
			{
				continue;
			}
			const FBlackboardKeySelector* Selector = Property->ContainerPtrToValuePtr<FBlackboardKeySelector>(Instance);
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("field"), Property->GetName());
			Row->SetStringField(TEXT("key"), Selector->SelectedKeyName.ToString());
			Row->SetNumberField(TEXT("key_id"), static_cast<int32>(Selector->GetSelectedKeyID()));
			Row->SetBoolField(TEXT("resolved"), Selector->IsSet());
			Row->SetBoolField(TEXT("needs_resolving"), Selector->NeedsResolving());
			Row->SetBoolField(TEXT("none_allowed"), Selector->IsNone());
			TArray<TSharedPtr<FJsonValue>> AllowedTypes;
			for (const UBlackboardKeyType* AllowedType : Selector->AllowedTypes)
			{
				if (AllowedType)
				{
					AllowedTypes.Add(MakeShared<FJsonValueString>(AllowedType->GetClass()->GetName()));
				}
			}
			Row->SetArrayField(TEXT("allowed_types"), AllowedTypes);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Rows;
	}

	bool HasUnresolvedSelector(UObject* Instance, const UBlackboardData* Blackboard){
		if (!Instance)
		{
			return false;
		}
		for (TFieldIterator<FStructProperty> It(Instance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FStructProperty* Property = *It;
			if (Property->Struct == FBlackboardKeySelector::StaticStruct())
			{
				const FBlackboardKeySelector* Selector = Property->ContainerPtrToValuePtr<FBlackboardKeySelector>(Instance);
				if (Selector->NeedsResolving())
				{
					return true;
				}
				if (!Selector->SelectedKeyName.IsNone()
					&& (!Blackboard || Blackboard->GetKeyID(Selector->SelectedKeyName) == FBlackboard::InvalidKey))
				{
					return true;
				}
			}
		}
		return false;
	}

	void SortedChildren(
		UBehaviorTreeGraphNode* Parent,
		TArray<UBehaviorTreeGraphNode*>& OutChildren){
		OutChildren.Reset();
		UEdGraphPin* Pin = Parent ? Parent->GetOutputPin() : nullptr;
		if (!Pin)
		{
			return;
		}
		TArray<UEdGraphPin*> Links;
		for (UEdGraphPin* Link : Pin->LinkedTo)
		{
			if (Link && Link->GetOwningNode())
			{
				Links.Add(Link);
			}
		}
		Links.Sort(FCompareNodeXLocation());
		for (UEdGraphPin* Link : Links)
		{
			if (UBehaviorTreeGraphNode* Child = AsBTNode(Link->GetOwningNode()))
			{
				OutChildren.Add(Child);
			}
		}
	}

	void NormalizeChildren(
		UBehaviorTreeGraphNode* Parent,
		const TArray<UBehaviorTreeGraphNode*>& Children){
		if (!Parent)
		{
			return;
		}
		for (int32 ChildIndex = 0; ChildIndex < Children.Num(); ++ChildIndex)
		{
			if (Children[ChildIndex])
			{
				Children[ChildIndex]->NodePosX = Parent->NodePosX + ChildX;
				Children[ChildIndex]->NodePosY = Parent->NodePosY + ChildIndex * ChildY;
			}
		}
	}

	int32 ChildIndexOf(
		UBehaviorTreeGraphNode* Parent,
		const UBehaviorTreeGraphNode* Child){
		TArray<UBehaviorTreeGraphNode*> Children;
		SortedChildren(Parent, Children);
		return Children.IndexOfByKey(Child);
	}

	UBehaviorTreeGraphNode* FindOwnerNode(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node){
		if (!Node)
		{
			return nullptr;
		}
		if (Node->ParentNode)
		{
			return AsBTNode(Node->ParentNode);
		}
		if (!Graph)
		{
			return nullptr;
		}
		for (UEdGraphNode* GraphNode : Graph->Nodes)
		{
			UBehaviorTreeGraphNode* Candidate = AsBTNode(GraphNode);
			if (!Candidate || Candidate == Node)
			{
				continue;
			}
			TArray<UBehaviorTreeGraphNode*> Children;
			SortedChildren(Candidate, Children);
			if (Children.Contains(Node))
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	FUnrealMCPBehaviorTreeAuxOwner FindAuxOwner(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node){
		FUnrealMCPBehaviorTreeAuxOwner Result;
		if (!Graph || !Node)
		{
			return Result;
		}
		for (UEdGraphNode* GraphNode : Graph->Nodes)
		{
			UBehaviorTreeGraphNode* Candidate = AsBTNode(GraphNode);
			if (!Candidate)
			{
				continue;
			}
			const int32 DecoratorIndex = Candidate->Decorators.IndexOfByKey(Node);
			if (DecoratorIndex != INDEX_NONE)
			{
				Result.Owner = Candidate;
				Result.Entries = &Candidate->Decorators;
				Result.Index = DecoratorIndex;
				return Result;
			}
			const int32 ServiceIndex = Candidate->Services.IndexOfByKey(Node);
			if (ServiceIndex != INDEX_NONE)
			{
				Result.Owner = Candidate;
				Result.Entries = &Candidate->Services;
				Result.Index = ServiceIndex;
				return Result;
			}
		}
		return Result;
	}

	FUnrealMCPResult NodeLookupError(
		const FString& Error,
		const TArray<UEdGraphNode*>& Candidates,
		const FString& Requested){
		if (Candidates.Num() > 1)
		{
			TArray<TSharedPtr<FJsonValue>> CandidateJson;
			for (UEdGraphNode* Candidate : Candidates)
			{
				CandidateJson.Add(MakeShared<FJsonValueObject>(DescribeNodeSummary(Candidate)));
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("kind"), TEXT("node"));
			Details->SetStringField(TEXT("requested"), Requested);
			Details->SetArrayField(TEXT("candidates"), CandidateJson);
			return FUnrealMCPResult::Error(TEXT("AmbiguousGuid"), Error, Details);
		}
		return FUnrealMCPResult::Error(
			TEXT("NodeNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("node"), Requested, TArray<FString>()));
	}

	UBehaviorTreeGraphNode* ResolveNode(
		UBehaviorTreeGraph* Graph,
		const FString& GuidText,
		TArray<UEdGraphNode*>& OutCandidates,
		FString& OutError){
		OutCandidates.Reset();
		TArray<UEdGraphNode*> AllNodes;
		if (Graph)
		{
			for (UEdGraphNode* GraphNode : Graph->Nodes)
			{
				AllNodes.Add(GraphNode);
				if (UBehaviorTreeGraphNode* BTNode = AsBTNode(GraphNode))
				{
					for (UBehaviorTreeGraphNode* Decorator : BTNode->Decorators)
					{
						AllNodes.Add(Decorator);
					}
					for (UBehaviorTreeGraphNode* Service : BTNode->Services)
					{
						AllNodes.Add(Service);
					}
				}
			}
		}
		return AsBTNode(Cast<UEdGraphNode>(
			FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(AllNodes, GuidText, OutCandidates, OutError)));
	}

	UClass* GraphNodeClassFor(UClass* NodeClass, FString& OutError){
		if (!NodeClass)
		{
			OutError = TEXT("node class is required");
			return nullptr;
		}
		const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
		if (NodeClass->IsChildOf(UBTComposite_SimpleParallel::StaticClass()))
		{
			return EditorClasses.SimpleParallel;
		}
		if (NodeClass->IsChildOf(UBTCompositeNode::StaticClass()))
		{
			return EditorClasses.Composite;
		}
		if (NodeClass->IsChildOf(UBTTask_RunBehavior::StaticClass()))
		{
			return EditorClasses.Subtree;
		}
		if (NodeClass->IsChildOf(UBTTaskNode::StaticClass()))
		{
			return EditorClasses.Task;
		}
		OutError = FString::Printf(TEXT("'%s' is not a composite or task class"), *NodeClass->GetName());
		return nullptr;
	}

	UBehaviorTreeGraphNode* CreateGraphNode(
		UBehaviorTreeGraph* Graph,
		UClass* NodeClass,
		UClass* GraphNodeClass,
		float PosX,
		float PosY,
		FString& OutError){
		UBehaviorTreeGraphNode* NewNode = static_cast<UBehaviorTreeGraphNode*>(
			NewObject<UObject>(Graph, GraphNodeClass));
		if (!NewNode || !GraphNodeClass)
		{
			OutError = TEXT("Failed to create the graph node");
			return nullptr;
		}
		NewNode->ClassData = FGraphNodeClassData(NodeClass, FString());
		NewNode->SetFlags(RF_Transactional);
		NewNode->Rename(nullptr, Graph, REN_NonTransactional);
		Graph->AddNode(NewNode, true);
		NewNode->CreateNewGuid();
		NewNode->PostPlacedNewNode();
		NewNode->NodePosX = PosX;
		NewNode->NodePosY = PosY;
		NewNode->AllocateDefaultPins();
		if (!NewNode->NodeInstance)
		{
			OutError = FString::Printf(
				TEXT("Failed to instantiate '%s'"), NodeClass ? *NodeClass->GetPathName() : TEXT("<null>"));
			return nullptr;
		}
		return NewNode;
	}

	bool LinkChild(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Parent,
		UBehaviorTreeGraphNode* Child,
		FString& OutError){
		if (!Parent || !Child)
		{
			OutError = TEXT("parent and child are required");
			return false;
		}
		UEdGraphPin* OutputPin = Parent->GetOutputPin();
		UEdGraphPin* InputPin = Child->GetInputPin();
		if (!OutputPin || !InputPin)
		{
			OutError = TEXT("node has no compatible pins");
			return false;
		}
		const UEdGraphSchema* Schema = Graph ? Graph->GetSchema() : nullptr;
		if (!Schema || !Schema->TryCreateConnection(OutputPin, InputPin))
		{
			OutError = TEXT("The graph rejected the parent-child connection");
			return false;
		}
		return true;
	}

	void UnlinkFromParent(UBehaviorTreeGraphNode* Node){
		if (UEdGraphPin* InputPin = Node ? Node->GetInputPin() : nullptr)
		{
			InputPin->BreakAllPinLinks();
		}
	}

	TArray<TSharedPtr<FJsonValue>> UnresolvedSelectors(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph){
		TArray<TSharedPtr<FJsonValue>> Rows;
		if (!Graph)
		{
			return Rows;
		}
		const UBlackboardData* Blackboard = Tree ? Tree->GetBlackboardAsset() : nullptr;
		auto AddInstance = [&Rows, Blackboard](UBehaviorTreeGraphNode* Node)
		{
			if (!Node || !Node->NodeInstance || !HasUnresolvedSelector(Node->NodeInstance, Blackboard))
			{
				return;
			}
			TSharedPtr<FJsonObject> Row = DescribeNodeSummary(Node);
			Row->SetArrayField(TEXT("selectors"), SelectorRows(Node->NodeInstance));
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		};
		for (UEdGraphNode* GraphNode : Graph->Nodes)
		{
			UBehaviorTreeGraphNode* BTNode = AsBTNode(GraphNode);
			AddInstance(BTNode);
			if (BTNode)
			{
				for (UBehaviorTreeGraphNode* Decorator : BTNode->Decorators)
				{
					AddInstance(Decorator);
				}
				for (UBehaviorTreeGraphNode* Service : BTNode->Services)
				{
					AddInstance(Service);
				}
			}
		}
		return Rows;
	}

	TSharedPtr<FJsonObject> BuildInfo(UBehaviorTree* Tree, UBehaviorTreeGraph* Graph){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Tree ? Tree->GetName() : FString());
		Payload->SetStringField(TEXT("path"), Tree ? Tree->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("class"), Tree && Tree->GetClass() ? Tree->GetClass()->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("package"), Tree && Tree->GetOutermost() ? Tree->GetOutermost()->GetName() : FString());

		UBlackboardData* Blackboard = Tree ? Tree->GetBlackboardAsset() : nullptr;
		TSharedPtr<FJsonObject> BlackboardJson = MakeShared<FJsonObject>();
		if (Blackboard)
		{
			BlackboardJson->SetStringField(TEXT("name"), Blackboard->GetName());
			BlackboardJson->SetStringField(TEXT("path"), Blackboard->GetPathName());
		}
		Payload->SetObjectField(TEXT("blackboard"), BlackboardJson);

		int32 CompositeCount = 0;
		int32 TaskCount = 0;
		int32 SubtreeCount = 0;
		int32 DecoratorCount = 0;
		int32 ServiceCount = 0;
		int32 CompositeDecoratorCount = 0;
		int32 ErrorCount = 0;
		FString RootGuid;
		if (Graph)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				const FString Kind = NodeKind(Node);
				if (Kind == TEXT("composite") || Kind == TEXT("simple_parallel"))
				{
					++CompositeCount;
				}
				else if (Kind == TEXT("task"))
				{
					++TaskCount;
				}
				else if (Kind == TEXT("subtree"))
				{
					++SubtreeCount;
				}
				else if (Kind == TEXT("root"))
				{
					RootGuid = Node->NodeGuid.ToString();
				}
				if (UBehaviorTreeGraphNode* BTNode = AsBTNode(Node))
				{
					if (BTNode->HasErrors())
					{
						++ErrorCount;
					}
					for (UBehaviorTreeGraphNode* Decorator : BTNode->Decorators)
					{
						if (Decorator && Decorator->IsA(Classes().CompositeDecorator))
						{
							++CompositeDecoratorCount;
						}
						else
						{
							++DecoratorCount;
						}
						if (Decorator && Decorator->HasErrors())
						{
							++ErrorCount;
						}
					}
					for (UBehaviorTreeGraphNode* Service : BTNode->Services)
					{
						++ServiceCount;
						if (Service && Service->HasErrors())
						{
							++ErrorCount;
						}
					}
				}
			}
		}

		TSharedPtr<FJsonObject> GraphJson = MakeShared<FJsonObject>();
		GraphJson->SetBoolField(TEXT("valid"), Graph != nullptr);
		GraphJson->SetStringField(TEXT("name"), Graph ? Graph->GetName() : FString());
		GraphJson->SetNumberField(TEXT("node_count"), Graph ? Graph->Nodes.Num() : 0);
		GraphJson->SetStringField(TEXT("root_guid"), RootGuid);
		Payload->SetObjectField(TEXT("graph"), GraphJson);

		TSharedPtr<FJsonObject> Counts = MakeShared<FJsonObject>();
		Counts->SetNumberField(TEXT("composite"), CompositeCount);
		Counts->SetNumberField(TEXT("task"), TaskCount);
		Counts->SetNumberField(TEXT("subtree"), SubtreeCount);
		Counts->SetNumberField(TEXT("decorator"), DecoratorCount);
		Counts->SetNumberField(TEXT("service"), ServiceCount);
		Counts->SetNumberField(TEXT("composite_decorator"), CompositeDecoratorCount);
		Payload->SetObjectField(TEXT("counts"), Counts);
		Payload->SetNumberField(TEXT("root_decorator_count"), Tree ? Tree->RootDecorators.Num() : 0);
		Payload->SetBoolField(TEXT("has_errors"), ErrorCount > 0);
		Payload->SetNumberField(TEXT("error_count"), ErrorCount);
		return Payload;
	}

	UBehaviorTreeGraphNode* CreateSubNode(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		UClass* GraphNodeClass,
		UClass* NodeClass,
		FString& OutError){
		if (!Graph || !Owner || !GraphNodeClass)
		{
			OutError = TEXT("Failed to resolve the behavior tree graph classes");
			return nullptr;
		}
		UBehaviorTreeGraphNode* SubNode = static_cast<UBehaviorTreeGraphNode*>(
			NewObject<UObject>(Graph, GraphNodeClass));
		if (!SubNode)
		{
			OutError = TEXT("Failed to create the sub-node");
			return nullptr;
		}
		SubNode->ClassData = FGraphNodeClassData(NodeClass, FString());
		// UAIGraphNode::AddSubNode opens an undo transaction that keeps transient node
		// instances alive and blocks deleting the asset in the same editor session. The
		// hook sequence below is the same minus the transaction.
		Graph->Modify();
		Owner->Modify();
		SubNode->SetFlags(RF_Transactional);
		SubNode->Rename(nullptr, Graph, REN_NonTransactional);
		SubNode->ParentNode = Owner;
		SubNode->CreateNewGuid();
		SubNode->PostPlacedNewNode();
		SubNode->AllocateDefaultPins();
		SubNode->AutowireNewNode(nullptr);
		SubNode->NodePosX = 0;
		SubNode->NodePosY = 0;
		Owner->SubNodes.Add(SubNode);
		Owner->OnSubNodeAdded(SubNode);
		Graph->NotifyGraphChanged();
		return SubNode;
	}

	bool ValidateNodeProperties(
		UObject* Target,
		const TSharedPtr<FJsonObject>& Params,
		FString& OutError){
		if (!Params.IsValid() || !Params->HasField(TEXT("properties")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Values = nullptr;
		if (!Params->TryGetObjectField(TEXT("properties"), Values)
			|| !Values
			|| !Values->IsValid()
			|| (*Values)->Values.Num() == 0)
		{
			OutError = TEXT("properties must be a non-empty object");
			return false;
		}
		if (!Target)
		{
			OutError = TEXT("The node class has no default object");
			return false;
		}
		return FUnrealMCPUtils::PatchEditableObjectProperties(Target, *Values, OutError, nullptr, true);
	}

	bool ApplyNodeProperties(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node,
		const TSharedPtr<FJsonObject>& Params,
		FString& OutError){
		if (!Params.IsValid() || !Params->HasField(TEXT("properties")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Values = nullptr;
		if (!Params->TryGetObjectField(TEXT("properties"), Values)
			|| !Values
			|| !Values->IsValid()
			|| (*Values)->Values.Num() == 0)
		{
			OutError = TEXT("properties must be a non-empty object");
			return false;
		}
		if (!Tree || !Node || !Node->NodeInstance)
		{
			OutError = TEXT("The node has no editable instance");
			return false;
		}
		TArray<FString> Applied;
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Node->NodeInstance, *Values, OutError, &Applied))
		{
			return false;
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		if (Graph && Node->NodeInstance->IsA<UBTTask_RunBehavior>())
		{
			Graph->Initialize();
		}
		return true;
	}

	bool ApplyInnerDecoratorProperties(
		UBehaviorTree* Tree,
		UBehaviorTreeDecoratorGraphNode_Decorator* Inner,
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutError){
		if (!Spec.IsValid() || !Spec->HasField(TEXT("properties")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Values = nullptr;
		if (!Spec->TryGetObjectField(TEXT("properties"), Values)
			|| !Values
			|| !Values->IsValid()
			|| (*Values)->Values.Num() == 0)
		{
			OutError = TEXT("properties must be a non-empty object");
			return false;
		}
		if (!Tree || !Inner || !Inner->NodeInstance)
		{
			OutError = TEXT("The inner decorator has no editable instance");
			return false;
		}
		TArray<FString> Applied;
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Inner->NodeInstance, *Values, OutError, &Applied))
		{
			return false;
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Inner->NodeInstance))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		return true;
	}

	UBehaviorTreeDecoratorGraphNode_Decorator* CreateInnerDecorator(
		UEdGraph* BoundGraph,
		UClass* DecoratorClass,
		FString& OutError){
		const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
		if (!BoundGraph || !EditorClasses.DecoratorGraphNode)
		{
			OutError = TEXT("Failed to resolve the decorator graph class");
			return nullptr;
		}
		UBehaviorTreeDecoratorGraphNode_Decorator* Inner = static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(
			NewObject<UObject>(BoundGraph, EditorClasses.DecoratorGraphNode));
		if (!Inner)
		{
			OutError = TEXT("Failed to create the inner decorator");
			return nullptr;
		}
		Inner->ClassData = FGraphNodeClassData(DecoratorClass, FString());
		Inner->SetFlags(RF_Transactional);
		Inner->Rename(nullptr, BoundGraph, REN_NonTransactional);
		BoundGraph->AddNode(Inner, true);
		Inner->CreateNewGuid();
		Inner->PostPlacedNewNode();
		Inner->AllocateDefaultPins();
		if (!Inner->NodeInstance)
		{
			OutError = FString::Printf(
				TEXT("Failed to instantiate inner decorator '%s'"),
				DecoratorClass ? *DecoratorClass->GetPathName() : TEXT("<null>"));
			return nullptr;
		}
		return Inner;
	}

	UBehaviorTreeDecoratorGraphNode_Logic* CreateLogicNode(
		UEdGraph* BoundGraph,
		int32 LogicMode,
		FString& OutError){
		const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
		if (!BoundGraph || !EditorClasses.DecoratorGraphLogic)
		{
			OutError = TEXT("Failed to resolve the decorator logic class");
			return nullptr;
		}
		UBehaviorTreeDecoratorGraphNode_Logic* Logic = static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(
			NewObject<UObject>(BoundGraph, EditorClasses.DecoratorGraphLogic));
		if (!Logic)
		{
			OutError = TEXT("Failed to create the decorator logic node");
			return nullptr;
		}
		Logic->LogicMode = static_cast<EDecoratorLogicMode::Type>(LogicMode);
		Logic->SetFlags(RF_Transactional);
		Logic->Rename(nullptr, BoundGraph, REN_NonTransactional);
		BoundGraph->AddNode(Logic, true);
		Logic->CreateNewGuid();
		Logic->PostPlacedNewNode();
		Logic->AllocateDefaultPins();
		return Logic;
	}

	UBehaviorTreeDecoratorGraphNode_Logic* FindSink(UEdGraph* BoundGraph){
		if (!BoundGraph)
		{
			return nullptr;
		}
		UClass* LogicClass = Classes().DecoratorGraphLogic;
		for (UEdGraphNode* GraphNode : BoundGraph->Nodes)
		{
			if (GraphNode && LogicClass && GraphNode->IsA(LogicClass))
			{
				UBehaviorTreeDecoratorGraphNode_Logic* Logic =
					static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(GraphNode);
				if (static_cast<int32>(Logic->LogicMode.GetValue()) == LogicSink)
				{
					return Logic;
				}
			}
		}
		return nullptr;
	}

	bool LinkInnerNodes(
		UEdGraph* BoundGraph,
		UEdGraphNode* FromNode,
		UEdGraphPin* FromPin,
		UEdGraphNode* ToNode,
		UEdGraphPin* ToPin){
		if (!BoundGraph || !FromPin || !ToPin)
		{
			return false;
		}
		const UEdGraphSchema* Schema = BoundGraph->GetSchema();
		return Schema && Schema->TryCreateConnection(FromPin, ToPin);
	}

	int32 LogicModeFromString(const FString& Text){
		if (Text.Equals(TEXT("and"), ESearchCase::IgnoreCase)) return LogicAnd;
		if (Text.Equals(TEXT("or"), ESearchCase::IgnoreCase)) return LogicOr;
		if (Text.Equals(TEXT("not"), ESearchCase::IgnoreCase)) return LogicNot;
		return -1;
	}

	UBehaviorTreeDecoratorGraphNode_Logic* ResolveInnerLogic(
		UEdGraph* BoundGraph,
		const FString& GuidText,
		FString& OutError){
		if (!BoundGraph)
		{
			OutError = TEXT("The composite decorator has no inner graph");
			return nullptr;
		}
		TArray<UEdGraphNode*> Candidates;
		UEdGraphNode* Inner = FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(
			BoundGraph->Nodes, GuidText, Candidates, OutError);
		if (!Inner)
		{
			return nullptr;
		}
		UClass* LogicClass = Classes().DecoratorGraphLogic;
		if (!LogicClass || !Inner->IsA(LogicClass))
		{
			OutError = FString::Printf(TEXT("'%s' is not a decorator logic node"), *GuidText);
			return nullptr;
		}
		return static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(Inner);
	}

	void RemoveSubtree(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node,
		TArray<TSharedPtr<FJsonValue>>* OutRemoved){
		if (!Graph || !Node)
		{
			return;
		}
		TArray<UBehaviorTreeGraphNode*> Children;
		SortedChildren(Node, Children);
		for (UBehaviorTreeGraphNode* Child : Children)
		{
			RemoveSubtree(Graph, Child, OutRemoved);
		}
		TArray<UBehaviorTreeGraphNode*> NodeDecorators = Node->Decorators;
		for (UBehaviorTreeGraphNode* Decorator : NodeDecorators)
		{
			if (!Decorator)
			{
				continue;
			}
			if (Decorator->IsA(Classes().CompositeDecorator))
			{
				UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
					static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Decorator);
				if (CompositeDecorator->BoundGraph)
				{
					Graph->SubGraphs.Remove(CompositeDecorator->BoundGraph);
				}
			}
			Decorator->DestroyNode();
		}
		TArray<UBehaviorTreeGraphNode*> NodeServices = Node->Services;
		for (UBehaviorTreeGraphNode* Service : NodeServices)
		{
			if (Service)
			{
				Service->DestroyNode();
			}
		}
		if (Node->IsA(Classes().CompositeDecorator))
		{
			UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
				static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Node);
			if (CompositeDecorator->BoundGraph)
			{
				Graph->SubGraphs.Remove(CompositeDecorator->BoundGraph);
			}
		}
		if (OutRemoved)
		{
			OutRemoved->Add(MakeShared<FJsonValueString>(Node->NodeGuid.ToString()));
		}
		if (Graph->Nodes.Contains(Node))
		{
			UnlinkFromParent(Node);
			Graph->RemoveNode(Node, true);
		}
		Node->DestroyNode();
	}

	bool IsSelectorPropertyName(const UClass* Class, const FString& Name){
		if (!Class)
		{
			return false;
		}
		for (TFieldIterator<FStructProperty> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (It->Struct == FBlackboardKeySelector::StaticStruct()
				&& It->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	void StripNonWritable(UObject* Target, TSharedPtr<FJsonObject>& Properties);

	bool CopyEditableState(
		UBehaviorTree* Tree,
		UObject* Source,
		UObject* Dest,
		FString& OutError){
		if (!Source || !Dest)
		{
			OutError = TEXT("The source or destination instance is missing");
			return false;
		}
		TSharedPtr<FJsonObject> Properties;
		if (!FUnrealMCPUtils::EditableObjectToJson(Source, Properties, OutError))
		{
			return false;
		}
		StripNonWritable(Dest, Properties);
		if (Properties->Values.Num() > 0)
		{
			TArray<FString> Applied;
			if (!FUnrealMCPUtils::PatchEditableObjectProperties(Dest, Properties, OutError, &Applied))
			{
				return false;
			}
		}

		for (TFieldIterator<FStructProperty> SourceProperty(Source->GetClass(), EFieldIteratorFlags::IncludeSuper);
			SourceProperty;
			++SourceProperty)
		{
			if (SourceProperty->Struct != FBlackboardKeySelector::StaticStruct())
			{
				continue;
			}
			FStructProperty* DestProperty = FindFProperty<FStructProperty>(Dest->GetClass(), SourceProperty->GetFName());
			if (!DestProperty || DestProperty->Struct != FBlackboardKeySelector::StaticStruct())
			{
				continue;
			}
			const FBlackboardKeySelector* SourceSelector =
				SourceProperty->ContainerPtrToValuePtr<FBlackboardKeySelector>(Source);
			FBlackboardKeySelector* DestSelector =
				DestProperty->ContainerPtrToValuePtr<FBlackboardKeySelector>(Dest);
			DestSelector->SelectedKeyName = SourceSelector->SelectedKeyName;
			DestSelector->AllowedTypes.Reset();
			for (UBlackboardKeyType* SourceType : SourceSelector->AllowedTypes)
			{
				if (SourceType)
				{
					if (UBlackboardKeyType* NewType =
						DuplicateObject<UBlackboardKeyType>(SourceType, Dest))
					{
						DestSelector->AllowedTypes.Add(NewType);
					}
				}
			}
			if (SourceSelector->IsSet() && Tree && Tree->GetBlackboardAsset())
			{
				DestSelector->ResolveSelectedKey(*Tree->GetBlackboardAsset());
			}
			else
			{
				DestSelector->InvalidateResolvedKey();
			}
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Dest))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		return true;
	}

	UEdGraphPin* FindMappedPin(UEdGraphNode* DestNode, const UEdGraphPin* SourcePin){
		if (!DestNode || !SourcePin || !SourcePin->GetOwningNode())
		{
			return nullptr;
		}
		const TArray<UEdGraphPin*>& SourcePins = SourcePin->GetOwningNode()->Pins;
		const int32 PinIndex = SourcePins.IndexOfByKey(SourcePin);
		if (DestNode->Pins.IsValidIndex(PinIndex))
		{
			UEdGraphPin* Candidate = DestNode->Pins[PinIndex];
			if (Candidate
				&& Candidate->Direction == SourcePin->Direction
				&& Candidate->PinName == SourcePin->PinName)
			{
				return Candidate;
			}
		}
		int32 Occurrence = 0;
		for (UEdGraphPin* Pin : SourcePins)
		{
			if (!Pin)
			{
				continue;
			}
			if (Pin == SourcePin)
			{
				break;
			}
			if (Pin->Direction == SourcePin->Direction && Pin->PinName == SourcePin->PinName)
			{
				++Occurrence;
			}
		}
		int32 Seen = 0;
		for (UEdGraphPin* Pin : DestNode->Pins)
		{
			if (Pin && Pin->Direction == SourcePin->Direction && Pin->PinName == SourcePin->PinName)
			{
				if (Seen == Occurrence)
				{
					return Pin;
				}
				++Seen;
			}
		}
		return nullptr;
	}

	UEdGraphNode* CopyInnerNode(
		UEdGraph* DestGraph,
		UEdGraphNode* SourceNode,
		UBehaviorTree* Tree,
		FString& OutError){
		const FUnrealMCPBehaviorTreeEditorClasses& EditorClasses = Classes();
		if (EditorClasses.DecoratorGraphLogic && SourceNode->IsA(EditorClasses.DecoratorGraphLogic))
		{
			UBehaviorTreeDecoratorGraphNode_Logic* SourceLogic =
				static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(SourceNode);
			return CreateLogicNode(
				DestGraph, static_cast<int32>(SourceLogic->LogicMode.GetValue()), OutError);
		}
		if (EditorClasses.DecoratorGraphNode && SourceNode->IsA(EditorClasses.DecoratorGraphNode))
		{
			UBehaviorTreeDecoratorGraphNode_Decorator* SourceDecorator =
				static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(SourceNode);
			UClass* DecoratorClass = SourceDecorator->NodeInstance
				? SourceDecorator->NodeInstance->GetClass()
				: SourceDecorator->ClassData.GetClass(true);
			if (!DecoratorClass)
			{
				OutError = TEXT("Cannot resolve the inner decorator class");
				return nullptr;
			}
			UBehaviorTreeDecoratorGraphNode_Decorator* DestDecorator =
				CreateInnerDecorator(DestGraph, DecoratorClass, OutError);
			if (!DestDecorator)
			{
				return nullptr;
			}
			if (SourceDecorator->NodeInstance
				&& !CopyEditableState(
					Tree, SourceDecorator->NodeInstance, DestDecorator->NodeInstance, OutError))
			{
				return nullptr;
			}
			return DestDecorator;
		}
		OutError = TEXT("Unsupported node in the composite decorator graph");
		return nullptr;
	}

	bool CopyInnerGraph(
		UBehaviorTree* Tree,
		UEdGraph* SourceGraph,
		UEdGraph* DestGraph,
		FString& OutError){
		if (!SourceGraph || !DestGraph)
		{
			return true;
		}
		TMap<UEdGraphNode*, UEdGraphNode*> NodeMap;
		// The destination bound graph already has its own Sink; reuse it instead of
		// creating a second one while copying the source graph.
		UBehaviorTreeDecoratorGraphNode_Logic* SourceSink = FindSink(SourceGraph);
		UBehaviorTreeDecoratorGraphNode_Logic* DestSink = FindSink(DestGraph);
		if (SourceSink && DestSink)
		{
			NodeMap.Add(SourceSink, DestSink);
		}
		for (UEdGraphNode* SourceNode : SourceGraph->Nodes)
		{
			if (NodeMap.Contains(SourceNode))
			{
				continue;
			}
			UEdGraphNode* DestNode = CopyInnerNode(DestGraph, SourceNode, Tree, OutError);
			if (!DestNode)
			{
				return false;
			}
			NodeMap.Add(SourceNode, DestNode);
		}
		for (UEdGraphNode* SourceNode : SourceGraph->Nodes)
		{
			UEdGraphNode* DestNode = NodeMap.FindRef(SourceNode);
			if (!DestNode)
			{
				continue;
			}
			for (UEdGraphPin* SourcePin : SourceNode->Pins)
			{
				if (!SourcePin || SourcePin->Direction != EGPD_Output)
				{
					continue;
				}
				for (UEdGraphPin* LinkedPin : SourcePin->LinkedTo)
				{
					UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;
					UEdGraphNode* DestLinkedNode = NodeMap.FindRef(LinkedNode);
					if (!DestLinkedNode)
					{
						continue;
					}
					UEdGraphPin* DestFrom = FindMappedPin(DestNode, SourcePin);
					UEdGraphPin* DestTo = FindMappedPin(DestLinkedNode, LinkedPin);
					if (!DestFrom || !DestTo
						|| !LinkInnerNodes(DestGraph, DestNode, DestFrom, DestLinkedNode, DestTo))
					{
						OutError = TEXT("Failed to copy an inner decorator connection");
						return false;
					}
				}
			}
		}
		return true;
	}

	bool CopyCompositeDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraphNode_CompositeDecorator* Source,
		UBehaviorTreeGraphNode_CompositeDecorator* Dest,
		FString& OutError){
		if (!Source || !Dest)
		{
			OutError = TEXT("The composite decorator is missing");
			return false;
		}
		Dest->CompositeName = Source->CompositeName;
		Dest->bShowOperations = Source->bShowOperations;
		return CopyInnerGraph(Tree, Source->BoundGraph, Dest->BoundGraph, OutError);
	}

	UBehaviorTreeGraphNode* DuplicateSubtree(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Source,
		UBehaviorTreeGraphNode* DestParent,
		int32 ChildIndex,
		int32& OutNodes,
		int32& OutDecorators,
		int32& OutServices,
		UBehaviorTreeGraphNode** OutCreatedRoot,
		FString& OutError){
		UBTNode* SourceInstance = Cast<UBTNode>(Source ? Source->NodeInstance : nullptr);
		if (!SourceInstance)
		{
			OutError = TEXT("The source node has no behavior tree instance");
			return nullptr;
		}
		UClass* GraphNodeClass = GraphNodeClassFor(SourceInstance->GetClass(), OutError);
		if (!GraphNodeClass)
		{
			return nullptr;
		}
		UBehaviorTreeGraphNode* Dest = CreateGraphNode(
			Graph,
			SourceInstance->GetClass(),
			GraphNodeClass,
			DestParent->NodePosX + ChildX,
			DestParent->NodePosY + ChildIndex * ChildY,
			OutError);
		if (!Dest)
		{
			return nullptr;
		}
		if (OutCreatedRoot)
		{
			*OutCreatedRoot = Dest;
		}
		++OutNodes;
		if (!CopyEditableState(Tree, SourceInstance, Dest->NodeInstance, OutError)
			|| !LinkChild(Graph, DestParent, Dest, OutError))
		{
			return nullptr;
		}

		for (UBehaviorTreeGraphNode* SourceDecorator : Source->Decorators)
		{
			if (!SourceDecorator)
			{
				continue;
			}
			if (SourceDecorator->IsA(Classes().CompositeDecorator))
			{
				UBehaviorTreeGraphNode* DestRaw = CreateSubNode(
					Graph, Dest, Classes().CompositeDecorator, nullptr, OutError);
				if (!DestRaw
					|| !CopyCompositeDecorator(
						Tree,
						static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(SourceDecorator),
						static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(DestRaw),
						OutError))
				{
					return nullptr;
				}
			}
			else
			{
				UBTNode* SourceDecoratorInstance = Cast<UBTNode>(SourceDecorator->NodeInstance);
				if (!SourceDecoratorInstance)
				{
					OutError = TEXT("Cannot resolve a decorator instance");
					return nullptr;
				}
				UBehaviorTreeGraphNode* DestRaw = CreateSubNode(
					Graph, Dest, Classes().Decorator, SourceDecoratorInstance->GetClass(), OutError);
				if (!DestRaw
					|| !CopyEditableState(
						Tree, SourceDecoratorInstance, DestRaw->NodeInstance, OutError))
				{
					return nullptr;
				}
			}
			++OutDecorators;
		}
		for (UBehaviorTreeGraphNode* SourceService : Source->Services)
		{
			UBTNode* SourceServiceInstance = Cast<UBTNode>(SourceService ? SourceService->NodeInstance : nullptr);
			if (!SourceServiceInstance)
			{
				OutError = TEXT("Cannot resolve a service instance");
				return nullptr;
			}
			UBehaviorTreeGraphNode* DestRaw = CreateSubNode(
				Graph, Dest, Classes().Service, SourceServiceInstance->GetClass(), OutError);
			if (!DestRaw
				|| !CopyEditableState(
					Tree, SourceServiceInstance, DestRaw->NodeInstance, OutError))
			{
				return nullptr;
			}
			++OutServices;
		}

		TArray<UBehaviorTreeGraphNode*> SourceChildren;
		SortedChildren(Source, SourceChildren);
		for (int32 ChildIndexValue = 0; ChildIndexValue < SourceChildren.Num(); ++ChildIndexValue)
		{
			if (!DuplicateSubtree(
				Tree,
				Graph,
				SourceChildren[ChildIndexValue],
				Dest,
				ChildIndexValue,
				OutNodes,
				OutDecorators,
				OutServices,
				nullptr,
				OutError))
			{
				return nullptr;
			}
		}
		return Dest;
	}

	TSharedPtr<FJsonValue> BlackboardValueJson(
		const UBlackboardComponent* Component,
		const FBlackboardEntry* Entry,
		FString& OutAlias){
		OutAlias.Reset();
		if (!Component || !Entry || !Entry->KeyType)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> TypeInfo = FUnrealMCPUtils::DescribeBlackboardKeyType(Entry->KeyType);
		OutAlias = TypeInfo->GetStringField(TEXT("type"));
		const FName KeyName = Entry->EntryName;
		if (OutAlias == TEXT("bool"))
		{
			return MakeShared<FJsonValueBoolean>(Component->GetValueAsBool(KeyName));
		}
		if (OutAlias == TEXT("int"))
		{
			return MakeShared<FJsonValueNumber>(Component->GetValueAsInt(KeyName));
		}
		if (OutAlias == TEXT("float"))
		{
			return MakeShared<FJsonValueNumber>(Component->GetValueAsFloat(KeyName));
		}
		if (OutAlias == TEXT("string"))
		{
			return MakeShared<FJsonValueString>(Component->GetValueAsString(KeyName));
		}
		if (OutAlias == TEXT("name"))
		{
			return MakeShared<FJsonValueString>(Component->GetValueAsName(KeyName).ToString());
		}
		if (OutAlias == TEXT("vector"))
		{
			const FVector Value = Component->GetValueAsVector(KeyName);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("x"), Value.X);
			Json->SetNumberField(TEXT("y"), Value.Y);
			Json->SetNumberField(TEXT("z"), Value.Z);
			return MakeShared<FJsonValueObject>(Json);
		}
		if (OutAlias == TEXT("rotator"))
		{
			const FRotator Value = Component->GetValueAsRotator(KeyName);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("pitch"), Value.Pitch);
			Json->SetNumberField(TEXT("yaw"), Value.Yaw);
			Json->SetNumberField(TEXT("roll"), Value.Roll);
			return MakeShared<FJsonValueObject>(Json);
		}
		if (OutAlias == TEXT("object"))
		{
			const UObject* Value = Component->GetValueAsObject(KeyName);
			return MakeShared<FJsonValueString>(Value ? Value->GetPathName() : FString());
		}
		if (OutAlias == TEXT("class"))
		{
			const UClass* Value = Component->GetValueAsClass(KeyName);
			return MakeShared<FJsonValueString>(Value ? Value->GetPathName() : FString());
		}
		if (OutAlias == TEXT("enum"))
		{
			return MakeShared<FJsonValueNumber>(Component->GetValueAsEnum(KeyName));
		}
		if (OutAlias == TEXT("native_enum"))
		{
			return MakeShared<FJsonValueNumber>(static_cast<int32>(
				Component->GetValue<UBlackboardKeyType_NativeEnum>(KeyName)));
		}
		return nullptr;
	}

	bool ApplyBlackboardKeys(
		UBehaviorTree* Tree,
		UObject* Instance,
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutCode,
		FString& OutError){
		if (!Spec.IsValid() || !Spec->HasField(TEXT("blackboard_keys")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Keys = nullptr;
		if (!Spec->TryGetObjectField(TEXT("blackboard_keys"), Keys) || !Keys || !Keys->IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("blackboard_keys must be an object");
			return false;
		}
		UBlackboardData* Blackboard = Tree ? Tree->GetBlackboardAsset() : nullptr;
		if (!Instance)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("The node has no editable instance");
			return false;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Keys)->Values)
		{
			FStructProperty* SelectorProperty = nullptr;
			for (TFieldIterator<FStructProperty> It(Instance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				if (It->Struct == FBlackboardKeySelector::StaticStruct()
					&& It->GetName().Equals(Pair.Key, ESearchCase::IgnoreCase))
				{
					SelectorProperty = *It;
					break;
				}
			}
			if (!SelectorProperty)
			{
				OutCode = TEXT("SelectorNotFound");
				OutError = FString::Printf(TEXT("'%s' is not a blackboard selector on this node"), *Pair.Key);
				return false;
			}
			const FString KeyName = Pair.Value.IsValid() ? Pair.Value->AsString() : FString();
			FBlackboardKeySelector* Selector =
				SelectorProperty->ContainerPtrToValuePtr<FBlackboardKeySelector>(Instance);
			if (KeyName.IsEmpty())
			{
				Selector->SelectedKeyName = NAME_None;
				Selector->InvalidateResolvedKey();
				continue;
			}
			if (!Blackboard)
			{
				OutCode = TEXT("NoBlackboard");
				OutError = TEXT("The behavior tree has no blackboard");
				return false;
			}
			const FBlackboard::FKey KeyID = Blackboard->GetKeyID(FName(*KeyName));
			if (KeyID == FBlackboard::InvalidKey)
			{
				OutCode = TEXT("BlackboardKeyNotFound");
				OutError = FString::Printf(TEXT("Blackboard key '%s' not found"), *KeyName);
				return false;
			}
			const FBlackboardEntry* Entry = Blackboard->GetKey(KeyID);
			if (Selector->AllowedTypes.Num() > 0 && Entry && Entry->KeyType)
			{
				bool bAllowed = false;
				for (UBlackboardKeyType* AllowedType : Selector->AllowedTypes)
				{
					if (AllowedType && Entry->KeyType->IsAllowedByFilter(AllowedType))
					{
						bAllowed = true;
						break;
					}
				}
				if (!bAllowed)
				{
					OutCode = TEXT("KeyTypeMismatch");
					OutError = FString::Printf(TEXT("Blackboard key '%s' has a type this selector does not accept"), *KeyName);
					return false;
				}
			}
			Selector->SelectedKeyName = FName(*KeyName);
			Selector->ResolveSelectedKey(*Blackboard);
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Instance))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		return true;
	}

	FString LogicModeName(int32 Mode){
		if (Mode == LogicSink) return TEXT("sink");
		if (Mode == LogicAnd) return TEXT("and");
		if (Mode == LogicOr) return TEXT("or");
		if (Mode == LogicNot) return TEXT("not");
		return TEXT("unknown");
	}

	void StripNonWritable(UObject* Target, TSharedPtr<FJsonObject>& Properties){
		if (!Target || !Properties.IsValid())
		{
			return;
		}
		for (auto It = Properties->Values.CreateIterator(); It; ++It)
		{
			const FString& Key = It.Key();
			const bool bSelector = IsSelectorPropertyName(Target->GetClass(), Key);
			const bool bStructural = Key.Equals(TEXT("Decorators"), ESearchCase::IgnoreCase)
				|| Key.Equals(TEXT("Services"), ESearchCase::IgnoreCase)
				|| Key.Equals(TEXT("SubNodes"), ESearchCase::IgnoreCase);
			FProperty* WritableProperty = nullptr;
			for (TFieldIterator<FProperty> PropertyIt(Target->GetClass(), EFieldIteratorFlags::IncludeSuper);
				PropertyIt;
				++PropertyIt)
			{
				if (PropertyIt->GetName().Equals(Key, ESearchCase::IgnoreCase))
				{
					WritableProperty = *PropertyIt;
					break;
				}
			}
			const bool bWritable = WritableProperty
				&& WritableProperty->HasAnyPropertyFlags(CPF_Edit)
				&& !WritableProperty->HasAnyPropertyFlags(CPF_EditConst | CPF_Transient | CPF_Deprecated);
			if (bSelector || bStructural || !bWritable)
			{
				It.RemoveCurrent();
			}
		}
	}

	TSharedPtr<FJsonObject> WritableJson(UObject* Source){
		TSharedPtr<FJsonObject> Properties;
		FString Error;
		if (!Source || !FUnrealMCPUtils::EditableObjectToJson(Source, Properties, Error))
		{
			return nullptr;
		}
		StripNonWritable(Source, Properties);
		return Properties;
	}

	TSharedPtr<FJsonObject> SelectorKeysJson(UObject* Instance){
		TSharedPtr<FJsonObject> Keys = MakeShared<FJsonObject>();
		if (!Instance)
		{
			return Keys;
		}
		for (TFieldIterator<FStructProperty> It(Instance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (It->Struct != FBlackboardKeySelector::StaticStruct())
			{
				continue;
			}
			const FBlackboardKeySelector* Selector =
				It->ContainerPtrToValuePtr<FBlackboardKeySelector>(Instance);
			if (!Selector->SelectedKeyName.IsNone())
			{
				Keys->SetStringField(It->GetName(), Selector->SelectedKeyName.ToString());
			}
		}
		return Keys;
	}

	TArray<FString> NodeClassNames(
		UClass* BaseA,
		UClass* BaseB,
		UClass* BaseC,
		UClass* BaseD){
		TArray<FString> Names;
		// Suggestion candidates only; stop once the list is far beyond what error details show.
		constexpr int32 MaxCandidates = 200;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (Names.Num() >= MaxCandidates)
			{
				break;
			}
			UClass* Candidate = *It;
			if (!Candidate
				|| Candidate->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated)
				|| Candidate->HasMetaData(TEXT("HiddenNode")))
			{
				continue;
			}
			if (BaseA && Candidate->IsChildOf(BaseA))
			{
				Names.AddUnique(Candidate->GetName());
			}
			else if (BaseB && Candidate->IsChildOf(BaseB))
			{
				Names.AddUnique(Candidate->GetName());
			}
			else if (BaseC && Candidate->IsChildOf(BaseC))
			{
				Names.AddUnique(Candidate->GetName());
			}
			else if (BaseD && Candidate->IsChildOf(BaseD))
			{
				Names.AddUnique(Candidate->GetName());
			}
		}
		return Names;
	}

	TArray<FString> AllNodeClassNames(){
		return NodeClassNames(
			UBTCompositeNode::StaticClass(),
			UBTTaskNode::StaticClass(),
			UBTDecorator::StaticClass(),
			UBTService::StaticClass());
	}

extern const TArray<FString> NodeSpecKeys = {
		TEXT("class_name"),
		TEXT("class_path"),
		TEXT("properties"),
		TEXT("blackboard_keys"),
		TEXT("decorators"),
		TEXT("services"),
		TEXT("children"),
	};

extern const TArray<FString> DecoratorSpecKeys = {
		TEXT("class_name"),
		TEXT("class_path"),
		TEXT("properties"),
		TEXT("blackboard_keys"),
		TEXT("composite"),
		TEXT("negate"),
	};

extern const TArray<FString> ServiceSpecKeys = {
		TEXT("class_name"),
		TEXT("class_path"),
		TEXT("properties"),
		TEXT("blackboard_keys"),
	};

extern const TArray<FString> CompositeSpecKeys = {
		TEXT("name"),
		TEXT("show_operations"),
		TEXT("nodes"),
		TEXT("links"),
	};

extern const TArray<FString> CompositeNodeSpecKeys = {
		TEXT("kind"),
		TEXT("mode"),
		TEXT("id"),
		TEXT("class_name"),
		TEXT("class_path"),
		TEXT("properties"),
		TEXT("blackboard_keys"),
	};

extern const TArray<FString> CompositeLinkSpecKeys = {
		TEXT("from"),
		TEXT("from_pin"),
		TEXT("to"),
		TEXT("to_pin"),
	};

	bool ValidateSpecKeys(
		const TSharedPtr<FJsonObject>& Spec,
		const TCHAR* Role,
		const TArray<FString>& Allowed,
		FString& OutCode,
		FString& OutError){
		if (!Spec.IsValid())
		{
			return true;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Spec->Values)
		{
			if (Allowed.Contains(Pair.Key))
			{
				continue;
			}
			OutCode = TEXT("UnknownParameter");
			OutError = FString::Printf(
				TEXT("Unknown field '%s' in %s. Allowed: %s"),
				*Pair.Key,
				Role,
				*FString::Join(Allowed, TEXT(", ")));
			OutError += FUnrealMCPUtils::SuggestNames(Allowed, Pair.Key, 5);
			return false;
		}
		return true;
	}

	const TArray<FString>& PropertiesItemKeys(){
		static const TArray<FString> Keys = {TEXT("guid"), TEXT("properties")};
		return Keys;
	}

	const TArray<FString>& BlackboardKeyItemKeys(){
		static const TArray<FString> Keys = {TEXT("guid"), TEXT("field"), TEXT("key")};
		return Keys;
	}

	FUnrealMCPResult ValidateSpecKeysResult(
		const TSharedPtr<FJsonObject>& Spec,
		const TCHAR* Role,
		const TArray<FString>& Allowed){
		if (!Spec.IsValid())
		{
			return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Spec->Values)
		{
			if (Allowed.Contains(Pair.Key))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("kind"), Role);
			Details->SetStringField(TEXT("parameter"), Pair.Key);
			Details->SetStringField(TEXT("unknown"), Pair.Key);
			TArray<TSharedPtr<FJsonValue>> AllowedValues;
			for (const FString& Field : Allowed)
			{
				AllowedValues.Add(MakeShared<FJsonValueString>(Field));
			}
			Details->SetArrayField(TEXT("allowed"), AllowedValues);
			TArray<TSharedPtr<FJsonValue>> Suggestions;
			for (const FString& Suggestion : FUnrealMCPUtils::SuggestNameMatches(Allowed, Pair.Key))
			{
				Suggestions.Add(MakeShared<FJsonValueString>(Suggestion));
			}
			if (Suggestions.Num() > 0)
			{
				Details->SetArrayField(TEXT("suggestions"), Suggestions);
			}
			return FUnrealMCPResult::Error(
				TEXT("UnknownParameter"),
				FString::Printf(TEXT("Unknown field '%s' in %s"), *Pair.Key, Role),
				Details);
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	UClass* ResolveSpecClass(
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutError,
		UClass* BaseA,
		UClass* BaseB){
		if (!Spec.IsValid())
		{
			OutError = TEXT("spec must be an object");
			return nullptr;
		}
		FString ClassName = FUnrealMCPUtils::GetStringParam(Spec, TEXT("class_path")).TrimStartAndEnd();
		if (ClassName.IsEmpty())
		{
			ClassName = FUnrealMCPUtils::GetStringParam(Spec, TEXT("class_name")).TrimStartAndEnd();
		}
		if (ClassName.IsEmpty())
		{
			OutError = TEXT("class_name is required");
			return nullptr;
		}
		UClass* Resolved = FUnrealMCPUtils::ResolveClass(ClassName, OutError);
		if (!Resolved)
		{
			const TArray<FString> Names = (BaseA || BaseB)
				? NodeClassNames(BaseA, BaseB)
				: AllNodeClassNames();
			OutError += FUnrealMCPUtils::SuggestNames(Names, ClassName, 5);
		}
		return Resolved;
	}

	TSharedPtr<FJsonObject> ExportCompositeDecorator(
		const UBehaviorTreeGraphNode_CompositeDecorator* Composite){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Composite)
		{
			return Json;
		}
		Json->SetStringField(TEXT("name"), Composite->CompositeName);
		Json->SetBoolField(TEXT("show_operations"), Composite->bShowOperations != 0);
		TArray<UEdGraphNode*> Nodes;
		if (Composite->BoundGraph)
		{
			Nodes = Composite->BoundGraph->Nodes;
		}
		TMap<UEdGraphNode*, int32> Index;
		for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
		{
			if (Nodes[NodeIndex])
			{
				Index.Add(Nodes[NodeIndex], NodeIndex);
			}
		}
		UClass* LogicClass = Classes().DecoratorGraphLogic;
		UClass* DecoratorNodeClass = Classes().DecoratorGraphNode;
		TArray<TSharedPtr<FJsonValue>> NodeRows;
		for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
		{
			UEdGraphNode* InnerNode = Nodes[NodeIndex];
			if (!InnerNode)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("id"), NodeIndex);
			if (LogicClass && InnerNode->IsA(LogicClass))
			{
				UBehaviorTreeDecoratorGraphNode_Logic* Logic =
					static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(InnerNode);
				Row->SetStringField(TEXT("kind"), TEXT("logic"));
				Row->SetStringField(
					TEXT("mode"),
					LogicModeName(static_cast<int32>(Logic->LogicMode.GetValue())));
			}
			else if (DecoratorNodeClass && InnerNode->IsA(DecoratorNodeClass))
			{
				UBehaviorTreeDecoratorGraphNode_Decorator* InnerDecorator =
					static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(InnerNode);
				Row->SetStringField(TEXT("kind"), TEXT("decorator"));
				if (InnerDecorator->NodeInstance)
				{
					Row->SetStringField(TEXT("class_name"), InnerDecorator->NodeInstance->GetClass()->GetName());
					Row->SetStringField(TEXT("class_path"), InnerDecorator->NodeInstance->GetClass()->GetPathName());
					TSharedPtr<FJsonObject> Properties = WritableJson(InnerDecorator->NodeInstance);
					if (Properties.IsValid() && Properties->Values.Num() > 0)
					{
						Row->SetObjectField(TEXT("properties"), Properties);
					}
					TSharedPtr<FJsonObject> Keys =
						SelectorKeysJson(InnerDecorator->NodeInstance);
					if (Keys->Values.Num() > 0)
					{
						Row->SetObjectField(TEXT("blackboard_keys"), Keys);
					}
				}
			}
			else
			{
				Row->SetStringField(TEXT("kind"), TEXT("unknown"));
				Row->SetStringField(TEXT("class_name"), InnerNode->GetClass()->GetName());
			}
			NodeRows.Add(MakeShared<FJsonValueObject>(Row));
		}
		TArray<TSharedPtr<FJsonValue>> LinkRows;
		for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
		{
			UEdGraphNode* InnerNode = Nodes[NodeIndex];
			if (!InnerNode)
			{
				continue;
			}
			for (int32 PinIndex = 0; PinIndex < InnerNode->Pins.Num(); ++PinIndex)
			{
				UEdGraphPin* Pin = InnerNode->Pins[PinIndex];
				if (!Pin || Pin->Direction != EGPD_Output)
				{
					continue;
				}
				for (UEdGraphPin* LinkedPin : Pin->LinkedTo)
				{
					UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;
					const int32* TargetIndex = Index.Find(LinkedNode);
					if (!TargetIndex)
					{
						continue;
					}
					const int32 TargetPinIndex =
						LinkedNode->Pins.IndexOfByKey(LinkedPin);
					TSharedPtr<FJsonObject> Link = MakeShared<FJsonObject>();
					Link->SetNumberField(TEXT("from"), NodeIndex);
					Link->SetNumberField(TEXT("from_pin"), PinIndex);
					Link->SetNumberField(TEXT("to"), *TargetIndex);
					Link->SetNumberField(TEXT("to_pin"), TargetPinIndex);
					LinkRows.Add(MakeShared<FJsonValueObject>(Link));
				}
			}
		}
		Json->SetArrayField(TEXT("nodes"), NodeRows);
		Json->SetArrayField(TEXT("links"), LinkRows);
		return Json;
	}

	TSharedPtr<FJsonObject> ExportNode(
		UBehaviorTreeGraphNode* Node,
		bool bIncludeProperties,
		bool bIncludeDecorators,
		bool bIncludeServices){
		if (!Node || !Node->NodeInstance)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("class_name"), Node->NodeInstance->GetClass()->GetName());
		Json->SetStringField(TEXT("class_path"), Node->NodeInstance->GetClass()->GetPathName());
		if (bIncludeProperties)
		{
			TSharedPtr<FJsonObject> Properties = WritableJson(Node->NodeInstance);
			if (Properties.IsValid() && Properties->Values.Num() > 0)
			{
				Json->SetObjectField(TEXT("properties"), Properties);
			}
			TSharedPtr<FJsonObject> Keys = SelectorKeysJson(Node->NodeInstance);
			if (Keys->Values.Num() > 0)
			{
				Json->SetObjectField(TEXT("blackboard_keys"), Keys);
			}
		}
		if (bIncludeDecorators)
		{
			TArray<TSharedPtr<FJsonValue>> Decorators;
			for (UBehaviorTreeGraphNode* Decorator : Node->Decorators)
			{
				if (!Decorator)
				{
					continue;
				}
				TSharedPtr<FJsonObject> DecoratorJson = MakeShared<FJsonObject>();
				if (Decorator->IsA(Classes().CompositeDecorator))
				{
					DecoratorJson->SetObjectField(
						TEXT("composite"),
						ExportCompositeDecorator(
							static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Decorator)));
				}
				else if (Decorator->NodeInstance)
				{
					DecoratorJson->SetStringField(TEXT("class_name"), Decorator->NodeInstance->GetClass()->GetName());
					DecoratorJson->SetStringField(TEXT("class_path"), Decorator->NodeInstance->GetClass()->GetPathName());
					if (bIncludeProperties)
					{
						TSharedPtr<FJsonObject> Properties =
							WritableJson(Decorator->NodeInstance);
						if (Properties.IsValid() && Properties->Values.Num() > 0)
						{
							DecoratorJson->SetObjectField(TEXT("properties"), Properties);
						}
						TSharedPtr<FJsonObject> Keys =
							SelectorKeysJson(Decorator->NodeInstance);
						if (Keys->Values.Num() > 0)
						{
							DecoratorJson->SetObjectField(TEXT("blackboard_keys"), Keys);
						}
					}
				}
				else
				{
					continue;
				}
				Decorators.Add(MakeShared<FJsonValueObject>(DecoratorJson));
			}
			Json->SetArrayField(TEXT("decorators"), Decorators);
		}
		if (bIncludeServices)
		{
			TArray<TSharedPtr<FJsonValue>> Services;
			for (UBehaviorTreeGraphNode* Service : Node->Services)
			{
				if (!Service || !Service->NodeInstance)
				{
					continue;
				}
				TSharedPtr<FJsonObject> ServiceJson = MakeShared<FJsonObject>();
				ServiceJson->SetStringField(TEXT("class_name"), Service->NodeInstance->GetClass()->GetName());
				ServiceJson->SetStringField(TEXT("class_path"), Service->NodeInstance->GetClass()->GetPathName());
				if (bIncludeProperties)
				{
					TSharedPtr<FJsonObject> Properties = WritableJson(Service->NodeInstance);
					if (Properties.IsValid() && Properties->Values.Num() > 0)
					{
						ServiceJson->SetObjectField(TEXT("properties"), Properties);
					}
				}
				Services.Add(MakeShared<FJsonValueObject>(ServiceJson));
			}
			Json->SetArrayField(TEXT("services"), Services);
		}
		TArray<UBehaviorTreeGraphNode*> Children;
		SortedChildren(Node, Children);
		TArray<TSharedPtr<FJsonValue>> ChildRows;
		for (UBehaviorTreeGraphNode* Child : Children)
		{
			TSharedPtr<FJsonObject> ChildJson = ExportNode(
				Child, bIncludeProperties, bIncludeDecorators, bIncludeServices);
			if (ChildJson.IsValid())
			{
				ChildRows.Add(MakeShared<FJsonValueObject>(ChildJson));
			}
		}
		Json->SetArrayField(TEXT("children"), ChildRows);
		return Json;
	}

	bool BuildCompositeDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		const TSharedPtr<FJsonObject>& DecoratorSpec,
		FString& OutCode,
		FString& OutError){
		const TSharedPtr<FJsonObject>* CompositeJson = nullptr;
		if (!DecoratorSpec.IsValid()
			|| !DecoratorSpec->TryGetObjectField(TEXT("composite"), CompositeJson)
			|| !CompositeJson
			|| !CompositeJson->IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("composite must be an object");
			return false;
		}
		UBehaviorTreeGraphNode* SubRaw = CreateSubNode(
			Graph, Owner, Classes().CompositeDecorator, nullptr, OutError);
		if (!SubRaw)
		{
			OutCode = TEXT("CreateFailed");
			return false;
		}
		UBehaviorTreeGraphNode_CompositeDecorator* Composite =
			static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(SubRaw);
		Composite->CompositeName = FUnrealMCPUtils::GetStringParam(*CompositeJson, TEXT("name"));
		Composite->bShowOperations =
			FUnrealMCPUtils::GetBoolParam(*CompositeJson, TEXT("show_operations"), true) ? 1 : 0;
		UEdGraph* BoundGraph = Composite->BoundGraph;
		UBehaviorTreeDecoratorGraphNode_Logic* Sink = FindSink(BoundGraph);
		const TArray<TSharedPtr<FJsonValue>>* NodeValues = nullptr;
		if (!(*CompositeJson)->TryGetArrayField(TEXT("nodes"), NodeValues) || !NodeValues || NodeValues->Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("composite.nodes must be a non-empty array");
			return false;
		}
		if (!BoundGraph || !Sink)
		{
			OutCode = TEXT("CreateFailed");
			OutError = TEXT("Failed to create the composite decorator graph");
			return false;
		}
		TMap<int32, UEdGraphNode*> Mapped;
		for (int32 SpecIndex = 0; SpecIndex < NodeValues->Num(); ++SpecIndex)
		{
			const TSharedPtr<FJsonObject> Spec =
				(*NodeValues)[SpecIndex].IsValid() ? (*NodeValues)[SpecIndex]->AsObject() : nullptr;
			if (!Spec.IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("each composite node must be an object");
				return false;
			}
			const int32 Id = FUnrealMCPUtils::GetIntParam(Spec, TEXT("id"), SpecIndex);
			const FString Kind = FUnrealMCPUtils::GetStringParam(Spec, TEXT("kind")).ToLower();
			if (Kind == TEXT("logic"))
			{
				const FString ModeText =
					FUnrealMCPUtils::GetStringParam(Spec, TEXT("mode")).ToLower();
				if (ModeText == TEXT("sink"))
				{
					Mapped.Add(Id, Sink);
					continue;
				}
				const int32 LogicMode = LogicModeFromString(ModeText);
				if (LogicMode < 0)
				{
					OutCode = TEXT("InvalidRequest");
					OutError = TEXT("logic mode must be sink, and, or, or not");
					return false;
				}
				UBehaviorTreeDecoratorGraphNode_Logic* Logic =
					CreateLogicNode(BoundGraph, LogicMode, OutError);
				if (!Logic)
				{
					OutCode = TEXT("CreateFailed");
					return false;
				}
				Mapped.Add(Id, Logic);
			}
			else if (Kind == TEXT("decorator"))
			{
				UClass* DecoratorClass = ResolveSpecClass(Spec, OutError, UBTDecorator::StaticClass());
				if (!DecoratorClass
					|| !DecoratorClass->IsChildOf(UBTDecorator::StaticClass())
					|| DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
				{
					OutCode = TEXT("NotDecorator");
					if (OutError.IsEmpty())
					{
						OutError = TEXT("composite decorator entries must use an instantiable UBTDecorator class");
					}
					return false;
				}
				UBehaviorTreeDecoratorGraphNode_Decorator* Inner =
					CreateInnerDecorator(BoundGraph, DecoratorClass, OutError);
				if (!Inner)
				{
					OutCode = TEXT("CreateFailed");
					return false;
				}
				if (!ApplyInnerDecoratorProperties(Tree, Inner, Spec, OutError))
				{
					OutCode = OutError.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
					return false;
				}
				if (!ApplyBlackboardKeys(Tree, Inner->NodeInstance, Spec, OutCode, OutError))
				{
					return false;
				}
				Mapped.Add(Id, Inner);
			}
			else
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("unsupported composite node kind '%s'"), *Kind);
				return false;
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* LinkValues = nullptr;
		if (!(*CompositeJson)->TryGetArrayField(TEXT("links"), LinkValues) || !LinkValues || LinkValues->Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("composite.links must be a non-empty array");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& LinkValue : *LinkValues)
		{
			const TSharedPtr<FJsonObject> Link = LinkValue.IsValid() ? LinkValue->AsObject() : nullptr;
			if (!Link.IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("each composite link must be an object");
				return false;
			}
			UEdGraphNode* FromNode = Mapped.FindRef(FUnrealMCPUtils::GetIntParam(Link, TEXT("from"), INDEX_NONE));
			UEdGraphNode* ToNode = Mapped.FindRef(FUnrealMCPUtils::GetIntParam(Link, TEXT("to"), INDEX_NONE));
			if (!FromNode || !ToNode)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("composite link references an unknown node id");
				return false;
			}
			const int32 FromPinIndex = FUnrealMCPUtils::GetIntParam(Link, TEXT("from_pin"), INDEX_NONE);
			const int32 ToPinIndex = FUnrealMCPUtils::GetIntParam(Link, TEXT("to_pin"), INDEX_NONE);
			UEdGraphPin* FromPin = FromNode->Pins.IsValidIndex(FromPinIndex) ? FromNode->Pins[FromPinIndex] : nullptr;
			UEdGraphPin* ToPin = ToNode->Pins.IsValidIndex(ToPinIndex) ? ToNode->Pins[ToPinIndex] : nullptr;
			if (!FromPin || !ToPin
				|| FromPin->Direction != EGPD_Output
				|| ToPin->Direction != EGPD_Input
				|| !LinkInnerNodes(BoundGraph, FromNode, FromPin, ToNode, ToPin))
			{
				OutCode = TEXT("ConnectionFailed");
				OutError = TEXT("Failed to create a composite decorator connection");
				return false;
			}
		}
		return true;
	}

	EUnrealMCPSubtreeWalk WalkSubtree(
		const UBehaviorTree* Root,
		const UBehaviorTree* Target,
		TSet<const UBehaviorTree*>& Visited,
		int32 Depth,
		TArray<FString>& Chain){
		if (!Root)
		{
			return EUnrealMCPSubtreeWalk::None;
		}
		if (Root == Target)
		{
			Chain.Add(Root->GetPathName());
			return EUnrealMCPSubtreeWalk::ReachesTarget;
		}
		if (Depth > 32 || Visited.Contains(Root))
		{
			Chain.Add(Root->GetPathName());
			return EUnrealMCPSubtreeWalk::Cycle;
		}
		Visited.Add(Root);
		Chain.Add(Root->GetPathName());
		TFunction<EUnrealMCPSubtreeWalk(const UBTCompositeNode*)> WalkComposite;
		WalkComposite = [&](const UBTCompositeNode* Node) -> EUnrealMCPSubtreeWalk
		{
			if (!Node)
			{
				return EUnrealMCPSubtreeWalk::None;
			}
			for (const FBTCompositeChild& Child : Node->Children)
			{
				if (Child.ChildTask)
				{
					if (const UBTTask_RunBehavior* Run = Cast<UBTTask_RunBehavior>(Child.ChildTask))
					{
						const EUnrealMCPSubtreeWalk Result = WalkSubtree(
							Run->GetSubtreeAsset(), Target, Visited, Depth + 1, Chain);
						if (Result != EUnrealMCPSubtreeWalk::None)
						{
							return Result;
						}
					}
				}
				else if (Child.ChildComposite)
				{
					const EUnrealMCPSubtreeWalk Result = WalkComposite(Child.ChildComposite);
					if (Result != EUnrealMCPSubtreeWalk::None)
					{
						return Result;
					}
				}
			}
			return EUnrealMCPSubtreeWalk::None;
		};
		const EUnrealMCPSubtreeWalk Result = WalkComposite(Root->RootNode);
		if (Result != EUnrealMCPSubtreeWalk::None)
		{
			return Result;
		}
		Chain.Pop();
		Visited.Remove(Root);
		return EUnrealMCPSubtreeWalk::None;
	}

	bool BuildNegatedDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		const TSharedPtr<FJsonObject>& DecoratorSpec,
		FString& OutCode,
		FString& OutError){
		UClass* DecoratorClass = ResolveSpecClass(DecoratorSpec, OutError, UBTDecorator::StaticClass());
		if (!DecoratorClass
			|| !DecoratorClass->IsChildOf(UBTDecorator::StaticClass())
			|| DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
		{
			OutCode = TEXT("NotDecorator");
			if (OutError.IsEmpty())
			{
				OutError = TEXT("negate requires an instantiable UBTDecorator class");
			}
			return false;
		}
		UBehaviorTreeGraphNode* SubRaw = CreateSubNode(
			Graph, Owner, Classes().CompositeDecorator, nullptr, OutError);
		if (!SubRaw)
		{
			OutCode = TEXT("CreateFailed");
			return false;
		}
		UBehaviorTreeGraphNode_CompositeDecorator* Composite =
			static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(SubRaw);
		Composite->CompositeName = FUnrealMCPUtils::GetStringParam(DecoratorSpec, TEXT("name"));
		UEdGraph* BoundGraph = Composite->BoundGraph;
		UBehaviorTreeDecoratorGraphNode_Logic* Sink = FindSink(BoundGraph);
		if (!BoundGraph || !Sink)
		{
			OutCode = TEXT("CreateFailed");
			OutError = TEXT("Failed to create the composite decorator graph");
			return false;
		}
		UBehaviorTreeDecoratorGraphNode_Decorator* Inner =
			CreateInnerDecorator(BoundGraph, DecoratorClass, OutError);
		UBehaviorTreeDecoratorGraphNode_Logic* NotNode =
			CreateLogicNode(BoundGraph, LogicNot, OutError);
		if (!Inner || !NotNode)
		{
			OutCode = TEXT("CreateFailed");
			return false;
		}
		if (!ApplyInnerDecoratorProperties(Tree, Inner, DecoratorSpec, OutError))
		{
			OutCode = OutError.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
			return false;
		}
		if (!ApplyBlackboardKeys(Tree, Inner->NodeInstance, DecoratorSpec, OutCode, OutError))
		{
			return false;
		}
		if (!LinkInnerNodes(BoundGraph, Inner, Inner->GetOutputPin(), NotNode, NotNode->GetInputPin(0))
			|| !LinkInnerNodes(BoundGraph, NotNode, NotNode->GetOutputPin(), Sink, Sink->GetInputPin(0)))
		{
			OutCode = TEXT("ConnectionFailed");
			OutError = TEXT("Failed to connect the negated decorator");
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> InnerNodeJson(UEdGraphNode* InnerNode){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("guid"), InnerNode ? InnerNode->NodeGuid.ToString() : FString());
		Row->SetStringField(TEXT("class"), InnerNode ? InnerNode->GetClass()->GetName() : FString());
		Row->SetStringField(
			TEXT("title"),
			InnerNode ? InnerNode->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
		UClass* DecoratorNodeClass = Classes().DecoratorGraphNode;
		if (InnerNode && DecoratorNodeClass && InnerNode->IsA(DecoratorNodeClass))
		{
			UBehaviorTreeDecoratorGraphNode_Decorator* InnerDecorator =
				static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(InnerNode);
			if (const UBTNode* Instance = Cast<UBTNode>(InnerDecorator->NodeInstance))
			{
				Row->SetStringField(TEXT("instance_class"), Instance->GetClass()->GetName());
			}
		}
		return Row;
	}

	UEdGraphPin* FindFreeInput(UEdGraphNode* Target, bool bAllowCreate){
		if (!Target)
		{
			return nullptr;
		}
		for (UEdGraphPin* Pin : Target->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && Pin->LinkedTo.Num() == 0)
			{
				return Pin;
			}
		}
		if (bAllowCreate)
		{
			return Target->CreatePin(EGPD_Input, TEXT("Transition"), TEXT("In"));
		}
		return nullptr;
	}

	bool RuntimeOwnerMatches(
		const AActor* Actor,
		const FString& OwnerFilter,
		const FString& ClassFilter){
		if (!Actor)
		{
			return false;
		}
		if (!OwnerFilter.IsEmpty()
			&& !Actor->GetName().Contains(OwnerFilter)
			&& !Actor->GetClass()->GetName().Contains(OwnerFilter)
			&& !Actor->GetPathName().Contains(OwnerFilter))
		{
			return false;
		}
		if (!ClassFilter.IsEmpty()
			&& !Actor->GetClass()->GetName().Contains(ClassFilter)
			&& !Actor->GetClass()->GetPathName().Contains(ClassFilter))
		{
			return false;
		}
		return true;
	}

	bool RuntimeTreeMatches(
		const UBehaviorTreeComponent* Component,
		const FString& TreeFilter){
		if (TreeFilter.IsEmpty())
		{
			return true;
		}
		if (!Component)
		{
			return false;
		}
		const UBehaviorTree* RootTree = Component->GetRootTree();
		const UBehaviorTree* CurrentTree = Component->GetCurrentTree();
		const FString RootTreePath = RootTree ? RootTree->GetPathName() : FString();
		const FString CurrentTreePath = CurrentTree ? CurrentTree->GetPathName() : FString();
		return RootTreePath.Contains(TreeFilter)
			|| CurrentTreePath.Contains(TreeFilter)
			|| (RootTree && RootTree->GetName().Contains(TreeFilter));
	}

	TSharedPtr<FJsonObject> RuntimeOwnerJson(const AActor* Actor){
		TSharedPtr<FJsonObject> Owner = MakeShared<FJsonObject>();
		if (Actor)
		{
			Owner->SetStringField(TEXT("name"), Actor->GetName());
			Owner->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
			Owner->SetStringField(TEXT("path"), Actor->GetPathName());
		}
		return Owner;
	}

	TSharedPtr<FJsonObject> RuntimeCandidateJson(
		const AActor* Actor,
		const UBehaviorTreeComponent* Component){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetObjectField(TEXT("owner"), RuntimeOwnerJson(Actor));
		Row->SetStringField(
			TEXT("component_class"), Component ? Component->GetClass()->GetPathName() : FString());
		Row->SetStringField(
			TEXT("tree"), Component && Component->GetCurrentTree()
				? Component->GetCurrentTree()->GetPathName() : FString());
		Row->SetBoolField(TEXT("running"), Component && Component->IsRunning());
		return Row;
	}

	bool ReadJsonNumber(
		const TSharedPtr<FJsonObject>& Source,
		const TCHAR* Field,
		double& OutValue){
		return Source.IsValid() && Source->TryGetNumberField(Field, OutValue);
	}

	FString JsonValueKind(const TSharedPtr<FJsonValue>& Value){
		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			return TEXT("null");
		}
		switch (Value->Type)
		{
		case EJson::Boolean:
			return TEXT("boolean");
		case EJson::Number:
			return TEXT("number");
		case EJson::String:
			return TEXT("string");
		case EJson::Array:
			return TEXT("array");
		case EJson::Object:
			return TEXT("object");
		default:
			return TEXT("unknown");
		}
	}

	UEnum* BlackboardEnumAsset(const UBlackboardKeyType* KeyType){
		if (!KeyType || !KeyType->GetClass())
		{
			return nullptr;
		}
		FObjectProperty* EnumProperty =
			CastField<FObjectProperty>(KeyType->GetClass()->FindPropertyByName(TEXT("EnumType")));
		return EnumProperty
			? Cast<UEnum>(EnumProperty->GetObjectPropertyValue_InContainer(KeyType))
			: nullptr;
	}

	UClass* BlackboardBaseClass(const UBlackboardKeyType* KeyType){
		if (!KeyType || !KeyType->GetClass())
		{
			return nullptr;
		}
		FClassProperty* BaseClassProperty =
			CastField<FClassProperty>(KeyType->GetClass()->FindPropertyByName(TEXT("BaseClass")));
		return BaseClassProperty
			? Cast<UClass>(BaseClassProperty->GetObjectPropertyValue_InContainer(KeyType))
			: nullptr;
	}

	bool ApplyRuntimeBlackboardValue(
		UBlackboardComponent* Component,
		const FBlackboardEntry* Entry,
		const FString& Alias,
		const TSharedPtr<FJsonValue>& Value,
		FString& OutError){
		OutError.Reset();
		const FName KeyName = Entry ? Entry->EntryName : NAME_None;
		if (!Component || !Entry)
		{
			OutError = TEXT("the blackboard entry is missing");
			return false;
		}

		if (Alias == TEXT("bool"))
		{
			if (!Value.IsValid() || Value->Type != EJson::Boolean)
			{
				OutError = TEXT("value must be a boolean");
				return false;
			}
			Component->SetValueAsBool(KeyName, Value->AsBool());
			return true;
		}
		if (Alias == TEXT("int"))
		{
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				OutError = TEXT("value must be a number");
				return false;
			}
			Component->SetValueAsInt(KeyName, FMath::RoundToInt(Value->AsNumber()));
			return true;
		}
		if (Alias == TEXT("float"))
		{
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				OutError = TEXT("value must be a number");
				return false;
			}
			Component->SetValueAsFloat(KeyName, static_cast<float>(Value->AsNumber()));
			return true;
		}
		if (Alias == TEXT("string"))
		{
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				OutError = TEXT("value must be a string");
				return false;
			}
			Component->SetValueAsString(KeyName, Value->AsString());
			return true;
		}
		if (Alias == TEXT("name"))
		{
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				OutError = TEXT("value must be a string");
				return false;
			}
			Component->SetValueAsName(KeyName, FName(*Value->AsString()));
			return true;
		}
		if (Alias == TEXT("vector"))
		{
			const TSharedPtr<FJsonObject> Object =
				Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
			double X = 0.0;
			double Y = 0.0;
			double Z = 0.0;
			if (!ReadJsonNumber(Object, TEXT("x"), X)
				|| !ReadJsonNumber(Object, TEXT("y"), Y)
				|| !ReadJsonNumber(Object, TEXT("z"), Z))
			{
				OutError = TEXT("value must be an object with numeric x, y, and z");
				return false;
			}
			Component->SetValueAsVector(KeyName, FVector(X, Y, Z));
			return true;
		}
		if (Alias == TEXT("rotator"))
		{
			const TSharedPtr<FJsonObject> Object =
				Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
			double Pitch = 0.0;
			double Yaw = 0.0;
			double Roll = 0.0;
			if (!ReadJsonNumber(Object, TEXT("pitch"), Pitch)
				|| !ReadJsonNumber(Object, TEXT("yaw"), Yaw)
				|| !ReadJsonNumber(Object, TEXT("roll"), Roll))
			{
				OutError = TEXT("value must be an object with numeric pitch, yaw, and roll");
				return false;
			}
			Component->SetValueAsRotator(KeyName, FRotator(Pitch, Yaw, Roll));
			return true;
		}
		if (Alias == TEXT("object"))
		{
			if (!Value.IsValid() || Value->Type != EJson::String || Value->AsString().IsEmpty())
			{
				OutError = TEXT("value must be a non-empty object path; pass clear=true to clear it");
				return false;
			}
			const FString Path = Value->AsString();
			UObject* Object = FindObject<UObject>(nullptr, *Path);
			if (!Object)
			{
				FString LoadError;
				Object = FUnrealMCPUtils::LoadAsset(Path, LoadError);
			}
			if (!Object)
			{
				OutError = FString::Printf(TEXT("object '%s' was not found"), *Path);
				return false;
			}
			if (const UClass* BaseClass = BlackboardBaseClass(Entry->KeyType))
			{
				if (!Object->IsA(BaseClass))
				{
					OutError = FString::Printf(
						TEXT("object '%s' is not a '%s'"), *Path, *BaseClass->GetPathName());
					return false;
				}
			}
			Component->SetValueAsObject(KeyName, Object);
			return true;
		}
		if (Alias == TEXT("class"))
		{
			if (!Value.IsValid() || Value->Type != EJson::String || Value->AsString().IsEmpty())
			{
				OutError = TEXT("value must be a non-empty class path; pass clear=true to clear it");
				return false;
			}
			FString ResolveError;
			UClass* ClassValue = FUnrealMCPUtils::ResolveClass(Value->AsString(), ResolveError);
			if (!ClassValue)
			{
				OutError = ResolveError;
				return false;
			}
			if (const UClass* BaseClass = BlackboardBaseClass(Entry->KeyType))
			{
				if (!ClassValue->IsChildOf(BaseClass))
				{
					OutError = FString::Printf(
						TEXT("class '%s' is not a '%s'"), *Value->AsString(), *BaseClass->GetPathName());
					return false;
				}
			}
			Component->SetValueAsClass(KeyName, ClassValue);
			return true;
		}
		if (Alias == TEXT("enum") || Alias == TEXT("native_enum"))
		{
			int32 EnumValue = 0;
			if (Value.IsValid() && Value->Type == EJson::Number)
			{
				EnumValue = FMath::RoundToInt(Value->AsNumber());
			}
			else if (Value.IsValid() && Value->Type == EJson::String)
			{
				UEnum* EnumAsset = BlackboardEnumAsset(Entry->KeyType);
				if (!EnumAsset)
				{
					OutError = TEXT("this enum key accepts only a numeric value");
					return false;
				}
				const int64 Found = EnumAsset->GetValueByName(FName(*Value->AsString()));
				if (Found == INDEX_NONE)
				{
					OutError = FString::Printf(
						TEXT("'%s' is not a value of enum '%s'"),
						*Value->AsString(), *EnumAsset->GetPathName());
					return false;
				}
				EnumValue = static_cast<int32>(Found);
			}
			else
			{
				OutError = TEXT("value must be a number or an enum value name");
				return false;
			}
			if (EnumValue < 0 || EnumValue > 255)
			{
				OutError = TEXT("enum value must be between 0 and 255");
				return false;
			}
			if (UEnum* EnumAsset = BlackboardEnumAsset(Entry->KeyType))
			{
				if (!EnumAsset->IsValidEnumValue(EnumValue))
				{
					OutError = FString::Printf(
						TEXT("%d is not a value of enum '%s'"), EnumValue, *EnumAsset->GetPathName());
					return false;
				}
			}
			if (Alias == TEXT("native_enum"))
			{
				if (!Component->SetValue<UBlackboardKeyType_NativeEnum>(
						KeyName, static_cast<uint8>(EnumValue)))
				{
					OutError = TEXT("the native enum key rejected the value");
					return false;
				}
			}
			else
			{
				Component->SetValueAsEnum(KeyName, static_cast<uint8>(EnumValue));
			}
			return true;
		}

		OutError = FString::Printf(TEXT("blackboard key type '%s' is not writeable"), *Alias);
		return false;
	}
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("set_blackboard")) return HandleSetBlackboard(Params);
	if (Method == TEXT("list_node_classes")) return HandleListNodeClasses(Params);
	if (Method == TEXT("get_tree")) return HandleGetTree(Params);
	if (Method == TEXT("list_nodes")) return HandleListNodes(Params);
	if (Method == TEXT("get_node")) return HandleGetNode(Params);
	if (Method == TEXT("add_node")) return HandleAddNode(Params);
	if (Method == TEXT("remove_node")) return HandleRemoveNode(Params);
	if (Method == TEXT("move_node")) return HandleMoveNode(Params);
	if (Method == TEXT("set_node_property")) return HandleSetNodeProperty(Params);
	if (Method == TEXT("set_node_blackboard_key")) return HandleSetNodeBlackboardKey(Params);
	if (Method == TEXT("add_decorator")) return HandleAddDecorator(Params);
	if (Method == TEXT("add_service")) return HandleAddService(Params);
	if (Method == TEXT("add_composite_decorator")) return HandleAddCompositeDecorator(Params);
	if (Method == TEXT("add_inner_decorator")) return HandleAddInnerDecorator(Params);
	if (Method == TEXT("add_logic_node")) return HandleAddLogicNode(Params);
	if (Method == TEXT("set_composite_decorator")) return HandleSetCompositeDecorator(Params);
	if (Method == TEXT("validate")) return HandleValidate(Params);
	if (Method == TEXT("auto_arrange")) return HandleAutoArrange(Params);
	if (Method == TEXT("get_runtime")) return HandleGetRuntime(Params);
	if (Method == TEXT("duplicate_node")) return HandleDuplicateNode(Params);
	if (Method == TEXT("build")) return HandleBuild(Params);
	if (Method == TEXT("export")) return HandleExport(Params);
	if (Method == TEXT("set_node_properties_many")) return HandleSetNodePropertiesMany(Params);
	if (Method == TEXT("remove_auxiliary")) return HandleRemoveAuxiliary(Params);
	if (Method == TEXT("reorder_auxiliary")) return HandleReorderAuxiliary(Params);
	if (Method == TEXT("set_node_blackboard_keys_many")) return HandleSetNodeBlackboardKeysMany(Params);
	if (Method == TEXT("set_runtime_blackboard")) return HandleSetRuntimeBlackboard(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}










