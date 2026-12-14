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

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleDuplicateNode(const TSharedPtr<FJsonObject>& Params) const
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

	const FString GuidText = FUnrealMCPUtils::GetStringParam(Params, TEXT("guid"));
	TArray<UEdGraphNode*> Candidates;
	UBehaviorTreeGraphNode* Source = _BehaviorTreeHandler::ResolveNode(Graph, GuidText, Candidates, Error);
	if (!Source)
	{
		return _BehaviorTreeHandler::NodeLookupError(Error, Candidates, GuidText);
	}
	if (Source->IsA(_BehaviorTreeHandler::Classes().Root))
	{
		return FUnrealMCPResult::Error(TEXT("RootProtected"), TEXT("The behavior tree root node cannot be duplicated"));
	}
	if (Source->bInjectedNode)
	{
		return FUnrealMCPResult::Error(TEXT("InjectedNode"), TEXT("Injected subtree nodes cannot be duplicated"));
	}
	if (!_BehaviorTreeHandler::IsTreeKind(_BehaviorTreeHandler::NodeKind(Source)))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("Only tree nodes can be duplicated"));
	}

	UBehaviorTreeGraphNode* DestParent = _BehaviorTreeHandler::FindOwnerNode(Graph, Source);
	const FString ParentGuid = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_guid")).TrimStartAndEnd();
	if (!ParentGuid.IsEmpty())
	{
		TArray<UEdGraphNode*> ParentCandidates;
		DestParent = _BehaviorTreeHandler::ResolveNode(Graph, ParentGuid, ParentCandidates, Error);
		if (!DestParent)
		{
			return _BehaviorTreeHandler::NodeLookupError(Error, ParentCandidates, ParentGuid);
		}
	}
	if (!DestParent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The node has no parent to duplicate under"));
	}
	const bool bParentIsRoot = DestParent->IsA(_BehaviorTreeHandler::Classes().Root);
	if (!bParentIsRoot && !DestParent->IsA(_BehaviorTreeHandler::Classes().Composite))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The destination parent cannot have children"));
	}
	UBTNode* SourceInstance = Cast<UBTNode>(Source->NodeInstance);
	if (!SourceInstance)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("The source node has no behavior tree instance"));
	}
	if (bParentIsRoot && !SourceInstance->IsA<UBTCompositeNode>())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParent"), TEXT("The root can only lead to a composite node"));
	}

	TArray<UBehaviorTreeGraphNode*> Siblings;
	_BehaviorTreeHandler::SortedChildren(DestParent, Siblings);
	if (bParentIsRoot && Siblings.Num() > 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"), TEXT("The root already has a child; move or remove it first"));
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

	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Graph->Modify();

	int32 NodesCreated = 0;
	int32 DecoratorsCreated = 0;
	int32 ServicesCreated = 0;
	UBehaviorTreeGraphNode* CreatedRoot = nullptr;
	UBehaviorTreeGraphNode* Dest = _BehaviorTreeHandler::DuplicateSubtree(
		Tree,
		Graph,
		Source,
		DestParent,
		InsertIndex,
		NodesCreated,
		DecoratorsCreated,
		ServicesCreated,
		&CreatedRoot,
		Error);
	if (!Dest)
	{
		if (CreatedRoot && Graph->Nodes.Contains(CreatedRoot))
		{
			_BehaviorTreeHandler::RemoveSubtree(Graph, CreatedRoot, nullptr);
			_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
		}
		const FString ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("ClassNotFound") : TEXT("InvalidRequest");
		return FUnrealMCPResult::Error(ErrorCode, Error);
	}

	Siblings.Insert(Dest, InsertIndex);
	_BehaviorTreeHandler::NormalizeChildren(DestParent, Siblings);
	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Graph->Initialize();
	Tree->MarkPackageDirty();

	const int32 VerifiedIndex = _BehaviorTreeHandler::ChildIndexOf(DestParent, Dest);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("source_guid"), Source->NodeGuid.ToString());
	Payload->SetStringField(TEXT("root_guid"), Dest->NodeGuid.ToString());
	Payload->SetStringField(TEXT("parent_guid"), DestParent->NodeGuid.ToString());
	Payload->SetNumberField(TEXT("child_index"), VerifiedIndex);
	Payload->SetBoolField(TEXT("verified"), VerifiedIndex == InsertIndex);
	Payload->SetNumberField(TEXT("nodes_created"), NodesCreated);
	Payload->SetNumberField(TEXT("decorators_created"), DecoratorsCreated);
	Payload->SetNumberField(TEXT("services_created"), ServicesCreated);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	Payload->SetObjectField(TEXT("node"), _BehaviorTreeHandler::DescribeNode(Dest, DestParent, VerifiedIndex, 0));
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleBuild(const TSharedPtr<FJsonObject>& Params) const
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

	const TArray<TSharedPtr<FJsonValue>>* NodeValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("nodes"), NodeValues) || !NodeValues || NodeValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("nodes must be a non-empty array"));
	}
	const bool bReplace = FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), false);

	// Validate the whole spec before touching the existing tree so a bad class or shape
	// cannot leave the asset empty after replace=true.
	FString ValidationCode = TEXT("InvalidRequest");
	FString ValidationError;
	int32 SpecCount = 0;
	TFunction<bool(const TArray<TSharedPtr<FJsonValue>>&, bool)> ValidateSpecs;
	ValidateSpecs = [&](const TArray<TSharedPtr<FJsonValue>>& Values, bool bParentIsRoot) -> bool
	{
		if (bParentIsRoot && Values.Num() > 1)
		{
			ValidationError = TEXT("The root accepts exactly one composite");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			if (++SpecCount > _BehaviorTreeHandler::MaxBuildNodes)
			{
				ValidationCode = TEXT("TooManyItems");
				ValidationError = FString::Printf(
					TEXT("nodes accepts at most %d entries"), _BehaviorTreeHandler::MaxBuildNodes);
				return false;
			}
			const TSharedPtr<FJsonObject> Spec = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Spec.IsValid())
			{
				ValidationError = TEXT("each node must be an object");
				return false;
			}
			if (!_BehaviorTreeHandler::ValidateSpecKeys(
					Spec,
					TEXT("node"),
					_BehaviorTreeHandler::NodeSpecKeys,
					ValidationCode,
					ValidationError))
			{
				return false;
			}
			const FString ClassName =
				FUnrealMCPUtils::GetStringParam(Spec, TEXT("class_name")).TrimStartAndEnd();
			UClass* NodeClass = _BehaviorTreeHandler::ResolveSpecClass(Spec, ValidationError, UBTCompositeNode::StaticClass(), UBTTaskNode::StaticClass());
			if (!NodeClass)
			{
				ValidationCode = TEXT("ClassNotFound");
				return false;
			}
			if (NodeClass->HasAnyClassFlags(CLASS_Abstract)
				|| (!NodeClass->IsChildOf(UBTCompositeNode::StaticClass())
					&& !NodeClass->IsChildOf(UBTTaskNode::StaticClass())))
			{
				ValidationCode = TEXT("InvalidClass");
				ValidationError = FString::Printf(
					TEXT("'%s' is not an instantiable composite or task class"), *ClassName);
				return false;
			}
			if (bParentIsRoot && !NodeClass->IsChildOf(UBTCompositeNode::StaticClass()))
			{
				ValidationError = TEXT("The root can only lead to a composite node");
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* DecoratorValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("decorators"), DecoratorValues) && DecoratorValues)
			{
				for (const TSharedPtr<FJsonValue>& DecoratorValue : *DecoratorValues)
				{
					const TSharedPtr<FJsonObject> DecoratorJson =
						DecoratorValue.IsValid() ? DecoratorValue->AsObject() : nullptr;
					if (!DecoratorJson.IsValid())
					{
						ValidationError = TEXT("each decorator must be an object");
						return false;
					}
					if (!_BehaviorTreeHandler::ValidateSpecKeys(
							DecoratorJson,
							TEXT("decorator"),
							_BehaviorTreeHandler::DecoratorSpecKeys,
							ValidationCode,
							ValidationError))
					{
						return false;
					}
					if (DecoratorJson->HasField(TEXT("composite")))
					{
						const TSharedPtr<FJsonObject>* CompositeJson = nullptr;
						const TArray<TSharedPtr<FJsonValue>>* InnerNodes = nullptr;
						const TArray<TSharedPtr<FJsonValue>>* InnerLinks = nullptr;
						if (!DecoratorJson->TryGetObjectField(TEXT("composite"), CompositeJson)
							|| !CompositeJson
							|| !CompositeJson->IsValid())
						{
							ValidationError = TEXT("composite must be an object");
							return false;
						}
						if (!_BehaviorTreeHandler::ValidateSpecKeys(
								*CompositeJson,
								TEXT("composite"),
								_BehaviorTreeHandler::CompositeSpecKeys,
								ValidationCode,
								ValidationError))
						{
							return false;
						}
						if (!(*CompositeJson)->TryGetArrayField(TEXT("nodes"), InnerNodes)
							|| !InnerNodes
							|| InnerNodes->Num() == 0
							|| !(*CompositeJson)->TryGetArrayField(TEXT("links"), InnerLinks)
							|| !InnerLinks
							|| InnerLinks->Num() == 0)
						{
							ValidationError = TEXT("composite needs non-empty nodes and links arrays");
							return false;
						}
						for (const TSharedPtr<FJsonValue>& LinkValue : *InnerLinks)
						{
							const TSharedPtr<FJsonObject> LinkJson =
								LinkValue.IsValid() ? LinkValue->AsObject() : nullptr;
							if (!LinkJson.IsValid())
							{
								ValidationError = TEXT("each composite link must be an object");
								return false;
							}
							if (!_BehaviorTreeHandler::ValidateSpecKeys(
									LinkJson,
									TEXT("composite_link"),
									_BehaviorTreeHandler::CompositeLinkSpecKeys,
									ValidationCode,
									ValidationError))
							{
								return false;
							}
						}
						for (const TSharedPtr<FJsonValue>& InnerValue : *InnerNodes)
						{
							const TSharedPtr<FJsonObject> InnerSpec =
								InnerValue.IsValid() ? InnerValue->AsObject() : nullptr;
							if (!InnerSpec.IsValid())
							{
								ValidationError = TEXT("each composite node must be an object");
								return false;
							}
							if (!_BehaviorTreeHandler::ValidateSpecKeys(
									InnerSpec,
									TEXT("composite_node"),
									_BehaviorTreeHandler::CompositeNodeSpecKeys,
									ValidationCode,
									ValidationError))
							{
								return false;
							}
							const FString Kind =
								FUnrealMCPUtils::GetStringParam(InnerSpec, TEXT("kind")).ToLower();
							if (Kind == TEXT("logic"))
							{
								const FString ModeText =
									FUnrealMCPUtils::GetStringParam(InnerSpec, TEXT("mode")).ToLower();
								if (ModeText != TEXT("sink")
									&& _BehaviorTreeHandler::LogicModeFromString(ModeText) < 0)
								{
									ValidationError = TEXT("logic mode must be sink, and, or, or not");
									return false;
								}
							}
							else if (Kind == TEXT("decorator"))
							{
								UClass* InnerClass = _BehaviorTreeHandler::ResolveSpecClass(InnerSpec, ValidationError, UBTDecorator::StaticClass());
								if (!InnerClass)
								{
									ValidationCode = TEXT("ClassNotFound");
									return false;
								}
								if (!InnerClass->IsChildOf(UBTDecorator::StaticClass())
									|| InnerClass->HasAnyClassFlags(CLASS_Abstract))
								{
									ValidationCode = TEXT("NotDecorator");
									ValidationError = TEXT("composite decorator entries must be instantiable UBTDecorator classes");
									return false;
								}
							}
							else
							{
								ValidationError = FString::Printf(
									TEXT("unsupported composite node kind '%s'"), *Kind);
								return false;
							}
						}
						continue;
					}
					UClass* DecoratorClass = _BehaviorTreeHandler::ResolveSpecClass(DecoratorJson, ValidationError, UBTDecorator::StaticClass());
					if (!DecoratorClass)
					{
						ValidationCode = TEXT("ClassNotFound");
						return false;
					}
					if (!DecoratorClass->IsChildOf(UBTDecorator::StaticClass())
						|| DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
					{
						ValidationCode = TEXT("NotDecorator");
						ValidationError = FString::Printf(
							TEXT("'%s' is not an instantiable decorator class"), *DecoratorClass->GetName());
						return false;
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* ServiceValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("services"), ServiceValues) && ServiceValues)
			{
				for (const TSharedPtr<FJsonValue>& ServiceValue : *ServiceValues)
				{
					const TSharedPtr<FJsonObject> ServiceJson =
						ServiceValue.IsValid() ? ServiceValue->AsObject() : nullptr;
					if (!ServiceJson.IsValid())
					{
						ValidationError = TEXT("each service must be an object");
						return false;
					}
					if (!_BehaviorTreeHandler::ValidateSpecKeys(
							ServiceJson,
							TEXT("service"),
							_BehaviorTreeHandler::ServiceSpecKeys,
							ValidationCode,
							ValidationError))
					{
						return false;
					}
					UClass* ServiceClass = _BehaviorTreeHandler::ResolveSpecClass(ServiceJson, ValidationError, UBTService::StaticClass());
					if (!ServiceClass)
					{
						ValidationCode = TEXT("ClassNotFound");
						return false;
					}
					if (!ServiceClass->IsChildOf(UBTService::StaticClass())
						|| ServiceClass->HasAnyClassFlags(CLASS_Abstract))
					{
						ValidationCode = TEXT("NotService");
						ValidationError = FString::Printf(
							TEXT("'%s' is not an instantiable service class"), *ServiceClass->GetName());
						return false;
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* ChildValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("children"), ChildValues) && ChildValues)
			{
				if (!ValidateSpecs(*ChildValues, false))
				{
					return false;
				}
			}
		}
		return true;
	};
	if (!ValidateSpecs(*NodeValues, true))
	{
		return FUnrealMCPResult::Error(ValidationCode, ValidationError);
	}

	TArray<UBehaviorTreeGraphNode*> RootChildren;
	_BehaviorTreeHandler::SortedChildren(Root, RootChildren);
	if (RootChildren.Num() > 0 && !bReplace)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidParent"), TEXT("The root already has a child; pass replace=true to rebuild the tree"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Graph->Modify();
	for (UBehaviorTreeGraphNode* Child : RootChildren)
	{
		_BehaviorTreeHandler::RemoveSubtree(Graph, Child, nullptr);
	}

	int32 NodesCreated = 0;
	int32 DecoratorsCreated = 0;
	int32 ServicesCreated = 0;
	FString ErrorCode = TEXT("InvalidRequest");
	TArray<UBehaviorTreeGraphNode*> TopNodes;

	TFunction<bool(UBehaviorTreeGraphNode*, const TArray<TSharedPtr<FJsonValue>>&)> BuildLevel;
	BuildLevel = [&](UBehaviorTreeGraphNode* Parent, const TArray<TSharedPtr<FJsonValue>>& Values) -> bool
	{
		const bool bParentIsRoot = Parent->IsA(_BehaviorTreeHandler::Classes().Root);
		if (bParentIsRoot && Values.Num() > 1)
		{
			Error = TEXT("The root accepts exactly one composite");
			return false;
		}
		for (int32 SpecIndex = 0; SpecIndex < Values.Num(); ++SpecIndex)
		{
			if (NodesCreated >= _BehaviorTreeHandler::MaxBuildNodes)
			{
				ErrorCode = TEXT("TooManyItems");
				Error = FString::Printf(
					TEXT("nodes accepts at most %d entries"), _BehaviorTreeHandler::MaxBuildNodes);
				return false;
			}
			const TSharedPtr<FJsonObject> Spec = Values[SpecIndex].IsValid() ? Values[SpecIndex]->AsObject() : nullptr;
			if (!Spec.IsValid())
			{
				Error = TEXT("each node must be an object");
				return false;
			}
			const FString ClassName =
				FUnrealMCPUtils::GetStringParam(Spec, TEXT("class_name")).TrimStartAndEnd();
			UClass* NodeClass = _BehaviorTreeHandler::ResolveSpecClass(Spec, Error, UBTCompositeNode::StaticClass(), UBTTaskNode::StaticClass());
			if (!NodeClass)
			{
				ErrorCode = TEXT("ClassNotFound");
				return false;
			}
			if (NodeClass->HasAnyClassFlags(CLASS_Abstract)
				|| (!NodeClass->IsChildOf(UBTCompositeNode::StaticClass())
					&& !NodeClass->IsChildOf(UBTTaskNode::StaticClass())))
			{
				ErrorCode = TEXT("InvalidClass");
				Error = FString::Printf(TEXT("'%s' is not an instantiable composite or task class"), *ClassName);
				return false;
			}
			if (bParentIsRoot && !NodeClass->IsChildOf(UBTCompositeNode::StaticClass()))
			{
				Error = TEXT("The root can only lead to a composite node");
				return false;
			}
			UClass* GraphNodeClass = _BehaviorTreeHandler::GraphNodeClassFor(NodeClass, Error);
			if (!GraphNodeClass)
			{
				ErrorCode = TEXT("InvalidClass");
				return false;
			}
			UBehaviorTreeGraphNode* Node = _BehaviorTreeHandler::CreateGraphNode(
				Graph,
				NodeClass,
				GraphNodeClass,
				Parent->NodePosX + _BehaviorTreeHandler::ChildX,
				Parent->NodePosY + SpecIndex * _BehaviorTreeHandler::ChildY,
				Error);
			if (!Node)
			{
				ErrorCode = TEXT("CreateFailed");
				return false;
			}
			++NodesCreated;
			if (Parent == Root)
			{
				TopNodes.Add(Node);
			}
			if (!_BehaviorTreeHandler::LinkChild(Graph, Parent, Node, Error))
			{
				ErrorCode = TEXT("ConnectionFailed");
				return false;
			}
			if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, Node, Spec, Error))
			{
				ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
				return false;
			}
			if (!_BehaviorTreeHandler::ApplyBlackboardKeys(Tree, Node->NodeInstance, Spec, ErrorCode, Error))
			{
				return false;
			}

			const TArray<TSharedPtr<FJsonValue>>* DecoratorValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("decorators"), DecoratorValues) && DecoratorValues)
			{
				for (const TSharedPtr<FJsonValue>& DecoratorValue : *DecoratorValues)
				{
					const TSharedPtr<FJsonObject> DecoratorJson =
						DecoratorValue.IsValid() ? DecoratorValue->AsObject() : nullptr;
					if (!DecoratorJson.IsValid())
					{
						Error = TEXT("each decorator must be an object");
						return false;
					}
					if (DecoratorJson->HasField(TEXT("composite")))
					{
						if (!_BehaviorTreeHandler::BuildCompositeDecorator(
							Tree, Graph, Node, DecoratorJson, ErrorCode, Error))
						{
							return false;
						}
						++DecoratorsCreated;
						continue;
					}
					UClass* DecoratorClass = _BehaviorTreeHandler::ResolveSpecClass(DecoratorJson, Error, UBTDecorator::StaticClass());
					if (!DecoratorClass)
					{
						ErrorCode = TEXT("ClassNotFound");
						return false;
					}
					if (!DecoratorClass->IsChildOf(UBTDecorator::StaticClass())
						|| DecoratorClass->HasAnyClassFlags(CLASS_Abstract))
					{
						ErrorCode = TEXT("NotDecorator");
						Error = FString::Printf(
							TEXT("'%s' is not an instantiable decorator class"), *DecoratorClass->GetName());
						return false;
					}
					if (FUnrealMCPUtils::GetBoolParam(DecoratorJson, TEXT("negate"), false))
					{
						if (!_BehaviorTreeHandler::BuildNegatedDecorator(
							Tree, Graph, Node, DecoratorJson, ErrorCode, Error))
						{
							return false;
						}
						++DecoratorsCreated;
						continue;
					}
					UBehaviorTreeGraphNode* DecoratorNode = _BehaviorTreeHandler::CreateSubNode(
						Graph, Node, _BehaviorTreeHandler::Classes().Decorator, DecoratorClass, Error);
					if (!DecoratorNode)
					{
						ErrorCode = TEXT("CreateFailed");
						return false;
					}
					if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, DecoratorNode, DecoratorJson, Error))
					{
						ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
						return false;
					}
					if (!_BehaviorTreeHandler::ApplyBlackboardKeys(
						Tree, DecoratorNode->NodeInstance, DecoratorJson, ErrorCode, Error))
					{
						return false;
					}
					++DecoratorsCreated;
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ServiceValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("services"), ServiceValues) && ServiceValues)
			{
				for (const TSharedPtr<FJsonValue>& ServiceValue : *ServiceValues)
				{
					const TSharedPtr<FJsonObject> ServiceJson =
						ServiceValue.IsValid() ? ServiceValue->AsObject() : nullptr;
					if (!ServiceJson.IsValid())
					{
						Error = TEXT("each service must be an object");
						return false;
					}
					UClass* ServiceClass = _BehaviorTreeHandler::ResolveSpecClass(ServiceJson, Error, UBTService::StaticClass());
					if (!ServiceClass)
					{
						ErrorCode = TEXT("ClassNotFound");
						return false;
					}
					if (!ServiceClass->IsChildOf(UBTService::StaticClass())
						|| ServiceClass->HasAnyClassFlags(CLASS_Abstract))
					{
						ErrorCode = TEXT("NotService");
						Error = FString::Printf(
							TEXT("'%s' is not an instantiable service class"), *ServiceClass->GetName());
						return false;
					}
					UBehaviorTreeGraphNode* ServiceNode = _BehaviorTreeHandler::CreateSubNode(
						Graph, Node, _BehaviorTreeHandler::Classes().Service, ServiceClass, Error);
					if (!ServiceNode)
					{
						ErrorCode = TEXT("CreateFailed");
						return false;
					}
					if (!_BehaviorTreeHandler::ApplyNodeProperties(Tree, Graph, ServiceNode, ServiceJson, Error))
					{
						ErrorCode = Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
						return false;
					}
					++ServicesCreated;
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ChildValues = nullptr;
			if (Spec->TryGetArrayField(TEXT("children"), ChildValues) && ChildValues)
			{
				if (!BuildLevel(Node, *ChildValues))
				{
					return false;
				}
			}
		}

		TArray<UBehaviorTreeGraphNode*> Children;
		_BehaviorTreeHandler::SortedChildren(Parent, Children);
		_BehaviorTreeHandler::NormalizeChildren(Parent, Children);
		return true;
	};

	if (!BuildLevel(Root, *NodeValues))
	{
		for (UBehaviorTreeGraphNode* TopNode : TopNodes)
		{
			if (Graph->Nodes.Contains(TopNode))
			{
				_BehaviorTreeHandler::RemoveSubtree(Graph, TopNode, nullptr);
			}
		}
		_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
		return FUnrealMCPResult::Error(ErrorCode, Error);
	}

	_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
	Graph->Initialize();
	Tree->MarkPackageDirty();

	int32 VerifiedIndex = -1;
	FString RootGuid;
	TArray<UBehaviorTreeGraphNode*> BuiltRootChildren;
	_BehaviorTreeHandler::SortedChildren(Root, BuiltRootChildren);
	if (BuiltRootChildren.Num() > 0)
	{
		RootGuid = BuiltRootChildren[0]->NodeGuid.ToString();
		VerifiedIndex = 0;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetStringField(TEXT("root_guid"), RootGuid);
	Payload->SetNumberField(TEXT("nodes_created"), NodesCreated);
	Payload->SetNumberField(TEXT("decorators_created"), DecoratorsCreated);
	Payload->SetNumberField(TEXT("services_created"), ServicesCreated);
	Payload->SetBoolField(TEXT("replaced"), RootChildren.Num() > 0);
	Payload->SetNumberField(TEXT("child_index"), VerifiedIndex);
	Payload->SetBoolField(TEXT("verified"), VerifiedIndex == 0);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleExport(const TSharedPtr<FJsonObject>& Params) const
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
	const bool bIncludeProperties = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), true);
	const bool bIncludeDecorators = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_decorators"), true);
	const bool bIncludeServices = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_services"), true);

	TArray<UBehaviorTreeGraphNode*> RootChildren;
	_BehaviorTreeHandler::SortedChildren(Root, RootChildren);
	TArray<TSharedPtr<FJsonValue>> Nodes;
	for (UBehaviorTreeGraphNode* Child : RootChildren)
	{
		TSharedPtr<FJsonObject> ChildJson = _BehaviorTreeHandler::ExportNode(
			Child, bIncludeProperties, bIncludeDecorators, bIncludeServices);
		if (ChildJson.IsValid())
		{
			Nodes.Add(MakeShared<FJsonValueObject>(ChildJson));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetNumberField(TEXT("schema_version"), 1);
	Payload->SetArrayField(TEXT("nodes"), Nodes);
	Payload->SetStringField(TEXT("root_guid"), Root->NodeGuid.ToString());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetNodePropertiesMany(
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
	bool bCheckedOut = false;

	auto MakeErrorRow = [](int32 Index, const FString& Guid, const FUnrealMCPResult& Failure)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetBoolField(TEXT("ok"), false);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("guid"), Guid);
		Row->SetObjectField(TEXT("input"), Input);
		TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
		ErrorJson->SetStringField(TEXT("code"), Failure.ErrorCode);
		ErrorJson->SetStringField(TEXT("message"), Failure.ErrorMessage);
		if (Failure.Payload.IsValid())
		{
			ErrorJson->SetObjectField(TEXT("details"), Failure.Payload);
		}
		Row->SetObjectField(TEXT("error"), ErrorJson);
		return MakeShared<FJsonValueObject>(Row);
	};

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Succeeded = 0;
	int32 Failed = 0;
	bool bAnySubtreeChanged = false;
	for (int32 ItemIndex = 0; ItemIndex < Items->Num(); ++ItemIndex)
	{
		const TSharedPtr<FJsonObject> Item =
			(*Items)[ItemIndex].IsValid() ? (*Items)[ItemIndex]->AsObject() : nullptr;
		const FString Guid = Item.IsValid()
			? FUnrealMCPUtils::GetStringParam(Item, TEXT("guid")) : FString();
		if (!Item.IsValid())
		{
			++Failed;
			Results.Add(MakeErrorRow(
				ItemIndex, Guid, FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each item must be an object"))));
			continue;
		}
		const FUnrealMCPResult ItemResult = _BehaviorTreeHandler::ValidateSpecKeysResult(
			Item, TEXT("item"), _BehaviorTreeHandler::PropertiesItemKeys());
		if (!ItemResult.bOk)
		{
			++Failed;
			Results.Add(MakeErrorRow(ItemIndex, Guid, ItemResult));
			continue;
		}
		TArray<UEdGraphNode*> Candidates;
		UBehaviorTreeGraphNode* Node = _BehaviorTreeHandler::ResolveNode(Graph, Guid, Candidates, Error);
		if (!Node)
		{
			++Failed;
			Results.Add(MakeErrorRow(ItemIndex, Guid, _BehaviorTreeHandler::NodeLookupError(Error, Candidates, Guid)));
			continue;
		}
		if (Node->bInjectedNode)
		{
			++Failed;
			Results.Add(MakeErrorRow(
				ItemIndex, Guid,
				FUnrealMCPResult::Error(TEXT("InjectedNode"), TEXT("Injected subtree nodes cannot be edited"))));
			continue;
		}
		if (!Node->NodeInstance)
		{
			++Failed;
			Results.Add(MakeErrorRow(
				ItemIndex, Guid,
				FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("The node has no editable instance"))));
			continue;
		}
		const TSharedPtr<FJsonObject>* Values = nullptr;
		if (!Item->TryGetObjectField(TEXT("properties"), Values)
			|| !Values
			|| !Values->IsValid()
			|| (*Values)->Values.Num() == 0)
		{
			++Failed;
			Results.Add(MakeErrorRow(
				ItemIndex, Guid,
				FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("properties must be a non-empty object"))));
			continue;
		}
		TArray<FString> Applied;
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Node->NodeInstance, *Values, Error, nullptr, true))
		{
			++Failed;
			const FString PropertyCode =
				Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
			Results.Add(MakeErrorRow(ItemIndex, Guid, FUnrealMCPResult::Error(PropertyCode, Error)));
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
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Node->NodeInstance, *Values, Error, &Applied))
		{
			++Failed;
			const FString PropertyCode =
				Error.Contains(TEXT("not found")) ? TEXT("PropertyNotFound") : TEXT("InvalidRequest");
			Results.Add(MakeErrorRow(ItemIndex, Guid, FUnrealMCPResult::Error(PropertyCode, Error)));
			continue;
		}
		const bool bSubtree = Node->NodeInstance->IsA<UBTTask_RunBehavior>();
		bool bBehaviorAssetChanged = false;
		for (const FString& Field : Applied)
		{
			if (Field.Equals(TEXT("behaviorAsset"), ESearchCase::IgnoreCase))
			{
				bBehaviorAssetChanged = true;
			}
		}
		if (UBTNode* BTNode = Cast<UBTNode>(Node->NodeInstance))
		{
			BTNode->InitializeFromAsset(*Tree);
		}
		const bool bSubtreeRefreshed = bSubtree && bBehaviorAssetChanged;
		bAnySubtreeChanged = bAnySubtreeChanged || bSubtreeRefreshed;
		++Succeeded;

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), ItemIndex);
		Row->SetBoolField(TEXT("ok"), true);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("guid"), Guid);
		Row->SetObjectField(TEXT("input"), Input);
		Row->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		TArray<TSharedPtr<FJsonValue>> AppliedJson;
		for (const FString& Field : Applied)
		{
			AppliedJson.Add(MakeShared<FJsonValueString>(Field));
		}
		Row->SetArrayField(TEXT("applied"), AppliedJson);
		Row->SetBoolField(TEXT("subtree_refreshed"), bSubtreeRefreshed);
		Results.Add(MakeShared<FJsonValueObject>(Row));
	}

	if (Succeeded > 0)
	{
		if (bAnySubtreeChanged)
		{
			Graph->Initialize();
		}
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


FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleValidate(const TSharedPtr<FJsonObject>& Params) const
{
	const bool bRebuild = FUnrealMCPUtils::GetBoolParam(Params, TEXT("rebuild"), true);
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), false);
	if ((bRebuild || bSave) && FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Behavior tree rebuild and save are not allowed during Play or Simulate"));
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
	FUnrealMCPResult Ensured;
	if (bRebuild || bSave)
	{
		Ensured = _BehaviorTreeHandler::EnsureGraph(Tree, Graph, Root, bGraphCreated);
	}
	else
	{
		Ensured = _BehaviorTreeHandler::RequireGraph(Tree, Graph, Root);
	}
	if (!Ensured.bOk)
	{
		return Ensured;
	}
	if (bSave && !FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bRebuild)
	{
		_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::ClearDebuggerFlags);
	}

	int32 MaxIssues = 200;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_issues"), 200, 1, 2000, MaxIssues, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;
	int32 IssueTotal = 0;
	bool bIssuesTruncated = false;
	bool bScanTruncated = false;

	TArray<TSharedPtr<FJsonValue>> Issues;
	auto AddIssue = [&Issues, MaxIssues, &IssueTotal, &bIssuesTruncated](
		const TCHAR* IssueCode,
		const FString& Message,
		const UEdGraphNode* Node,
		const TCHAR* Severity = TEXT("warning"))
	{
		++IssueTotal;
		if (Issues.Num() >= MaxIssues)
		{
			bIssuesTruncated = true;
			return;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("code"), IssueCode);
		Row->SetStringField(TEXT("message"), Message);
		Row->SetStringField(TEXT("severity"), Severity);
		if (Node)
		{
			Row->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
			Row->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		}
		Issues.Add(MakeShared<FJsonValueObject>(Row));
	};

	UBlackboardData* Blackboard = Tree->GetBlackboardAsset();
	if (!Blackboard)
	{
		AddIssue(TEXT("missing_blackboard"), TEXT("The behavior tree has no blackboard asset"), nullptr);
	}
	else
	{
		TSet<FName> OwnKeys;
		for (int32 KeyIndex = 0; KeyIndex < Blackboard->Keys.Num(); ++KeyIndex)
		{
			const FBlackboardEntry& Entry = Blackboard->Keys[KeyIndex];
			if (!Entry.KeyType)
			{
				AddIssue(
					TEXT("missing_key_type"),
					FString::Printf(TEXT("Blackboard key '%s' has no key type"), *Entry.EntryName.ToString()),
					nullptr,
					TEXT("error"));
			}
			else
			{
				TSharedPtr<FJsonObject> TypeInfo =
					FUnrealMCPUtils::DescribeBlackboardKeyType(Entry.KeyType);
				const FString Alias = TypeInfo->GetStringField(TEXT("type"));
				const FString EnumName = TypeInfo->HasField(TEXT("enum_name"))
					? TypeInfo->GetStringField(TEXT("enum_name")) : FString();
				const bool bHasEnumAsset = TypeInfo->HasField(TEXT("enum_asset"));
				if (Alias == TEXT("enum") && !bHasEnumAsset && EnumName.IsEmpty())
				{
					AddIssue(
						TEXT("invalid_key_enum"),
						FString::Printf(TEXT("Blackboard key '%s' needs enum_asset or enum_name"), *Entry.EntryName.ToString()),
						nullptr,
						TEXT("error"));
				}
				else if (Alias == TEXT("native_enum"))
				{
					if (EnumName.IsEmpty())
					{
						AddIssue(
							TEXT("invalid_key_enum"),
							FString::Printf(TEXT("Blackboard key '%s' needs enum_name"), *Entry.EntryName.ToString()),
							nullptr,
							TEXT("error"));
					}
					else if (!FindObject<UEnum>(ANY_PACKAGE, *EnumName))
					{
						AddIssue(
							TEXT("unknown_enum"),
							FString::Printf(TEXT("Blackboard key '%s' references unknown enum '%s'"),
								*Entry.EntryName.ToString(), *EnumName),
							nullptr,
							TEXT("error"));
					}
				}
			}
			if (OwnKeys.Contains(Entry.EntryName))
			{
				AddIssue(
					TEXT("duplicate_key"),
					FString::Printf(TEXT("Blackboard key '%s' is defined more than once"), *Entry.EntryName.ToString()),
					nullptr,
					TEXT("error"));
			}
			else
			{
				OwnKeys.Add(Entry.EntryName);
			}
		}
		if (Blackboard->Parent && !Blackboard->IsValid())
		{
			AddIssue(
				TEXT("parent_key_conflict"),
				TEXT("The blackboard has keys that conflict with its parent chain"),
				nullptr,
				TEXT("warning"));
		}
	}

	UEdGraphPin* RootOutput = Root->GetOutputPin();
	if (!RootOutput || RootOutput->LinkedTo.Num() == 0)
	{
		AddIssue(TEXT("empty_tree"), TEXT("The root node has no child composite"), Root);
	}
	if (Root->Services.Num() > 0)
	{
		AddIssue(TEXT("ignored_service"), TEXT("Services attached to the root node are never executed"), Root);
	}

	auto CheckInstance = [&](UEdGraphNode* OwnerNode, UObject* Instance)
	{
		if (!Instance)
		{
			return;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			bScanTruncated = true;
			return;
		}
		for (TFieldIterator<FStructProperty> It(Instance->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FStructProperty* Property = *It;
			if (Property->Struct != FBlackboardKeySelector::StaticStruct())
			{
				continue;
			}
			const FBlackboardKeySelector* Selector =
				Property->ContainerPtrToValuePtr<FBlackboardKeySelector>(Instance);
			if (Selector->SelectedKeyName.IsNone())
			{
				continue;
			}
			if (!Blackboard)
			{
				AddIssue(
					TEXT("unresolved_key"),
					FString::Printf(TEXT("Selector '%s' references '%s' but the tree has no blackboard"),
						*Property->GetName(), *Selector->SelectedKeyName.ToString()),
					OwnerNode,
					TEXT("error"));
				continue;
			}
			const FBlackboard::FKey KeyID = Blackboard->GetKeyID(Selector->SelectedKeyName);
			if (KeyID == FBlackboard::InvalidKey)
			{
				AddIssue(
					TEXT("stale_key"),
					FString::Printf(TEXT("Selector '%s' references missing key '%s'"),
						*Property->GetName(), *Selector->SelectedKeyName.ToString()),
					OwnerNode,
					TEXT("error"));
				continue;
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
					AddIssue(
						TEXT("key_type_mismatch"),
						FString::Printf(TEXT("Selector '%s' does not accept the type of key '%s'"),
							*Property->GetName(), *Selector->SelectedKeyName.ToString()),
						OwnerNode,
						TEXT("error"));
				}
			}
		}
	};

	int32 InjectedCount = 0;
	for (UEdGraphNode* GraphNode : Graph->Nodes)
	{
		UBehaviorTreeGraphNode* InjectedNode = _BehaviorTreeHandler::AsBTNode(GraphNode);
		if (InjectedNode && InjectedNode->bInjectedNode)
		{
			++InjectedCount;
		}
	}
	for (UEdGraphNode* GraphNode : Graph->Nodes)
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			bScanTruncated = true;
			break;
		}
		UBehaviorTreeGraphNode* BTNode = _BehaviorTreeHandler::AsBTNode(GraphNode);
		if (!BTNode)
		{
			continue;
		}
		const FString Kind = _BehaviorTreeHandler::NodeKind(BTNode);
		if (BTNode->HasErrors())
		{
			AddIssue(
				TEXT("node_error"),
				BTNode->ErrorMessage.IsEmpty() ? TEXT("The node reports an error") : BTNode->ErrorMessage,
				BTNode,
				TEXT("error"));
		}
		if (BTNode->bInjectedNode)
		{
			continue;
		}
		if (_BehaviorTreeHandler::IsTreeKind(Kind) && Kind != TEXT("root") && !BTNode->NodeInstance)
		{
			AddIssue(
				TEXT("missing_instance"), TEXT("The node has no behavior tree node instance"), BTNode, TEXT("error"));
		}
		if (const UBTNode* Instance = Cast<UBTNode>(BTNode->NodeInstance))
		{
			if (Instance->GetExecutionIndex() == MAX_uint16)
			{
				AddIssue(
					TEXT("unreachable"), TEXT("The node is not connected to the compiled tree"), BTNode, TEXT("error"));
			}
		}
		CheckInstance(BTNode, BTNode->NodeInstance);

		for (UBehaviorTreeGraphNode* Decorator : BTNode->Decorators)
		{
			if (!Decorator)
			{
				continue;
			}
			if (Decorator->IsA(_BehaviorTreeHandler::Classes().CompositeDecorator))
			{
				UBehaviorTreeGraphNode_CompositeDecorator* Composite =
					static_cast<UBehaviorTreeGraphNode_CompositeDecorator*>(Decorator);
				int32 InnerDecoratorCount = 0;
				if (Composite->BoundGraph)
				{
					for (UEdGraphNode* InnerNode : Composite->BoundGraph->Nodes)
					{
						if (InnerNode && InnerNode->IsA(_BehaviorTreeHandler::Classes().DecoratorGraphNode))
						{
							++InnerDecoratorCount;
							CheckInstance(
								InnerNode,
								static_cast<UBehaviorTreeDecoratorGraphNode_Decorator*>(InnerNode)->NodeInstance);
						}
					}
				}
				if (InnerDecoratorCount == 0)
				{
					AddIssue(
						TEXT("empty_composite_decorator"),
						TEXT("The composite decorator has no inner decorator"),
						Decorator);
				}
				if (Composite->HasErrors())
				{
					AddIssue(
						TEXT("broken_composite_decorator"), TEXT("The composite decorator is broken"), Decorator, TEXT("error"));
				}
			}
			else
			{
				CheckInstance(Decorator, Decorator->NodeInstance);
			}
		}
		for (UBehaviorTreeGraphNode* Service : BTNode->Services)
		{
			CheckInstance(Service, Service ? Service->NodeInstance : nullptr);
		}

		if (UBTTask_RunBehavior* RunBehavior = Cast<UBTTask_RunBehavior>(BTNode->NodeInstance))
		{
			UBehaviorTree* Subtree = RunBehavior->GetSubtreeAsset();
			if (!Subtree)
			{
				AddIssue(
					TEXT("subtree_asset_missing"),
					TEXT("The subtree task has no behavior tree asset"),
					BTNode,
					TEXT("error"));
			}
			else if (!FPackageName::DoesPackageExist(Subtree->GetOutermost()->GetName()))
			{
				AddIssue(
					TEXT("subtree_asset_not_found"),
					FString::Printf(TEXT("Subtree asset '%s' is not on disk"), *Subtree->GetPathName()),
					BTNode,
					TEXT("error"));
			}
			else
			{
				TSet<const UBehaviorTree*> Visited;
				TArray<FString> Chain;
				const _BehaviorTreeHandler::EUnrealMCPSubtreeWalk Result = _BehaviorTreeHandler::WalkSubtree(
					Subtree, Tree, Visited, 0, Chain);
				if (Result == _BehaviorTreeHandler::EUnrealMCPSubtreeWalk::ReachesTarget)
				{
					AddIssue(
						TEXT("subtree_cycle"),
						FString::Printf(TEXT("Subtree chain returns to this tree: %s"),
							*FString::Join(Chain, TEXT(" -> "))),
						BTNode,
						TEXT("error"));
				}
				else if (Result == _BehaviorTreeHandler::EUnrealMCPSubtreeWalk::Cycle)
				{
					AddIssue(
						TEXT("subtree_cycle"),
						FString::Printf(TEXT("Subtree chain contains a cycle: %s"),
							*FString::Join(Chain, TEXT(" -> "))),
						BTNode,
						TEXT("error"));
				}
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = _BehaviorTreeHandler::BuildInfo(Tree, Graph);
	Payload->SetBoolField(TEXT("rebuilt"), bRebuild);
	Payload->SetBoolField(TEXT("graph_created"), bGraphCreated);
	Payload->SetNumberField(TEXT("issue_count"), IssueTotal);
	Payload->SetNumberField(TEXT("issues_returned"), Issues.Num());
	Payload->SetBoolField(TEXT("issues_truncated"), bIssuesTruncated);
	Payload->SetArrayField(TEXT("issues"), Issues);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(
		TEXT("stopped_reason"),
		bScanTruncated ? TEXT("time") : (bIssuesTruncated ? TEXT("issues") : FString()));
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetNumberField(TEXT("injected_nodes"), InjectedCount);
	Payload->SetStringField(TEXT("root_guid"), Root->NodeGuid.ToString());

	if (bSave)
	{
		return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
	}
	const UPackage* Package = Tree->GetOutermost();
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : false);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleAutoArrange(const TSharedPtr<FJsonObject>& Params) const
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
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), false);
	double XSpacingValue = 400.0;
	double YSpacingValue = 160.0;
	FUnrealMCPResult SpacingError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("x_spacing"), 400.0, 50.0, 5000.0, XSpacingValue, SpacingError)
		|| !FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("y_spacing"), 160.0, 20.0, 2000.0, YSpacingValue, SpacingError))
	{
		return SpacingError;
	}
	const float XSpacing = static_cast<float>(XSpacingValue);
	const float YSpacing = static_cast<float>(YSpacingValue);

	struct FLayoutTarget
	{
		UBehaviorTreeGraphNode* Node = nullptr;
		float X = 0.0f;
		float Y = 0.0f;
	};
	TArray<FLayoutTarget> Targets;
	int32 Moved = 0;
	int32 Row = 1;
	if (Root->NodePosX != 0.0f || Root->NodePosY != 0.0f)
	{
		++Moved;
	}
	Targets.Add({ Root, 0.0f, 0.0f });
	TFunction<void(UBehaviorTreeGraphNode*, int32)> Collect;
	Collect = [&](UBehaviorTreeGraphNode* Node, int32 Depth)
	{
		if (!Node)
		{
			return;
		}
		const float TargetX = Depth * XSpacing;
		const float TargetY = Row * YSpacing;
		++Row;
		if (Node->NodePosX != TargetX || Node->NodePosY != TargetY)
		{
			++Moved;
		}
		Targets.Add({ Node, TargetX, TargetY });
		TArray<UBehaviorTreeGraphNode*> Children;
		_BehaviorTreeHandler::SortedChildren(Node, Children);
		for (UBehaviorTreeGraphNode* Child : Children)
		{
			Collect(Child, Depth + 1);
		}
	};
	TArray<UBehaviorTreeGraphNode*> RootChildren;
	_BehaviorTreeHandler::SortedChildren(Root, RootChildren);
	for (UBehaviorTreeGraphNode* Child : RootChildren)
	{
		Collect(Child, 1);
	}

	// Check out only when the call actually writes: saving, or positions that change.
	if ((bSave || Moved > 0) && !FUnrealMCPUtils::CheckoutForEdit(Tree, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (Moved > 0)
	{
		for (const FLayoutTarget& Target : Targets)
		{
			Target.Node->NodePosX = Target.X;
			Target.Node->NodePosY = Target.Y;
		}
		_BehaviorTreeHandler::UpdateAsset(Graph, _BehaviorTreeHandler::KeepRebuildCounter);
		Tree->MarkPackageDirty();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Tree->GetPathName());
	Payload->SetNumberField(TEXT("moved"), Moved);
	Payload->SetStringField(TEXT("layout"), TEXT("grid"));
	Payload->SetNumberField(TEXT("x_spacing"), XSpacing);
	Payload->SetNumberField(TEXT("y_spacing"), YSpacing);
	if (bSave)
	{
		return FUnrealMCPUtils::FinishAssetWrite(Tree, Params, Payload);
	}
	const UPackage* Package = Tree->GetOutermost();
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : false);
	return FUnrealMCPResult::Ok(Payload);
}
