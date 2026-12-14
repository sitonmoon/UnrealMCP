// Shared declarations for _AnimBlueprintHandler. Definitions live in UnrealMCPAnimBlueprintHandler.cpp.
#pragma once

#include "Handlers/Animation/UnrealMCPAnimBlueprintHandler.h"

#include "Animation/AnimComposite.h"
#include "Engine/SkeletalMeshSocket.h"
#include "AnimGraphNode_AimOffsetLookAt.h"
#include "AnimGraphNode_ApplyAdditive.h"
#include "AnimGraphNode_ModifyBone.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "K2Node_CallFunction.h"
#include "K2Node_TransitionRuleGetter.h"
#include "Kismet/KismetMathLibrary.h"
#include "AnimGraphNode_AssetPlayerBase.h"
#include "AnimGraphNode_BlendSpaceEvaluator.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_Inertialization.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "AnimGraphNode_LinkedAnimGraph.h"
#include "AnimGraphNode_LinkedAnimLayer.h"
#include "AnimGraphNode_PoseByName.h"
#include "AnimGraphNode_PoseHandler.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequenceEvaluator.h"
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendListByEnum.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_ComponentToLocalSpace.h"
#include "AnimGraphNode_LocalToComponentSpace.h"
#include "EdGraphSchema_K2.h"
#include "AnimGraphNode_CustomTransitionResult.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimGraphNode_StateResult.h"
#include "AnimGraphNode_TransitionResult.h"
#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimGraphNode_StateMachineBase.h"
#include "AnimStateConduitNode.h"
#include "AnimStateEntryNode.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Animation/Skeleton.h"
#include "AnimationCustomTransitionGraph.h"
#include "AnimationGraph.h"
#include "Animation/AnimLayerInterface.h"
#include "AnimationStateGraph.h"
#include "AnimationStateMachineGraph.h"
#include "AnimationStateMachineSchema.h"
#include "AnimationTransitionGraph.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Utils/UnrealMCPUtils.h"

namespace _AnimBlueprintHandler
{
UAnimBlueprint* Load(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError);

	FUnrealMCPResult BlendPoseNotFoundError(int32 Index, int32 Count);

	FString PreviewMethodToString(EPreviewAnimationBlueprintApplicationMethod Method);

	bool ParsePreviewMethod(
		const FString& Text,
		EPreviewAnimationBlueprintApplicationMethod& OutMethod,
		FString& OutError);

	FString GroupRoleToString(EAnimGroupRole::Type Role);

	FString GroupScopeToString(EAnimSyncGroupScope Scope);

	FString LogicToString(ETransitionLogicType::Type Logic);

	FString GraphKind(UBlueprint* Blueprint, UEdGraph* Graph);

	bool CanAssign(const UAnimGraphNode_AssetPlayerBase* Node);

	bool IsAnimationCompatible(
		const USkeleton* Skeleton,
		const UAnimationAsset* Asset,
		FString& OutCode,
		FString& OutError);

	UAnimationAsset* LoadAnimation(const FString& Path, FString& OutCode, FString& OutError);

	FString LocalOverridePath(const UAnimBlueprint* View, const FGuid& Guid);

	UAnimationAsset* EffectiveAsset(
		UAnimBlueprint* View,
		const UAnimGraphNode_Base* Node,
		bool bInherited);

	void CollectChain(UAnimBlueprint* Root, TArray<UAnimBlueprint*>& Out);

	bool PropertyPinConnected(const UEdGraphNode* Node, const TCHAR* PinName);

	void SetPropertyPin(UEdGraphNode* Node, const TCHAR* PinName, const FString& Value);

	void AppendPlayback(const TSharedPtr<FJsonObject>& Json, const UAnimGraphNode_AssetPlayerBase* Node);

	void AppendLinkedGraph(const TSharedPtr<FJsonObject>& Json, const FAnimNode_LinkedAnimGraph& Node);

	bool ValidateLinkedClass(
		const UAnimBlueprint* AnimBP,
		UClass* InstanceClass,
		FString& OutCode,
		FString& OutError);

	bool SearchGraph(
		UEdGraph* Graph,
		const FGuid& Guid,
		TSet<UEdGraph*>& Seen,
		UEdGraphNode*& OutNode);

	TSharedPtr<FJsonObject> Describe(UAnimBlueprint* AnimBP);

	TSharedPtr<FJsonObject> ListPayload(
		const TSharedPtr<FJsonObject>& Params,
		const UAnimBlueprint* AnimBP,
		const TCHAR* Field,
		const TArray<TSharedPtr<FJsonValue>>& Values);

