// Shared declarations for _BehaviorTreeHandler. Definitions live in UnrealMCPBehaviorTreeHandler.cpp.
#pragma once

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

namespace _BehaviorTreeHandler
{

struct FUnrealMCPBehaviorTreeEditorClasses;
constexpr float ChildX = 400.0f;

constexpr float ChildY = 160.0f;

constexpr int32 MaxScanNodes = 5000;

constexpr int32 MaxBuildNodes = 200;

constexpr int32 MaxClasses = 1000;

constexpr int32 ClearDebuggerFlags = 1;

constexpr int32 KeepRebuildCounter = 2;

constexpr int32 LogicSink = 0;

constexpr int32 LogicAnd = 1;

constexpr int32 LogicOr = 2;

constexpr int32 LogicNot = 3;

	UClass* LoadEditorClass(const TCHAR* ClassName);

	const FUnrealMCPBehaviorTreeEditorClasses& Classes();

	bool IsBTNode(const UEdGraphNode* Node);

	UBehaviorTreeGraphNode* AsBTNode(UEdGraphNode* Node);

	const UBehaviorTreeGraphNode* AsBTNode(const UEdGraphNode* Node);

	void UpdateAsset(UBehaviorTreeGraph* Graph, int32 UpdateFlags);

	FUnrealMCPResult Ok();

	void EnsureEditorModule();

	FUnrealMCPResult RejectIfPlaying();

	UBehaviorTree* LoadBT(
		const TSharedPtr<FJsonObject>& Params,
		FString& OutCode,
		FString& OutError);

	UBehaviorTreeGraph* Graph(UBehaviorTree* Tree);

	UBehaviorTreeGraphNode_Root* FindRoot(UBehaviorTreeGraph* Graph);

	FUnrealMCPResult EnsureGraph(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph*& OutGraph,
		UBehaviorTreeGraphNode_Root*& OutRoot,
		bool& bOutCreated);

	FUnrealMCPResult RequireGraph(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph*& OutGraph,
		UBehaviorTreeGraphNode_Root*& OutRoot);

	FString NodeKind(const UEdGraphNode* Node);

	bool IsTreeKind(const FString& Kind);

	bool IsAuxKind(const FString& Kind);

	UClass* InstanceClass(const UBehaviorTreeGraphNode* Node);

	FString NodeName(const UBehaviorTreeGraphNode* Node);

	FString NodeDescription(const UBehaviorTreeGraphNode* Node);

	TSharedPtr<FJsonObject> DescribeNodeSummary(const UEdGraphNode* Node);

	TSharedPtr<FJsonObject> DescribeNode(
		const UBehaviorTreeGraphNode* Node,
		const UBehaviorTreeGraphNode* Parent,
		int32 ChildIndex,
		int32 Depth);

	TArray<TSharedPtr<FJsonValue>> SelectorRows(UObject* Instance);

	bool HasUnresolvedSelector(UObject* Instance, const UBlackboardData* Blackboard);

	void SortedChildren(
		UBehaviorTreeGraphNode* Parent,
		TArray<UBehaviorTreeGraphNode*>& OutChildren);

	void NormalizeChildren(
		UBehaviorTreeGraphNode* Parent,
		const TArray<UBehaviorTreeGraphNode*>& Children);

	int32 ChildIndexOf(
		UBehaviorTreeGraphNode* Parent,
		const UBehaviorTreeGraphNode* Child);

	UBehaviorTreeGraphNode* FindOwnerNode(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node);

	FUnrealMCPResult NodeLookupError(
		const FString& Error,
		const TArray<UEdGraphNode*>& Candidates,
		const FString& Requested);

	UBehaviorTreeGraphNode* ResolveNode(
		UBehaviorTreeGraph* Graph,
		const FString& GuidText,
		TArray<UEdGraphNode*>& OutCandidates,
		FString& OutError);

	UClass* GraphNodeClassFor(UClass* NodeClass, FString& OutError);

	UBehaviorTreeGraphNode* CreateGraphNode(
		UBehaviorTreeGraph* Graph,
		UClass* NodeClass,
		UClass* GraphNodeClass,
		float PosX,
		float PosY,
		FString& OutError);

	bool LinkChild(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Parent,
		UBehaviorTreeGraphNode* Child,
		FString& OutError);

	void UnlinkFromParent(UBehaviorTreeGraphNode* Node);

	TArray<TSharedPtr<FJsonValue>> UnresolvedSelectors(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph);

