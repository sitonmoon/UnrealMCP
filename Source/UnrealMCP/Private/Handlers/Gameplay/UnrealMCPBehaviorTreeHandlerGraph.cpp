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

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}

	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path")).TrimStartAndEnd();
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact behavior tree path is required"));
	}

	FString Error;
	UBlackboardData* Blackboard = nullptr;
	const FString BlackboardPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("blackboard")).TrimStartAndEnd();
	if (!BlackboardPath.IsEmpty())
	{
		Blackboard = FUnrealMCPUtils::LoadAssetOfClass<UBlackboardData>(BlackboardPath, Error);
		if (!Blackboard)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
	}

	UClass* RootCompositeClass = nullptr;
	const FString RootCompositeName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("root_composite"), TEXT("BTComposite_Selector")).TrimStartAndEnd();
	if (!RootCompositeName.IsEmpty())
	{
		RootCompositeClass = FUnrealMCPUtils::ResolveClass(RootCompositeName, Error);
		if (!RootCompositeClass)
		{
			return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(RootCompositeName, Error, _BehaviorTreeHandler::NodeClassNames(UBTCompositeNode::StaticClass()));
		}
		if (!RootCompositeClass->IsChildOf(UBTCompositeNode::StaticClass())
			|| RootCompositeClass->HasAnyClassFlags(CLASS_Abstract))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidClass"),
				FString::Printf(TEXT("'%s' is not an instantiable composite node class"), *RootCompositeName));
		}
	}

	FString Code;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(Path, Parsed, Code, Error);
	if (!Package)
	{
		const FString MappedCode = Code == TEXT("AlreadyExists") ? TEXT("AssetExists") : Code;
		return FUnrealMCPResult::Error(MappedCode, Error);
	}

	UBehaviorTree* Tree = NewObject<UBehaviorTree>(
		Package, UBehaviorTree::StaticClass(), *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create the behavior tree asset"));
	}

	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Tree);
		return Ensured;
	}

	Root->BlackboardAsset = Blackboard;
	Tree->BlackboardAsset = Blackboard;

	FString RootGuid = Root->NodeGuid.ToString();
	if (RootCompositeClass)
	{
		FString GraphNodeError;
		UClass* GraphNodeClass = _BehaviorTreeHandler::GraphNodeClassFor(RootCompositeClass, GraphNodeError);
		if (!GraphNodeClass)
		{
			FUnrealMCPUtils::DiscardNewAsset(Tree);
			return FUnrealMCPResult::Error(TEXT("InvalidClass"), GraphNodeError);
		}
		UBehaviorTreeGraphNode* CompositeNode = _BehaviorTreeHandler::CreateGraphNode(
			Graph,
			RootCompositeClass,
			GraphNodeClass,
			Root->NodePosX + _BehaviorTreeHandler::ChildX,
			Root->NodePosY,
			GraphNodeError);
		if (!CompositeNode)
		{
			FUnrealMCPUtils::DiscardNewAsset(Tree);
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), GraphNodeError);
		}
		if (!_BehaviorTreeHandler::LinkChild(Graph, Root, CompositeNode, GraphNodeError))
		{
			FUnrealMCPUtils::DiscardNewAsset(Tree);
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), GraphNodeError);
		}
		RootGuid = Root->NodeGuid.ToString();
	}

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::ClearDebuggerFlags | _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	FUnrealMCPUtils::RegisterCreatedAsset(Tree);
	TSharedPtr<FJsonObject> Payload = _BehaviorTreeHandler::BuildInfo(Tree, Graph);
	Payload->SetBoolField(TEXT("created"), true);
	Payload->SetStringField(TEXT("root_guid"), RootGuid);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);

	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload, true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Tree);
	}
	return Saved;
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetBlackboard(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UBlackboardData* NewBlackboard = nullptr;
	const FString BlackboardPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("blackboard")).TrimStartAndEnd();
	if (!BlackboardPath.IsEmpty())
	{
		NewBlackboard = FUnrealMCPUtils::LoadAssetOfClass<UBlackboardData>(BlackboardPath, Error);
		if (!NewBlackboard)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
	}

	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		return Ensured;
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FString PreviousBlackboard =
		Tree->BlackboardAsset ? Tree->BlackboardAsset->GetPathName() : FString();
	Root->BlackboardAsset = NewBlackboard;
	Tree->BlackboardAsset = NewBlackboard;
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("blackboard"), NewBlackboard ? NewBlackboard->GetPathName() : FString());
	Payload->SetStringField(TEXT("previous_blackboard"), PreviousBlackboard);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	TArray<TSharedPtr<FJsonValue>> Unresolved = _BehaviorTreeHandler::UnresolvedSelectors(Tree, Graph);
	Payload->SetNumberField(TEXT("unresolved_count"), Unresolved.Num());
	Payload->SetArrayField(TEXT("unresolved_keys"), Unresolved);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddNode(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		return Ensured;
	}

	const FString ParentGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Parent = _BehaviorTreeHandler::ResolveNode(Graph, ParentGuid, Candidates, Error);
	if (!Parent)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, ParentGuid);
	}
	const bool bParentIsRoot = Parent->IsA(_BehaviorTreeHandler::Classes().Root);
	if (!bParentIsRoot && !Parent->IsA(_BehaviorTreeHandler::Classes().Composite))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"),
			FString::Printf(TEXT("Node '%s' cannot have children"), *Parent->NodeGuid.ToString()));
	}

	FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	if (ClassName.IsEmpty())
	{
		ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	}
	UClass* NodeClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!NodeClass)
	{
		return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(ClassName, Error, _BehaviorTreeHandler::NodeClassNames(UBTCompositeNode::StaticClass(), UBTTaskNode::StaticClass()));
	}
	if (NodeClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidClass"),
			FString::Printf(TEXT("'%s' is abstract"), *ClassName));
	}
	const bool bComposite = NodeClass->IsChildOf(UBTCompositeNode::StaticClass());
	const bool bTask = NodeClass->IsChildOf(UBTTaskNode::StaticClass());
	if (!bComposite && !bTask)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotGraphNode"),
			FString::Printf(
				TEXT("'%s' is not a composite or task; use add_decorator or add_service for auxiliary nodes"), *ClassName));
	}
	if (bParentIsRoot && !bComposite)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"),
			TEXT("The root can only lead to a composite node"));
	}

	FString GraphNodeError;
	UClass* GraphNodeClass = _BehaviorTreeHandler::GraphNodeClassFor(NodeClass, GraphNodeError);
	if (!GraphNodeClass)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), GraphNodeError);
	}

	TArray<UBehaviorTreeGraphNode*> Siblings;
	_BehaviorTreeHandler::SortedChildren(Parent, Siblings);
	if (bParentIsRoot && Siblings.Num() > 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"), TEXT("The root already has a child; use move_node to replace it"));
	}
	int32 InsertIndex = -1;
	FUnrealMCPResult InsertIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, InsertIndex, InsertIndexError))
	{
		return InsertIndexError;
	}
	if (InsertIndex < 0 || InsertIndex > Siblings.Num())
	{
		InsertIndex = Siblings.Num();
	}
	if (!_BehaviorTreeHandler::ValidateNodeProperties(NodeClass->GetDefaultObject(), Params, Error))
	{
		const FString PropertyCode = Error.Contains(TEXT("not found"))
			? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Graph->Modify();
	UBehaviorTreeGraphNode* NewNode = _BehaviorTreeHandler::CreateGraphNode(
		Graph,
		NodeClass,
		GraphNodeClass,
		Parent->NodePosX + _BehaviorTreeHandler::ChildX,
		Parent->NodePosY + InsertIndex * _BehaviorTreeHandler::ChildY,
		GraphNodeError);
	if (!NewNode)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), GraphNodeError);
	}
	if (!_BehaviorTreeHandler::LinkChild(Graph, Parent, NewNode, GraphNodeError))
	{
		Graph->RemoveNode(NewNode, true);
		NewNode->DestroyNode();
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), GraphNodeError);
	}
	if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, NewNode, Params, GraphNodeError))
	{
		_BehaviorTreeHandler::UnlinkFromParent(NewNode);
		Graph->RemoveNode(NewNode, true);
		NewNode->DestroyNode();
		const FString PropertyCode = GraphNodeError.Contains(TEXT("not found"))
			? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, GraphNodeError);
	}
	Siblings.Insert(NewNode, InsertIndex);
	_BehaviorTreeHandler::NormalizeChildren(Parent, Siblings);
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	const int32 VerifiedIndex = _BehaviorTreeHandler::ChildIndexOf(Parent, NewNode);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("node"), _BehaviorTreeHandler::DescribeNode(NewNode, Parent, VerifiedIndex, 0));
	Payload->SetStringField(TEXT("parent_guid"), Parent->NodeGuid.ToString());
	Payload->SetNumberField(TEXT("child_index"), VerifiedIndex);
	Payload->SetBoolField(TEXT("verified"), VerifiedIndex == InsertIndex);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (Node->IsA(_BehaviorTreeHandler::Classes().Root))
	{
		return FUnrealMCPResult::Error(TEXT("RootProtected"), TEXT("The behavior tree root node cannot be removed"));
	}
	if (Node->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Injected subtree nodes are regenerated from the subtree asset and cannot be edited"));
	}

	const bool bRecursive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("recursive"), false);
	TArray<UBehaviorTreeGraphNode*> Children;
	_BehaviorTreeHandler::SortedChildren(Node, Children);
	if (!bRecursive && Children.Num() > 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("child_count"), Children.Num());
		return FUnrealMCPResult::Error(
			TEXT("NodeHasChildren"),
			FString::Printf(TEXT("Node '%s' has %d children; pass recursive=true to remove the subtree"), *GuidText, Children.Num()),
			Details);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Removed;
	Graph->Modify();

	_BehaviorTreeHandler::RemoveSubtree(Graph, Node, &Removed);

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetArrayField(TEXT("removed"), Removed);
	Payload->SetNumberField(TEXT("removed_count"), Removed.Num());
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleMoveNode(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (Node->IsA(_BehaviorTreeHandler::Classes().Root))
	{
		return FUnrealMCPResult::Error(TEXT("RootProtected"), TEXT("The behavior tree root node cannot be moved"));
	}
	if (Node->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Injected subtree nodes are regenerated from the subtree asset and cannot be moved"));
	}
	if (_BehaviorTreeHandler::IsAuxKind(_BehaviorTreeHandler::NodeKind(Node)))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Decorators and services cannot be moved; remove and re-add them on the target node"));
	}
	UBehaviorTreeGraphNode* OldParent = _BehaviorTreeHandler::FindOwnerNode(Graph, Node);
	if (!OldParent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The node has no parent"));
	}

	UBehaviorTreeGraphNode* NewParent = OldParent;
	const FString NewParentGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_guid")).TrimStartAndEnd();
	if (!NewParentGuid.IsEmpty())
	{
		TArray<UEdGraphNode*> ParentCandidates;
		NewParent = _BehaviorTreeHandler::ResolveNode(Graph, NewParentGuid, ParentCandidates, Error);
		if (!NewParent)
		{
			return _BehaviorTreeHandler::NodeLookupError(Error, ParentCandidates, NewParentGuid);
		}
	}
	for (UBehaviorTreeGraphNode* Ancestor = NewParent; Ancestor; Ancestor = _BehaviorTreeHandler::FindOwnerNode(Graph, Ancestor))
	{
		if (Ancestor == Node)
		{
			return FUnrealMCPResult::Error(
				TEXT("CycleMove"), TEXT("Moving the node under itself or its descendant would create a cycle"));
		}
	}
	const bool bNewParentIsRoot = NewParent->IsA(_BehaviorTreeHandler::Classes().Root);
	if (!bNewParentIsRoot && !NewParent->IsA(_BehaviorTreeHandler::Classes().Composite))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The new parent cannot have children"));
	}
	if (bNewParentIsRoot && !Node->IsA(_BehaviorTreeHandler::Classes().Composite))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The root can only lead to a composite node"));
	}

	TArray<UBehaviorTreeGraphNode*> NewSiblings;
	_BehaviorTreeHandler::SortedChildren(NewParent, NewSiblings);
	NewSiblings.Remove(Node);
	if (bNewParentIsRoot && NewSiblings.Num() > 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"), TEXT("The root already has a child; remove it before moving another composite there"));
	}
	int32 InsertIndex = -1;
	FUnrealMCPResult InsertIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, InsertIndex, InsertIndexError))
	{
		return InsertIndexError;
	}
	if (InsertIndex < 0 || InsertIndex > NewSiblings.Num())
	{
		InsertIndex = NewSiblings.Num();
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Graph->Modify();
	_BehaviorTreeHandler::UnlinkFromParent(Node);
	if (!_BehaviorTreeHandler::LinkChild(Graph, NewParent, Node, Error))
	{
		_BehaviorTreeHandler::LinkChild(Graph, OldParent, Node, Error);
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), Error);
	}
	NewSiblings.Insert(Node, InsertIndex);
	_BehaviorTreeHandler::NormalizeChildren(NewParent, NewSiblings);
	if (OldParent != NewParent)
	{
		TArray<UBehaviorTreeGraphNode*> OldSiblings;
		_BehaviorTreeHandler::SortedChildren(OldParent, OldSiblings);
		OldSiblings.Remove(Node);
		_BehaviorTreeHandler::NormalizeChildren(OldParent, OldSiblings);
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	const int32 VerifiedIndex = _BehaviorTreeHandler::ChildIndexOf(NewParent, Node);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("node"), _BehaviorTreeHandler::DescribeNode(Node, NewParent, VerifiedIndex, 0));
	Payload->SetStringField(TEXT("parent_guid"), NewParent->NodeGuid.ToString());
	Payload->SetNumberField(TEXT("child_index"), VerifiedIndex);
	Payload->SetBoolField(TEXT("verified"), VerifiedIndex == InsertIndex);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetNodeProperty(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (Node->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Injected subtree nodes are regenerated from the subtree asset and cannot be edited"));
	}
	if (!Node->NodeInstance)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("The node has no editable instance (root and composite decorators are edited through dedicated tools)"));
	}

	const TSharedPtr<FJsonObject>* ValuesPtr = nullptr;
	if (!Params->TryGetObjectField(TEXT("properties"), ValuesPtr)
		|| !ValuesPtr
		|| !ValuesPtr->IsValid()
		|| (*ValuesPtr)->Values.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("properties must be a non-empty object"));
	}
	const TSharedPtr<FJsonObject> Values = *ValuesPtr;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Values->Values)
	{
		if (Pair.Key.Equals(TEXT("Decorators"), ESearchCase::IgnoreCase)
			|| Pair.Key.Equals(TEXT("Services"), ESearchCase::IgnoreCase)
			|| Pair.Key.Equals(TEXT("SubNodes"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("'%s' is edited through the decorator/service tools"), *Pair.Key));
		}
	}
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Node->NodeInstance, Values, Error, nullptr, true))
	{
		const FString ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(ErrorCode, Error);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<FString> Applied;
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Node->NodeInstance, Values, Error, &Applied))
	{
		const FString ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(ErrorCode, Error);
	}

	const bool bSubtree = Node->NodeInstance->IsA<UBTTask_RunBehavior>();
	bool bBehaviorAssetChanged = false;
	for (const FString& FieldName : Applied)
	{
		if (FieldName.Equals(TEXT("behaviorAsset"), ESearchCase::IgnoreCase))
		{
			bBehaviorAssetChanged = true;
		}
	}
	if (UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
	{
		BTNode->InitializeFromAsset(*Tree);
	}
	const bool bSubtreeRefreshed = bSubtree && bBehaviorAssetChanged;
	if (bSubtreeRefreshed)
	{
		Graph->Initialize();
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("node"), _BehaviorTreeHandler::DescribeNode(Node, nullptr, -1, 0));
	TArray<TSharedPtr<FJsonValue>> AppliedJson;
	for (const FString& FieldName : Applied)
	{
		AppliedJson.Add(MakeShared<FJsonValueString>(FieldName));
	}
	Payload->SetArrayField(TEXT("applied"), AppliedJson);
	Payload->SetBoolField(TEXT("subtree_refreshed"), bSubtreeRefreshed);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetNodeBlackboardKey(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (!Node->NodeInstance)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("The node has no blackboard selectors"));
	}

	const FString FieldName = FUnrealMCPUtils::GetStringParam(Params, TEXT("field")).TrimStartAndEnd();
	FStructProperty* SelectorProperty = nullptr;
	for (TFieldIterator<FStructProperty> It(Node->NodeInstance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (It->Struct == FBlackboardKeySelector::StaticStruct()
			&& It->GetName().Equals(FieldName, ESearchCase::IgnoreCase))
		{
			SelectorProperty = *It;
			break;
		}
	}
	if (!SelectorProperty)
	{
		TArray<FString> SelectorNames;
		for (TFieldIterator<FStructProperty> It(Node->NodeInstance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (It->Struct == FBlackboardKeySelector::StaticStruct())
			{
				SelectorNames.Add(It->GetName());
			}
		}
		SelectorNames.Sort();
		return FUnrealMCPResult::Error(
			TEXT("SelectorNotFound"),
			FString::Printf(TEXT("'%s' is not a blackboard selector on this node"), *FieldName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("selector"), FieldName, FUnrealMCPUtils::SuggestNameMatches(SelectorNames, FieldName)));
	}

	FBlackboardKeySelector* Selector = SelectorProperty->ContainerPtrToValuePtr<FBlackboardKeySelector>(Node->NodeInstance);
	const FString PreviousKey = Selector->SelectedKeyName.ToString();
	const FString KeyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("key")).TrimStartAndEnd();
	if (KeyName.IsEmpty())
	{
		if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		Selector->SelectedKeyName = NAME_None;
		Selector->InvalidateResolvedKey();
	}
	else
	{
		UBlackboardData* Blackboard = Tree->GetBlackboardAsset();
		if (!Blackboard)
		{
			return FUnrealMCPResult::Error(
				TEXT("NoBlackboard"),
				TEXT("The behavior tree has no blackboard; call set_blackboard first"));
		}
		const FBlackboard::FKey KeyID = Blackboard->GetKeyID(FName(*KeyName));
		if (KeyID == FBlackboard::InvalidKey)
		{
			TArray<FString> KeyNames;
			for (int32 KeyIndex = 0; KeyIndex < Blackboard->GetNumKeys(); ++KeyIndex)
			{
				const FBlackboardEntry* Entry = Blackboard->GetKey(static_cast<FBlackboard::FKey>(KeyIndex));
				if (Entry)
				{
					KeyNames.Add(Entry->EntryName.ToString());
				}
			}
			return FUnrealMCPResult::Error(
				TEXT("BlackboardKeyNotFound"),
				FString::Printf(TEXT("Blackboard key '%s' not found"), *KeyName),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("blackboard_key"), KeyName, FUnrealMCPUtils::SuggestNameMatches(KeyNames, KeyName)));
		}
		const FBlackboardEntry* Entry = Blackboard->GetKey(KeyID);
		if (Selector->AllowedTypes.Num() > 0 && Entry && Entry->KeyType)
		{
			bool bTypeAllowed = false;
			for (UBlackboardKeyType* AllowedType : Selector->AllowedTypes)
			{
				if (AllowedType && Entry->KeyType->IsAllowedByFilter(AllowedType))
				{
					bTypeAllowed = true;
					break;
				}
			}
			if (!bTypeAllowed)
			{
				TArray<TSharedPtr<FJsonValue>> AllowedNames;
				for (UBlackboardKeyType* AllowedType : Selector->AllowedTypes)
				{
					if (AllowedType)
					{
						AllowedNames.Add(MakeShared<FJsonValueString>(AllowedType->GetClass()->GetName()));
					}
				}
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("field"), FieldName);
				Details->SetStringField(TEXT("key"), KeyName);
				Details->SetStringField(TEXT("key_type"), Entry->KeyType->GetClass()->GetName());
				Details->SetArrayField(TEXT("allowed_types"), AllowedNames);
				return FUnrealMCPResult::Error(
					TEXT("KeyTypeMismatch"),
					FString::Printf(TEXT("Blackboard key '%s' has a type this selector does not accept"), *KeyName),
					Details);
			}
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		Selector->SelectedKeyName = FName(*KeyName);
		Selector->ResolveSelectedKey(*Blackboard);
	}

	if (UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
	{
		BTNode->InitializeFromAsset(*Tree);
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("field"), SelectorProperty->GetName());
	Payload->SetStringField(TEXT("key"), Selector->SelectedKeyName.ToString());
	Payload->SetNumberField(TEXT("key_id"), static_cast<int32>(Selector->GetSelectedKeyID()));
	Payload->SetStringField(TEXT("previous_key"), PreviousKey);
	Payload->SetBoolField(TEXT("resolved"), Selector->IsSet());
	Payload->SetObjectField(TEXT("node"), _BehaviorTreeHandler::DescribeNode(Node, nullptr, -1, 0));
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetNodeBlackboardKeysMany(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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

	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!Params->TryGetArrayField(TEXT("items"), Items) || !Items || Items->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("items must be a non-empty array"));
	}
	if (Items->Num() > 50)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyItems"), TEXT("items accepts at most 50 entries"));
	}

	struct FPreparedItem
	{
		FString Guid;
		FString Field;
		FString Key;
		FString PreviousKey;
		UBehaviorTreeGraphNode* Node = nullptr;
		FBlackboardKeySelector* Selector = nullptr;
		FName SelectorName;
		FUnrealMCPResult Result;
	};
	TArray<FPreparedItem> Prepared;
	Prepared.Reserve(Items->Num());
	TSet<FString> Targets;
	UBlackboardData* Blackboard = Tree->GetBlackboardAsset();

	for (const TSharedPtr<FJsonValue>& Value : *Items)
	{
		FPreparedItem Entry;
		const TSharedPtr<FJsonObject> Item = Value.IsValid() ? Value->AsObject() : nullptr;
		if (!Item.IsValid())
		{
			Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each item must be an object"));
			Prepared.Add(Entry);
			continue;
		}
		Entry.Guid = FUnrealMCPUtils::GetStringParam(Item, TEXT("guid"));
		Entry.Field = FUnrealMCPUtils::GetStringParam(Item, TEXT("field")).TrimStartAndEnd();
		Entry.Key = FUnrealMCPUtils::GetStringParam(Item, TEXT("key")).TrimStartAndEnd();
		const FUnrealMCPResult ItemResult = _BehaviorTreeHandler::ValidateSpecKeysResult(
			Item, TEXT("item"), _BehaviorTreeHandler::BlackboardKeyItemKeys());
		if (!ItemResult.bOk)
		{
			Entry.Result = ItemResult;
			Prepared.Add(Entry);
			continue;
		}

		TArray<UEdGraphNode*> Candidates;
		Entry.Node = _BehaviorTreeHandler::ResolveNode(Graph, Entry.Guid, Candidates, Error);
		if (!Entry.Node)
		{
			Entry.Result = _BehaviorTreeHandler::NodeLookupError(Error, Candidates, Entry.Guid);
		}
		else if (Entry.Node->bInjectedNode)
		{
			Entry.Result = FUnrealMCPResult::Error(
				TEXT("InjectedNode"), TEXT("Injected subtree nodes cannot be edited"));
		}
		else if (!Entry.Node->NodeInstance)
		{
			Entry.Result = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("The node has no blackboard selectors"));
		}
		if (!Entry.Result.bOk)
		{
			Prepared.Add(Entry);
			continue;
		}

		FStructProperty* SelectorProperty = nullptr;
		for (TFieldIterator<FStructProperty> It(
				Entry.Node->NodeInstance->GetClass(), EFieldIteratorFlags::IncludeSuper);
			It;
			++It)
		{
			if (It->Struct == FBlackboardKeySelector::StaticStruct()
				&& It->GetName().Equals(Entry.Field, ESearchCase::IgnoreCase))
			{
				SelectorProperty = *It;
				break;
			}
		}
		if (!SelectorProperty)
		{
			TArray<FString> SelectorNames;
			for (TFieldIterator<FStructProperty> It(
					Entry.Node->NodeInstance->GetClass(), EFieldIteratorFlags::IncludeSuper);
				It;
				++It)
			{
				if (It->Struct == FBlackboardKeySelector::StaticStruct())
				{
					SelectorNames.Add(It->GetName());
				}
			}
			SelectorNames.Sort();
			Entry.Result = FUnrealMCPResult::Error(
				TEXT("SelectorNotFound"),
				FString::Printf(TEXT("'%s' is not a blackboard selector on this node"), *Entry.Field),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("selector"), Entry.Field,
					FUnrealMCPUtils::SuggestNameMatches(SelectorNames, Entry.Field)));
		}
		else
		{
			Entry.SelectorName = SelectorProperty->GetFName();
			Entry.Selector =
				SelectorProperty->ContainerPtrToValuePtr<FBlackboardKeySelector>(Entry.Node->NodeInstance);
			Entry.PreviousKey = Entry.Selector->SelectedKeyName.ToString();
			const FString Target =
				Entry.Node->NodeGuid.ToString() + TEXT("|") + Entry.SelectorName.ToString();
			if (Targets.Contains(Target))
			{
				Entry.Result = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(
						TEXT("Selector '%s' on node '%s' appears more than once in items"),
						*Entry.SelectorName.ToString(), *Entry.Guid));
			}
			Targets.Add(Target);
		}

		if (Entry.Result.bOk && !Entry.Key.IsEmpty())
		{
			if (!Blackboard)
			{
				Entry.Result = FUnrealMCPResult::Error(
					TEXT("NoBlackboard"),
					TEXT("The behavior tree has no blackboard; call set_blackboard first"));
			}
			else
			{
				const FBlackboard::FKey KeyID = Blackboard->GetKeyID(FName(*Entry.Key));
				if (KeyID == FBlackboard::InvalidKey)
				{
					TArray<FString> KeyNames;
					for (int32 KeyIndex = 0; KeyIndex < Blackboard->GetNumKeys(); ++KeyIndex)
					{
						const FBlackboardEntry* KeyEntry =
							Blackboard->GetKey(static_cast<FBlackboard::FKey>(KeyIndex));
						if (KeyEntry)
						{
							KeyNames.Add(KeyEntry->EntryName.ToString());
						}
					}
					Entry.Result = FUnrealMCPResult::Error(
						TEXT("BlackboardKeyNotFound"),
						FString::Printf(TEXT("Blackboard key '%s' not found"), *Entry.Key),
						FUnrealMCPUtils::NotFoundDetails(
							TEXT("blackboard_key"), Entry.Key,
							FUnrealMCPUtils::SuggestNameMatches(KeyNames, Entry.Key)));
				}
				else
				{
					const FBlackboardEntry* KeyEntry = Blackboard->GetKey(KeyID);
					if (Entry.Selector->AllowedTypes.Num() > 0 && KeyEntry && KeyEntry->KeyType)
					{
						bool bTypeAllowed = false;
						for (UBlackboardKeyType* AllowedType : Entry.Selector->AllowedTypes)
						{
							if (AllowedType && KeyEntry->KeyType->IsAllowedByFilter(AllowedType))
							{
								bTypeAllowed = true;
								break;
							}
						}
						if (!bTypeAllowed)
						{
							TArray<TSharedPtr<FJsonValue>> AllowedNames;
							for (UBlackboardKeyType* AllowedType : Entry.Selector->AllowedTypes)
							{
								if (AllowedType)
								{
									AllowedNames.Add(MakeShared<FJsonValueString>(
										AllowedType->GetClass()->GetName()));
								}
							}
							TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
							Details->SetStringField(TEXT("field"), Entry.SelectorName.ToString());
							Details->SetStringField(TEXT("key"), Entry.Key);
							Details->SetStringField(
								TEXT("key_type"), KeyEntry->KeyType->GetClass()->GetName());
							Details->SetArrayField(TEXT("allowed_types"), AllowedNames);
							Entry.Result = FUnrealMCPResult::Error(
								TEXT("KeyTypeMismatch"),
								FString::Printf(
									TEXT("Blackboard key '%s' has a type this selector does not accept"),
									*Entry.Key),
								Details);
						}
					}
				}
			}
		}

		Prepared.Add(Entry);
	}

	bool bCheckedOut = false;
	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Succeeded = 0;
	int32 Failed = 0;
	for (int32 ItemIndex = 0; ItemIndex < Prepared.Num(); ++ItemIndex)
	{
		const FPreparedItem& Entry = Prepared[ItemIndex];
		if (!Entry.Result.bOk)
		{
			++Failed;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("index"), ItemIndex);
			Row->SetBoolField(TEXT("ok"), false);
			TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
			Input->SetStringField(TEXT("guid"), Entry.Guid);
			Input->SetStringField(TEXT("field"), Entry.Field);
			Input->SetStringField(TEXT("key"), Entry.Key);
			Row->SetObjectField(TEXT("input"), Input);
			TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
			ErrorJson->SetStringField(TEXT("code"), Entry.Result.ErrorCode);
			ErrorJson->SetStringField(TEXT("message"), Entry.Result.ErrorMessage);
			if (Entry.Result.Payload.IsValid())
			{
				ErrorJson->SetObjectField(TEXT("details"), Entry.Result.Payload);
			}
			Row->SetObjectField(TEXT("error"), ErrorJson);
			Results.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}

		if (!bCheckedOut)
		{
			if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
			{
				return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
			}
			Graph->Modify();
			bCheckedOut = true;
		}
		if (Entry.Key.IsEmpty())
		{
			Entry.Selector->SelectedKeyName = NAME_None;
			Entry.Selector->InvalidateResolvedKey();
		}
		else
		{
			Entry.Selector->SelectedKeyName = FName(*Entry.Key);
			Entry.Selector->ResolveSelectedKey(*Blackboard);
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Entry.Node->NodeInstance))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		++Succeeded;

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), ItemIndex);
		Row->SetBoolField(TEXT("ok"), true);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("guid"), Entry.Guid);
		Input->SetStringField(TEXT("field"), Entry.Field);
		Input->SetStringField(TEXT("key"), Entry.Key);
		Row->SetObjectField(TEXT("input"), Input);
		Row->SetStringField(TEXT("guid"), Entry.Node->NodeGuid.ToString());
		Row->SetStringField(TEXT("field"), Entry.SelectorName.ToString());
		Row->SetStringField(TEXT("key"), Entry.Selector->SelectedKeyName.ToString());
		Row->SetNumberField(TEXT("key_id"), static_cast<int32>(Entry.Selector->GetSelectedKeyID()));
		Row->SetStringField(TEXT("previous_key"), Entry.PreviousKey);
		Row->SetBoolField(TEXT("resolved"), Entry.Selector->IsSet());
		Results.Add(MakeShared<FJsonValueObject>(Row));
	}

	if (Succeeded > 0)
	{
		_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
		Tree->MarkPackageDirty();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0);
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetNumberField(TEXT("total"), Items->Num());
	Payload->SetNumberField(TEXT("count"), Items->Num());
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetNumberField(TEXT("succeeded"), Succeeded);
	Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Failed > 0);
	Payload->SetArrayField(TEXT("items"), Results);
	if (Failed == 0)
	{
		return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
	}
	const UPackage* Package = Tree->GetOutermost();
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : true);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddDecorator(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		return Ensured;
	}

	const FString OwnerGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("node_guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Owner = _BehaviorTreeHandler::ResolveNode(Graph, OwnerGuid, Candidates, Error);
	if (!Owner)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, OwnerGuid);
	}
	if (_BehaviorTreeHandler::IsAuxKind(_BehaviorTreeHandler::NodeKind(Owner)))
	{
		return FUnrealMCPResult::Error(
			TEXT("DecoratorNotAllowed"), TEXT("Decorators cannot be attached to decorator or service nodes"));
	}
	if (Owner->bInjectedNode)
	{
		return FUnrealMCPResult::Error(TEXT("InjectedNode"), TEXT("Injected subtree nodes cannot be edited"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	UClass* DecoratorClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!DecoratorClass)
	{
		return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(ClassName, Error, _BehaviorTreeHandler::NodeClassNames(UBTDecorator::StaticClass()));
	}
	if (!DecoratorClass->IsChildOf(UBTDecorator::StaticClass()) || DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotDecorator"),
			FString::Printf(TEXT("'%s' is not an instantiable UBTDecorator class"), *ClassName));
	}
	if (!_BehaviorTreeHandler::ValidateNodeProperties(DecoratorClass->GetDefaultObject(), Params, Error))
	{
		const FString PropertyCode = Error.Contains(TEXT("not found"))
			? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UBehaviorTreeGraphNode* SubNode = _BehaviorTreeHandler::CreateSubNode(
		Graph, Owner, _BehaviorTreeHandler::Classes().Decorator, DecoratorClass, Error);
	if (!SubNode)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, SubNode, Params, Error))
	{
		SubNode->DestroyNode();
		const FString PropertyCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, Error);
	}

	int32 DecoratorIndex = Owner->Decorators.IndexOfByKey(SubNode);
	int32 RequestedIndex = -1;
	FUnrealMCPResult RequestedIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, RequestedIndex, RequestedIndexError))
	{
		return RequestedIndexError;
	}
	if (RequestedIndex >= 0)
	{
		Owner->Decorators.Remove(SubNode);
		Owner->Decorators.Insert(SubNode, FMath::Clamp(RequestedIndex, 0, Owner->Decorators.Num()));
		DecoratorIndex = Owner->Decorators.IndexOfByKey(SubNode);
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("decorator"), _BehaviorTreeHandler::DescribeNode(SubNode, Owner, DecoratorIndex, 0));
	Payload->SetNumberField(TEXT("index"), DecoratorIndex);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddService(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		return Ensured;
	}

	const FString OwnerGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("node_guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Owner = _BehaviorTreeHandler::ResolveNode(Graph, OwnerGuid, Candidates, Error);
	if (!Owner)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, OwnerGuid);
	}
	if (Owner->IsA(_BehaviorTreeHandler::Classes().Root))
	{
		return FUnrealMCPResult::Error(
			TEXT("ServiceNotAllowed"), TEXT("The root node cannot own services; attach them to a composite or task"));
	}
	if (_BehaviorTreeHandler::IsAuxKind(_BehaviorTreeHandler::NodeKind(Owner)))
	{
		return FUnrealMCPResult::Error(
			TEXT("ServiceNotAllowed"), TEXT("Services cannot be attached to decorator or service nodes"));
	}
	if (Owner->bInjectedNode)
	{
		return FUnrealMCPResult::Error(TEXT("InjectedNode"), TEXT("Injected subtree nodes cannot be edited"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	UClass* ServiceClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!ServiceClass)
	{
		return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(ClassName, Error, _BehaviorTreeHandler::NodeClassNames(UBTService::StaticClass()));
	}
	if (!ServiceClass->IsChildOf(UBTService::StaticClass()) || ServiceClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotService"),
			FString::Printf(TEXT("'%s' is not an instantiable UBTService class"), *ClassName));
	}
	if (!_BehaviorTreeHandler::ValidateNodeProperties(ServiceClass->GetDefaultObject(), Params, Error))
	{
		const FString PropertyCode = Error.Contains(TEXT("not found"))
			? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UBehaviorTreeGraphNode* SubNode = _BehaviorTreeHandler::CreateSubNode(
		Graph, Owner, _BehaviorTreeHandler::Classes().Service, ServiceClass, Error);
	if (!SubNode)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, SubNode, Params, Error))
	{
		SubNode->DestroyNode();
		const FString PropertyCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(PropertyCode, Error);
	}

	int32 ServiceIndex = Owner->Services.IndexOfByKey(SubNode);
	int32 RequestedIndex = -1;
	FUnrealMCPResult RequestedIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, RequestedIndex, RequestedIndexError))
	{
		return RequestedIndexError;
	}
	if (RequestedIndex >= 0)
	{
		Owner->Services.Remove(SubNode);
		Owner->Services.Insert(SubNode, FMath::Clamp(RequestedIndex, 0, Owner->Services.Num()));
		ServiceIndex = Owner->Services.IndexOfByKey(SubNode);
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("service"), _BehaviorTreeHandler::DescribeNode(SubNode, Owner, 0, 0));
	Payload->SetNumberField(TEXT("index"), ServiceIndex);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddCompositeDecorator(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBehaviorTree* Tree = _BehaviorTreeHandler::LoadBT(Params, Code, Error);
	if (!Tree)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UBehaviorTreeGraph* Graph = nullptr;
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	bool bGraphCreated = false;
	const FUnrealMCPResult Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	if (!Ensured.bOk)
	{
		return Ensured;
	}

	const FString OwnerGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("node_guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Owner = _BehaviorTreeHandler::ResolveNode(Graph, OwnerGuid, Candidates, Error);
	if (!Owner)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, OwnerGuid);
	}
	if (_BehaviorTreeHandler::IsAuxKind(_BehaviorTreeHandler::NodeKind(Owner)) || Owner->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("DecoratorNotAllowed"), TEXT("Composite decorators cannot be attached to this node"));
	}

	const FString LogicText = FUnrealMCPUtils::GetStringParam(Params, TEXT("logic"), TEXT("and")).ToLower();
	const int32 LogicMode = _BehaviorTreeHandler::LogicModeFromString(LogicText);
	if (LogicMode != _BehaviorTreeHandler::LogicAnd && LogicMode != _BehaviorTreeHandler::LogicOr)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("logic must be and or or"));
	}

	const TArray<TSharedPtr<FJsonValue>>* DecoratorValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("decorators"), DecoratorValues)
		|| !DecoratorValues
		|| DecoratorValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("decorators must be a non-empty array"));
	}
	if (DecoratorValues->Num() > 16)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyItems"), TEXT("decorators accepts at most 16 entries"));
	}

	TArray<_BehaviorTreeHandler::FUnrealMCPCompositeDecoratorSpec> Specs;
	for (const TSharedPtr<FJsonValue>& DecoratorValue : *DecoratorValues)
	{
		const TSharedPtr<FJsonObject> DecoratorJson = DecoratorValue.IsValid() ? DecoratorValue->AsObject() : nullptr;
		if (!DecoratorJson.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each decorator must be an object"));
		}
		_BehaviorTreeHandler::FUnrealMCPCompositeDecoratorSpec Spec;
		const FString ClassName = FUnrealMCPUtils::GetStringParam(DecoratorJson, TEXT("class_name")).TrimStartAndEnd();
		Spec.Class = FUnrealMCPUtils::ResolveClass(ClassName, Error);
		if (!Spec.Class)
		{
			return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(ClassName, Error, _BehaviorTreeHandler::NodeClassNames(UBTDecorator::StaticClass()));
		}
		if (!Spec.Class->IsChildOf(UBTDecorator::StaticClass()) || Spec.Class->HasAnyClassFlags(CLASS_Abstract))
		{
			return FUnrealMCPResult::Error(
				TEXT("NotDecorator"),
				FString::Printf(TEXT("'%s' is not an instantiable UBTDecorator class"), *ClassName));
		}
		if (!_BehaviorTreeHandler::ValidateNodeProperties(
				Spec.Class->GetDefaultObject(), DecoratorJson, Error))
		{
			const FString PropertyCode = Error.Contains(TEXT("not found"))
				? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
			return FUnrealMCPResult::Error(PropertyCode, Error);
		}
		Spec.bNegate = FUnrealMCPUtils::GetBoolParam(DecoratorJson, TEXT("negate"), false);
		Spec.Json = DecoratorJson;
		Specs.Add(Spec);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UBehaviorTreeGraphNode* SubNode = _BehaviorTreeHandler::CreateSubNode(
		Graph, Owner, _BehaviorTreeHandler::Classes().CompositeDecorator, nullptr, Error);
	if (!SubNode)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
		static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(SubNode);
	CompositeDecorator->CompositeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	CompositeDecorator->bShowOperations =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("show_operations"), true) ? 1 : 0;

	int32 RequestedIndex = -1;
	FUnrealMCPResult RequestedIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, RequestedIndex, RequestedIndexError))
	{
		return RequestedIndexError;
	}
	if (RequestedIndex >= 0)
	{
		Owner->Decorators.Remove(SubNode);
		Owner->Decorators.Insert(SubNode, FMath::Clamp(RequestedIndex, 0, Owner->Decorators.Num()));
	}
	const int32 DecoratorIndex = Owner->Decorators.IndexOfByKey(SubNode);

	UEdGraph* BoundGraph = CompositeDecorator->BoundGraph;
	UBehaviorTreeDecoratorGraphNode_Logic* Sink = _BehaviorTreeHandler::FindSink(BoundGraph);
	if (!BoundGraph || !Sink)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create the composite decorator graph"));
	}
	if (Sink->GetInputPin(0) && Sink->GetInputPin(0)->LinkedTo.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("The composite decorator already has a root expression"));
	}

	TArray<UBehaviorTreeDecoratorGraphNode*> Sources;
	for (const _BehaviorTreeHandler::FUnrealMCPCompositeDecoratorSpec& Spec : Specs)
	{
		UBehaviorTreeDecoratorGraphNode_Decorator* Inner =
			_BehaviorTreeHandler::CreateInnerDecorator(BoundGraph, Spec.Class, Error);
		if (!Inner)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
		if (!_BehaviorTreeHandler::ApplyInnerDecoratorProperties(Tree, Inner, Spec.Json, Error))
		{
			const FString PropertyCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
			return FUnrealMCPResult::Error(PropertyCode, Error);
		}
		UBehaviorTreeDecoratorGraphNode* Source = Inner;
		if (Spec.bNegate)
		{
			UBehaviorTreeDecoratorGraphNode_Logic* NotNode =
				_BehaviorTreeHandler::CreateLogicNode(BoundGraph, _BehaviorTreeHandler::LogicNot, Error);
			if (!NotNode)
			{
				return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
			}
			if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Inner, Inner->GetOutputPin(), NotNode, NotNode->GetInputPin(0)))
			{
				return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to negate the inner decorator"));
			}
			Source = NotNode;
		}
		Sources.Add(Source);
	}

	if (Sources.Num() == 1)
	{
		if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Sources[0], Sources[0]->GetOutputPin(), Sink, Sink->GetInputPin(0)))
		{
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the inner decorator"));
		}
	}
	else
	{
		UBehaviorTreeDecoratorGraphNode_Logic* Logic =
			_BehaviorTreeHandler::CreateLogicNode(BoundGraph, LogicMode, Error);
		if (!Logic)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
		for (int32 SourceIndex = 0; SourceIndex < Sources.Num(); ++SourceIndex)
		{
			UEdGraphPin* TargetPin = Logic->GetInputPin(SourceIndex);
			if (!TargetPin)
			{
				TargetPin = Logic->CreatePin(EGPD_Input, TEXT("Transition"), TEXT("In"));
			}
			if (!_BehaviorTreeHandler::LinkInnerNodes(
				BoundGraph, Sources[SourceIndex], Sources[SourceIndex]->GetOutputPin(), Logic, TargetPin))
			{
				return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect an inner decorator"));
			}
		}
		if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Logic, Logic->GetOutputPin(), Sink, Sink->GetInputPin(0)))
		{
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the logic node"));
		}
	}

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TArray<TSharedPtr<FJsonValue>> InnerRows;
	for (UEdGraphNode* InnerNode : BoundGraph->Nodes)
	{
		InnerRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::InnerNodeJson(InnerNode)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("decorator"), _BehaviorTreeHandler::DescribeNode(SubNode, Owner, DecoratorIndex, 0));
	Payload->SetNumberField(TEXT("index"), DecoratorIndex);
	Payload->SetStringField(TEXT("logic"), LogicText);
	Payload->SetArrayField(TEXT("inner_nodes"), InnerRows);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddInnerDecorator(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (!Node->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotCompositeDecorator"), TEXT("guid must point at a composite decorator node"));
	}
	UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
		static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Node);
	UEdGraph* BoundGraph = CompositeDecorator->BoundGraph;
	UBehaviorTreeDecoratorGraphNode_Logic* Sink = _BehaviorTreeHandler::FindSink(BoundGraph);
	if (!BoundGraph || !Sink)
	{
		return FUnrealMCPResult::Error(TEXT("GraphMissing"), TEXT("The composite decorator has no inner graph"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	UClass* DecoratorClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!DecoratorClass)
	{
		return FUnrealMCPUtils::ClassNotFoundErrorForCandidates(ClassName, Error, _BehaviorTreeHandler::NodeClassNames(UBTDecorator::StaticClass()));
	}
	if (!DecoratorClass->IsChildOf(UBTDecorator::StaticClass()) || DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotDecorator"), FString::Printf(TEXT("'%s' is not an instantiable UBTDecorator class"), *ClassName));
	}

	UEdGraphNode* Target = Sink;
	const FString LogicGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("logic_guid")).TrimStartAndEnd();
	if (!LogicGuid.IsEmpty())
	{
		UBehaviorTreeDecoratorGraphNode_Logic* Logic = _BehaviorTreeHandler::ResolveInnerLogic(BoundGraph, LogicGuid, Error);
		if (!Logic)
		{
			return FUnrealMCPResult::Error(TEXT("NodeNotFound"), Error);
		}
		Target = Logic;
	}

	const bool bAllowCreatePin = Target != Sink;
	UEdGraphPin* TargetPin = _BehaviorTreeHandler::FindFreeInput(Target, bAllowCreatePin);
	if (!TargetPin)
	{
		return FUnrealMCPResult::Error(
			TEXT("NoFreeInput"),
			TEXT("The target has no free input; pass logic_guid of an AND/OR node or add one with add_logic_node"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UBehaviorTreeDecoratorGraphNode_Decorator* Inner =
		_BehaviorTreeHandler::CreateInnerDecorator(BoundGraph, DecoratorClass, Error);
	if (!Inner)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	UBehaviorTreeDecoratorGraphNode* Source = Inner;
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("negate"), false))
	{
		UBehaviorTreeDecoratorGraphNode_Logic* NotNode =
			_BehaviorTreeHandler::CreateLogicNode(BoundGraph, _BehaviorTreeHandler::LogicNot, Error);
		if (!NotNode)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
		if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Inner, Inner->GetOutputPin(), NotNode, NotNode->GetInputPin(0)))
		{
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to negate the inner decorator"));
		}
		Source = NotNode;
	}
	if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Source, Source->GetOutputPin(), Target, TargetPin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the inner decorator"));
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("inner_node"), _BehaviorTreeHandler::InnerNodeJson(Inner));
	Payload->SetStringField(TEXT("logic_guid"), Target == Sink ? FString() : Target->NodeGuid.ToString());
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAddLogicNode(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (!Node->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotCompositeDecorator"), TEXT("guid must point at a composite decorator node"));
	}
	UEdGraph* BoundGraph = static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Node)->BoundGraph;
	UBehaviorTreeDecoratorGraphNode_Logic* Sink = _BehaviorTreeHandler::FindSink(BoundGraph);
	if (!BoundGraph || !Sink)
	{
		return FUnrealMCPResult::Error(TEXT("GraphMissing"), TEXT("The composite decorator has no inner graph"));
	}

	const FString ModeText = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("and")).ToLower();
	const int32 LogicMode = _BehaviorTreeHandler::LogicModeFromString(ModeText);
	if (LogicMode != _BehaviorTreeHandler::LogicAnd
		&& LogicMode != _BehaviorTreeHandler::LogicOr
		&& LogicMode != _BehaviorTreeHandler::LogicNot)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode must be and, or, or not"));
	}

	UEdGraphNode* Target = Sink;
	const FString LogicGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("logic_guid")).TrimStartAndEnd();
	if (!LogicGuid.IsEmpty())
	{
		UBehaviorTreeDecoratorGraphNode_Logic* ParentLogic = _BehaviorTreeHandler::ResolveInnerLogic(BoundGraph, LogicGuid, Error);
		if (!ParentLogic)
		{
			return FUnrealMCPResult::Error(TEXT("NodeNotFound"), Error);
		}
		Target = ParentLogic;
	}
	const bool bAllowCreatePin = Target != Sink;
	UEdGraphPin* TargetPin = _BehaviorTreeHandler::FindFreeInput(Target, bAllowCreatePin);
	if (!TargetPin)
	{
		return FUnrealMCPResult::Error(
			TEXT("NoFreeInput"), TEXT("The target has no free input for the logic node"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UBehaviorTreeDecoratorGraphNode_Logic* Logic =
		_BehaviorTreeHandler::CreateLogicNode(BoundGraph, LogicMode, Error);
	if (!Logic)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
	}
	if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, Logic, Logic->GetOutputPin(), Target, TargetPin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the logic node"));
	}
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("inner_node"), _BehaviorTreeHandler::InnerNodeJson(Logic));
	Payload->SetStringField(TEXT("mode"), ModeText);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetCompositeDecorator(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (!Node->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotCompositeDecorator"), TEXT("guid must point at a composite decorator node"));
	}
	UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
		static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Node);

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (Params->HasField(TEXT("name")))
	{
		CompositeDecorator->CompositeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	}
	if (Params->HasField(TEXT("show_operations")))
	{
		CompositeDecorator->bShowOperations =
			FUnrealMCPUtils::GetBoolParam(Params, TEXT("show_operations"), true) ? 1 : 0;
	}

	const FString LogicText = FUnrealMCPUtils::GetStringParam(Params, TEXT("logic")).ToLower();
	if (!LogicText.IsEmpty())
	{
		const int32 LogicMode = _BehaviorTreeHandler::LogicModeFromString(LogicText);
		if (LogicMode != _BehaviorTreeHandler::LogicAnd && LogicMode != _BehaviorTreeHandler::LogicOr)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("logic must be and or or"));
		}
		UEdGraph* BoundGraph = CompositeDecorator->BoundGraph;
		UBehaviorTreeDecoratorGraphNode_Logic* Sink = _BehaviorTreeHandler::FindSink(BoundGraph);
		UEdGraphPin* SinkInput = Sink ? Sink->GetInputPin(0) : nullptr;
		if (!BoundGraph || !SinkInput || SinkInput->LinkedTo.Num() != 1)
		{
			return FUnrealMCPResult::Error(
				TEXT("LogicRebuildRequired"), TEXT("The composite decorator has no single root expression to replace"));
		}
		UEdGraphNode* RootNode = SinkInput->LinkedTo[0]->GetOwningNode();
		UClass* LogicClass = _BehaviorTreeHandler::Classes().DecoratorGraphLogic;
		if (!RootNode || !LogicClass || !RootNode->IsA(LogicClass))
		{
			return FUnrealMCPResult::Error(
				TEXT("LogicRebuildRequired"), TEXT("The composite decorator root is not an AND/OR node"));
		}
		UBehaviorTreeDecoratorGraphNode_Logic* OldLogic =
			static_cast<UBehaviorTreeDecoratorGraphNode_Logic*>(RootNode);
		TArray<UEdGraphPin*> OldInputs;
		for (UEdGraphPin* Pin : OldLogic->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input)
			{
				OldInputs.Add(Pin);
			}
		}
		if (OldInputs.Num() != 2)
		{
			return FUnrealMCPResult::Error(
				TEXT("LogicRebuildRequired"), TEXT("Only a two-input AND/OR root can be swapped in place"));
		}
		UBehaviorTreeDecoratorGraphNode_Logic* NewLogic =
			_BehaviorTreeHandler::CreateLogicNode(BoundGraph, LogicMode, Error);
		if (!NewLogic)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
		for (int32 InputIndex = 0; InputIndex < OldInputs.Num(); ++InputIndex)
		{
			if (OldInputs[InputIndex]->LinkedTo.Num() == 0)
			{
				continue;
			}
			UEdGraphPin* NewInput = NewLogic->GetInputPin(InputIndex);
			if (!NewInput)
			{
				NewInput = NewLogic->CreatePin(EGPD_Input, TEXT("Transition"), TEXT("In"));
			}
			UEdGraphPin* SourcePin = OldInputs[InputIndex]->LinkedTo[0];
			// The decorator graph schema refuses pins that already have links, so the old
			// connection must be broken before the replacement is created.
			SourcePin->BreakLinkTo(OldInputs[InputIndex]);
			if (!_BehaviorTreeHandler::LinkInnerNodes(
				BoundGraph,
				SourcePin->GetOwningNode(),
				SourcePin,
				NewLogic,
				NewInput))
			{
				return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to move an inner decorator connection"));
			}
		}
		SinkInput->BreakAllPinLinks();
		if (!_BehaviorTreeHandler::LinkInnerNodes(BoundGraph, NewLogic, NewLogic->GetOutputPin(), Sink, SinkInput))
		{
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the new logic node"));
		}
		OldLogic->BreakAllNodeLinks();
		BoundGraph->RemoveNode(OldLogic, true);
	}

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TArray<TSharedPtr<FJsonValue>> InnerRows;
	if (CompositeDecorator->BoundGraph)
	{
		for (UEdGraphNode* InnerNode : CompositeDecorator->BoundGraph->Nodes)
		{
			InnerRows.Add(MakeShared<FJsonValueObject>(_BehaviorTreeHandler::InnerNodeJson(InnerNode)));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetObjectField(TEXT("decorator"), _BehaviorTreeHandler::DescribeNode(Node, nullptr, -1, 0));
	Payload->SetStringField(TEXT("logic"), LogicText);
	Payload->SetArrayField(TEXT("inner_nodes"), InnerRows);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleRemoveAuxiliary(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	const FString Kind = _BehaviorTreeHandler::NodeKind(Node);
	if (!_BehaviorTreeHandler::IsAuxKind(Kind))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("kind"), Kind);
		Details->SetStringField(TEXT("requested"), GuidText);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Only decorators and services can be removed with remove_auxiliary"),
			Details);
	}
	if (Node->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Injected subtree nodes are regenerated from the subtree asset and cannot be edited"));
	}
	const _BehaviorTreeHandler::FUnrealMCPBehaviorTreeAuxOwner AuxOwner = _BehaviorTreeHandler::FindAuxOwner(Graph, Node);
	if (!AuxOwner.Owner || !AuxOwner.Entries || AuxOwner.Index == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("The auxiliary node is not attached to a graph node"));
	}
	if (AuxOwner.Owner->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Decorators and services on injected subtree nodes cannot be edited"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FString RemovedGuid = Node->NodeGuid.ToString();
	const FString RemovedClass = Node->NodeInstance
		? Node->NodeInstance->GetClass()->GetName()
		: Node->GetClass()->GetName();
	const FString RemovedTitle = Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
	const FString OwnerGuid = AuxOwner.Owner->NodeGuid.ToString();
	const FString OwnerKind = _BehaviorTreeHandler::NodeKind(AuxOwner.Owner);

	Graph->Modify();
	bool bCompositeGraphRemoved = false;
	if (Node->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
	{
		UBehaviorTreeGraphNode_CompositeDecorator* CompositeDecorator =
			static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Node);
		if (CompositeDecorator->BoundGraph)
		{
			Graph->SubGraphs.Remove(CompositeDecorator->BoundGraph);
			bCompositeGraphRemoved = true;
		}
	}
	AuxOwner.Entries->RemoveAt(AuxOwner.Index);
	if (Graph->Nodes.Contains(Node))
	{
		Graph->RemoveNode(Node, true);
	}
	Node->DestroyNode();

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Removed = MakeShared<FJsonObject>();
	Removed->SetStringField(TEXT("guid"), RemovedGuid);
	Removed->SetStringField(TEXT("kind"), Kind);
	Removed->SetStringField(TEXT("class"), RemovedClass);
	Removed->SetStringField(TEXT("title"), RemovedTitle);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("kind"), Kind);
	Payload->SetStringField(TEXT("owner_guid"), OwnerGuid);
	Payload->SetStringField(TEXT("owner_kind"), OwnerKind);
	Payload->SetObjectField(TEXT("removed"), Removed);
	Payload->SetBoolField(TEXT("composite_graph_removed"), bCompositeGraphRemoved);
	Payload->SetNumberField(TEXT("remaining"), AuxOwner.Entries->Num());
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleReorderAuxiliary(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BehaviorTreeHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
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
	if (!_BehaviorTreeHandler::IsAuxKind(_BehaviorTreeHandler::NodeKind(Node)))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("kind"), _BehaviorTreeHandler::NodeKind(Node));
		Details->SetStringField(TEXT("requested"), GuidText);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Only decorators and services can be reordered with reorder_auxiliary"),
			Details);
	}
	if (Node->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Injected subtree nodes are regenerated from the subtree asset and cannot be edited"));
	}
	const _BehaviorTreeHandler::FUnrealMCPBehaviorTreeAuxOwner AuxOwner = _BehaviorTreeHandler::FindAuxOwner(Graph, Node);
	if (!AuxOwner.Owner || !AuxOwner.Entries || AuxOwner.Index == INDEX_NONE)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("The auxiliary node is not attached to a graph node"));
	}
	if (AuxOwner.Owner->bInjectedNode)
	{
		return FUnrealMCPResult::Error(
			TEXT("InjectedNode"),
			TEXT("Decorators and services on injected subtree nodes cannot be edited"));
	}

	const int32 PreviousIndex = AuxOwner.Index;
	int32 RequestedIndex = -1;
	FUnrealMCPResult RequestedIndexError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("index"), -1, -1, MAX_int32, RequestedIndex, RequestedIndexError))
	{
		return RequestedIndexError;
	}
	if (RequestedIndex < 0)
	{
		RequestedIndex = AuxOwner.Entries->Num() - 1;
	}
	RequestedIndex = FMath::Clamp(RequestedIndex, 0, AuxOwner.Entries->Num() - 1);

	const FString Kind = _BehaviorTreeHandler::NodeKind(Node);
	const FString OwnerGuid = AuxOwner.Owner->NodeGuid.ToString();
	const FString OwnerKind = _BehaviorTreeHandler::NodeKind(AuxOwner.Owner);
	if (RequestedIndex == PreviousIndex)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Tree->GetPathName());
		Payload->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Payload->SetStringField(TEXT("kind"), Kind);
		Payload->SetStringField(TEXT("owner_guid"), OwnerGuid);
		Payload->SetStringField(TEXT("owner_kind"), OwnerKind);
		Payload->SetNumberField(TEXT("previous_index"), PreviousIndex);
		Payload->SetNumberField(TEXT("index"), PreviousIndex);
		Payload->SetBoolField(TEXT("changed"), false);
		Payload->SetBoolField(TEXT("verified"), true);
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Graph->Modify();
	AuxOwner.Entries->RemoveAt(PreviousIndex);
	AuxOwner.Entries->Insert(Node, RequestedIndex);
	const int32 VerifiedIndex = AuxOwner.Entries->IndexOfByKey(Node);

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Tree->MarkPackageDirty();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("kind"), Kind);
	Payload->SetStringField(TEXT("owner_guid"), OwnerGuid);
	Payload->SetStringField(TEXT("owner_kind"), OwnerKind);
	Payload->SetNumberField(TEXT("previous_index"), PreviousIndex);
	Payload->SetNumberField(TEXT("index"), RequestedIndex);
	Payload->SetBoolField(TEXT("changed"), true);
	Payload->SetBoolField(TEXT("verified"), VerifiedIndex == RequestedIndex);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}