	bool ParseGroupRole(const FString& Text, EAnimGroupRole::Type& OutRole, FString& OutError);

	bool ParseGroupScope(const FString& Text, EAnimSyncGroupScope& OutScope, FString& OutError);

	bool ParseLogic(const FString& Text, ETransitionLogicType::Type& OutLogic, FString& OutError);

	bool ReadGuid(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		FGuid& OutGuid,
		FString& OutError);

	bool ReadPosition(
		const TSharedPtr<FJsonObject>& Params,
		int32& OutX,
		int32& OutY,
		FString& OutError);

	void NotifyProperty(UObject* Object, FName PropertyName);

	bool ResolveAnimClass(
		const FString& Path,
		UClass* RequiredClass,
		UClass*& OutClass,
		FString& OutCode,
		FString& OutError);

	void WalkGraph(UEdGraph* Graph, TSet<UEdGraph*>& Seen, TFunctionRef<void(UEdGraph*)> Visitor);

	FUnrealMCPResult NodeNotFoundError(
		UAnimBlueprint* Root, const FString& Requested, const FString& Message);

	FUnrealMCPResult PinNotFoundError(
		UEdGraphNode* Node, const FString& PinName, const FString& Message);

	bool IsPoseGraph(const UEdGraph* Graph);

	UEdGraph* FindPoseGraph(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);

	UEdGraph* FindListedGraph(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);

	UAnimationStateMachineGraph* FindOwnedStateMachine(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError);

	bool IsNamedState(const UEdGraphNode* Node);

	UAnimStateNodeBase* FindNamedState(
		UAnimationStateMachineGraph* Machine,
		const FString& Name,
		bool& bAmbiguous);

	void CollectStateNames(UAnimationStateMachineGraph* Machine, TArray<FString>& Out);

	bool StateNameTaken(UAnimationStateMachineGraph* Machine, const FString& Name, const UEdGraphNode* Except);

	void CollectLinkedTransitions(UAnimStateNodeBase* State, TArray<UAnimStateTransitionNode*>& Out);

	UEdGraphNode* PlaceAnimNode(UEdGraph* Graph, const FString& NodeClass, int32 X, int32 Y);

	bool IsPlayerClass(const FString& NodeClass);

	UClass* PlayerNodeClass(const FString& NodeClass);

	void CollectSavePoses(UAnimBlueprint* AnimBP, const FString& Name, TArray<UAnimGraphNode_SaveCachedPose*>& Out);

	void CollectSavePoseNames(UAnimBlueprint* AnimBP, TArray<FString>& Out);

	UEdGraphPin* FindPin(
		UEdGraphNode* Node,
		const FString& PinName,
		EEdGraphPinDirection Preferred,
		FString& OutCode,
		FString& OutError);

	bool PinsLinked(const UEdGraphPin* PinA, const UEdGraphPin* PinB);

	FString BindingText(const UAnimGraphNode_Base* AnimNode, const FName PropertyName);