	TSharedPtr<FJsonObject> BuildInfo(UBehaviorTree* Tree, UBehaviorTreeGraph* Graph);

	UBehaviorTreeGraphNode* CreateSubNode(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		UClass* GraphNodeClass,
		UClass* NodeClass,
		FString& OutError);

	bool ValidateNodeProperties(
		UObject* Target,
		const TSharedPtr<FJsonObject>& Params,
		FString& OutError);

	bool ApplyNodeProperties(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node,
		const TSharedPtr<FJsonObject>& Params,
		FString& OutError);

	bool ApplyInnerDecoratorProperties(
		UBehaviorTree* Tree,
		UBehaviorTreeDecoratorGraphNode_Decorator* Inner,
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutError);

	UBehaviorTreeDecoratorGraphNode_Decorator* CreateInnerDecorator(
		UEdGraph* BoundGraph,
		UClass* DecoratorClass,
		FString& OutError);

	UBehaviorTreeDecoratorGraphNode_Logic* CreateLogicNode(
		UEdGraph* BoundGraph,
		int32 LogicMode,
		FString& OutError);

	UBehaviorTreeDecoratorGraphNode_Logic* FindSink(UEdGraph* BoundGraph);

	bool LinkInnerNodes(
		UEdGraph* BoundGraph,
		UEdGraphNode* FromNode,
		UEdGraphPin* FromPin,
		UEdGraphNode* ToNode,
		UEdGraphPin* ToPin);

	int32 LogicModeFromString(const FString& Text);

	UBehaviorTreeDecoratorGraphNode_Logic* ResolveInnerLogic(
		UEdGraph* BoundGraph,
		const FString& GuidText,
		FString& OutError);

	void RemoveSubtree(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node,
		TArray<TSharedPtr<FJsonValue>>* OutRemoved);

	bool IsSelectorPropertyName(const UClass* Class, const FString& Name);

	void StripNonWritable(UObject* Target, TSharedPtr<FJsonObject>& Properties);

	bool CopyEditableState(
		UBehaviorTree* Tree,
		UObject* Source,
		UObject* Dest,
		FString& OutError);

	UEdGraphPin* FindMappedPin(UEdGraphNode* DestNode, const UEdGraphPin* SourcePin);

	UEdGraphNode* CopyInnerNode(
		UEdGraph* DestGraph,
		UEdGraphNode* SourceNode,
		UBehaviorTree* Tree,
		FString& OutError);

	bool CopyInnerGraph(
		UBehaviorTree* Tree,
		UEdGraph* SourceGraph,
		UEdGraph* DestGraph,
		FString& OutError);

	bool CopyCompositeDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraphNode_CompositeDecorator* Source,
		UBehaviorTreeGraphNode_CompositeDecorator* Dest,
		FString& OutError);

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
		FString& OutError);

	TSharedPtr<FJsonValue> BlackboardValueJson(
		const UBlackboardComponent* Component,
		const FBlackboardEntry* Entry,
		FString& OutAlias);

	bool ApplyBlackboardKeys(
		UBehaviorTree* Tree,
		UObject* Instance,
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutCode,
		FString& OutError);

	FString LogicModeName(int32 Mode);

	void StripNonWritable(UObject* Target, TSharedPtr<FJsonObject>& Properties);

	TSharedPtr<FJsonObject> WritableJson(UObject* Source);

	TSharedPtr<FJsonObject> SelectorKeysJson(UObject* Instance);

	TArray<FString> NodeClassNames(
		UClass* BaseA,
		UClass* BaseB = nullptr,
		UClass* BaseC = nullptr,
		UClass* BaseD = nullptr);

	TArray<FString> AllNodeClassNames();

extern const TArray<FString> NodeSpecKeys;

extern const TArray<FString> DecoratorSpecKeys;

extern const TArray<FString> ServiceSpecKeys;

extern const TArray<FString> CompositeSpecKeys;

extern const TArray<FString> CompositeNodeSpecKeys;