	TSharedPtr<FJsonObject> NodeToJson(UEdGraphNode* Node, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	bool IsProtectedNode(const UEdGraphNode* Node);

	TSharedPtr<FJsonObject> TransitionToJson(UAnimStateTransitionNode* Transition);

	TSharedPtr<FJsonObject> StatePayload(UAnimStateNodeBase* State);

	TSharedPtr<FJsonObject> BlendLayersPayload(UAnimGraphNode_LayeredBoneBlend* Blend);

	UEdGraphPin* FindBlendPosePin(UAnimGraphNode_LayeredBoneBlend* Blend, int32 Index);

	UEdGraphPin* FindBlendListPosePin(UEdGraphNode* Node, int32 Index);

	bool LayerExists(UAnimBlueprint* AnimBP, UClass* InterfaceClass, const FName LayerName);

	void CollectLayerNames(
		UAnimBlueprint* AnimBP,
		UClass* InterfaceClass,
		TArray<FString>& Out);

	void RefreshLayerGuid(UAnimBlueprint* AnimBP, UAnimGraphNode_LinkedAnimLayer* Layer);

	UEnum* LoadEnum(const FString& Path, FString& OutCode, FString& OutError);

	bool BindEnumPoses(UAnimGraphNode_BlendListByEnum* Node, UEnum* Enum, FString& OutCode, FString& OutError);

	bool SamePinType(const FEdGraphPinType& Left, const FEdGraphPinType& Right);

	bool FindMemberPinType(UAnimBlueprint* AnimBP, const FName Name, FEdGraphPinType& OutType);

	FProperty* FindNodeStructProperty(UAnimGraphNode_Base* AnimNode, const FName PropertyName);

	FUnrealMCPResult Finish(
		UAnimBlueprint* AnimBP,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload,
		bool bNewAsset,
		bool bCompile);

	bool LoadOwnedNode(
		const TSharedPtr<FJsonObject>& Params,
		UAnimBlueprint*& OutBlueprint,
		UEdGraphNode*& OutNode,
		FString& OutCode,
		FString& OutError);

	struct FContext
	{
		UAnimBlueprint* View = nullptr;
		UAnimBlueprint* Owner = nullptr;
		bool bInherited = false;
		FString Graph;
		FString StateMachine;
		FString State;
	};

	struct FIndex
	{
		TArray<TSharedPtr<FJsonValue>> Graphs;
		TArray<TSharedPtr<FJsonValue>> StateMachines;
		TArray<TSharedPtr<FJsonValue>> Players;
		TArray<TSharedPtr<FJsonValue>> Slots;
		TArray<TSharedPtr<FJsonValue>> Layers;
	};

	struct FFoundNode
	{
		UEdGraphNode* Node = nullptr;
		UAnimBlueprint* Owner = nullptr;
		bool bInherited = false;
	};

	struct FGraphRef
	{
		UEdGraph* Graph = nullptr;
		bool bInherited = false;
	};

	template <typename NodeType>
	NodeType* PlaceNode(UEdGraph* Graph, int32 X, int32 Y)
	{
		FGraphNodeCreator<NodeType> Creator(*Graph);
		NodeType* Node = Creator.CreateNode(false);
		Node->NodePosX = X;
		Node->NodePosY = Y;
		Creator.Finalize();
		return Node;
	};

	struct FRuleSpec
	{
		ETransitionGetter::Type GetterType = ETransitionGetter::AnimationAsset_GetTimeFromEnd;
		bool bNeedsPlayer = false;
		bool bStateWeight = false;
		FName CompareFunction;
		double Threshold = 0.0;
		FString Getter;
		FString Compare;
	};

	template <typename StateType>
	FUnrealMCPResult AddNamedState(
		UAnimBlueprint* AnimBP,
		UAnimationStateMachineGraph* Machine,
		const TSharedPtr<FJsonObject>& Params,
		const FString& Name,
		int32 X,
		int32 Y,
		FString& OutError)
	{
		if (StateNameTaken(Machine, Name, nullptr))
		{
			return FUnrealMCPResult::Error(TEXT("StateExists"), FString::Printf(TEXT("State '%s' already exists"), *Name));
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, OutError))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), OutError);
		}
		StateType* Template = NewObject<StateType>(Machine);
		StateType* Node = FEdGraphSchemaAction_NewStateNode::SpawnNodeFromTemplate<StateType>(Machine, Template, FVector2D(X, Y), false);
		if (!Node)
		{
			return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to create the state"));
		}
		Node->OnRenameNode(Name);
		if (Node->GetStateName() != Name)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("State name '%s' was rejected"), *Name));
		}
		return Finish(AnimBP, Params, StatePayload(Node), false, true);
	};

	TSharedPtr<FJsonObject> PlayerToJson(
		UAnimGraphNode_AssetPlayerBase* Node,
		const FContext& Context);

	TArray<TSharedPtr<FJsonValue>> DirectPlayers(
		UEdGraph* Graph,
		FContext Context);

	TSharedPtr<FJsonObject> StateMachineToJson(
		UAnimationStateMachineGraph* Graph,
		const FContext& Context);

	void Visit(
		UEdGraph* Graph,
		FContext Context,
		TSet<UEdGraph*>& Seen,
		FIndex& Out);

	void BuildIndex(UAnimBlueprint* Root, FIndex& Out);

	bool FindNode(UAnimBlueprint* Root, const FGuid& Guid, FFoundNode& Out);

	void CollectGraphsByName(
		UAnimBlueprint* Root,
		const FString& Name,
		TArray<FGraphRef>& Out);

	void CollectAllGraphs(
		UAnimBlueprint* Root,
		TArray<FGraphRef>& Out);

	bool ReadRuleSpec(
		const TSharedPtr<FJsonObject>& Params,
		FRuleSpec& Out,
		FString& OutCode,
		FString& OutError);

	bool WriteRule(
		UAnimBlueprint* AnimBP,
		UEdGraph* RuleGraph,
		const FRuleSpec& Spec,
		UAnimGraphNode_AssetPlayerBase* Player,
		UAnimStateNode* State,
		FString& OutCode,
		FString& OutError);
}