extern const TArray<FString> CompositeLinkSpecKeys;

	bool ValidateSpecKeys(
		const TSharedPtr<FJsonObject>& Spec,
		const TCHAR* Role,
		const TArray<FString>& Allowed,
		FString& OutCode,
		FString& OutError);

	const TArray<FString>& PropertiesItemKeys();

	const TArray<FString>& BlackboardKeyItemKeys();

	FUnrealMCPResult ValidateSpecKeysResult(
		const TSharedPtr<FJsonObject>& Spec,
		const TCHAR* Role,
		const TArray<FString>& Allowed);

	UClass* ResolveSpecClass(
		const TSharedPtr<FJsonObject>& Spec,
		FString& OutError,
		UClass* BaseA = nullptr,
		UClass* BaseB = nullptr);

	TSharedPtr<FJsonObject> ExportCompositeDecorator(
		const UBehaviorTreeGraphNode_CompositeDecorator* Composite);

	TSharedPtr<FJsonObject> ExportNode(
		UBehaviorTreeGraphNode* Node,
		bool bIncludeProperties,
		bool bIncludeDecorators,
		bool bIncludeServices);

	bool BuildCompositeDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		const TSharedPtr<FJsonObject>& DecoratorSpec,
		FString& OutCode,
		FString& OutError);

	bool BuildNegatedDecorator(
		UBehaviorTree* Tree,
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Owner,
		const TSharedPtr<FJsonObject>& DecoratorSpec,
		FString& OutCode,
		FString& OutError);

	TSharedPtr<FJsonObject> InnerNodeJson(UEdGraphNode* InnerNode);

	UEdGraphPin* FindFreeInput(UEdGraphNode* Target, bool bAllowCreate);

	bool RuntimeOwnerMatches(
		const AActor* Actor,
		const FString& OwnerFilter,
		const FString& ClassFilter);

	bool RuntimeTreeMatches(
		const UBehaviorTreeComponent* Component,
		const FString& TreeFilter);

	TSharedPtr<FJsonObject> RuntimeOwnerJson(const AActor* Actor);

	TSharedPtr<FJsonObject> RuntimeCandidateJson(
		const AActor* Actor,
		const UBehaviorTreeComponent* Component);

	bool ReadJsonNumber(
		const TSharedPtr<FJsonObject>& Source,
		const TCHAR* Field,
		double& OutValue);

	FString JsonValueKind(const TSharedPtr<FJsonValue>& Value);

	UEnum* BlackboardEnumAsset(const UBlackboardKeyType* KeyType);

	UClass* BlackboardBaseClass(const UBlackboardKeyType* KeyType);

	bool ApplyRuntimeBlackboardValue(
		UBlackboardComponent* Component,
		const FBlackboardEntry* Entry,
		const FString& Alias,
		const TSharedPtr<FJsonValue>& Value,
		FString& OutError);

	// BehaviorTreeEditor graph classes have no *_API export macro, so StaticClass/Cast
	// across the module boundary would fail at link time. Resolve every class by path and
	// only use UObject::IsA(UClass*) plus static_cast and virtual base-class calls.
	struct FUnrealMCPBehaviorTreeEditorClasses
	{
		UClass* Graph = nullptr;
		UClass* Schema = nullptr;
		UClass* Root = nullptr;
		UClass* Composite = nullptr;
		UClass* SimpleParallel = nullptr;
		UClass* Task = nullptr;
		UClass* Subtree = nullptr;
		UClass* Decorator = nullptr;
		UClass* CompositeDecorator = nullptr;
		UClass* Service = nullptr;
		UClass* GraphNode = nullptr;
		UClass* DecoratorGraphNode = nullptr;
		UClass* DecoratorGraphLogic = nullptr;
	};

	struct FUnrealMCPBehaviorTreeTreeContext
	{
		int32 MaxDepth = 3;
		int32 MaxNodes = 500;
		int32 Returned = 0;
		double Deadline = 0.0;
		bool bTruncated = false;
		FString StoppedReason;
	};

	struct FUnrealMCPBehaviorTreeAuxOwner
	{
		UBehaviorTreeGraphNode* Owner = nullptr;
		TArray<UBehaviorTreeGraphNode*>* Entries = nullptr;
		int32 Index = INDEX_NONE;
	};

	enum class EUnrealMCPSubtreeWalk : uint8
	{
		None,
		ReachesTarget,
		Cycle,
	};

	struct FUnrealMCPCompositeDecoratorSpec
	{
		UClass* Class = nullptr;
		bool bNegate = false;
		TSharedPtr<FJsonObject> Json;
	};

	FUnrealMCPBehaviorTreeAuxOwner FindAuxOwner(
		UBehaviorTreeGraph* Graph,
		UBehaviorTreeGraphNode* Node);

	EUnrealMCPSubtreeWalk WalkSubtree(
		const UBehaviorTree* Root,
		const UBehaviorTree* Target,
		TSet<const UBehaviorTree*>& Visited,
		int32 Depth,
		TArray<FString>& Chain);
}
