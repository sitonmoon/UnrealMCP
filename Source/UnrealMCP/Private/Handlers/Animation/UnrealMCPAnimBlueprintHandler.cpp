#include "Handlers/Animation/UnrealMCPAnimBlueprintHandler.h"
#include "Handlers/Animation/UnrealMCPAnimBlueprintHandlerShared.h"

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
	FUnrealMCPResult BlendPoseNotFoundError(int32 Index, int32 Count){
		TArray<FString> Candidates;
		for (int32 Candidate = 0; Candidate < Count && Candidates.Num() < 5; ++Candidate)
		{
			Candidates.Add(FString::FromInt(Candidate));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(TEXT("blend_pose"), FString::FromInt(Index), Candidates);
		Details->SetNumberField(TEXT("requested_index"), Index);
		Details->SetNumberField(TEXT("pose_count"), Count);
		return FUnrealMCPResult::Error(
			TEXT("BlendPoseNotFound"),
			FString::Printf(TEXT("Blend pose %d was not found (%d poses)"), Index, Count),
			Details);
	}

	UAnimBlueprint* Load(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError){
		return FUnrealMCPUtils::LoadExactAsset<UAnimBlueprint>(Params, TEXT("NotAnimBlueprint"), OutCode, OutError);
	}

	FString PreviewMethodToString(EPreviewAnimationBlueprintApplicationMethod Method){
		return Method == EPreviewAnimationBlueprintApplicationMethod::LinkedAnimGraph
			? TEXT("linked_anim_graph")
			: TEXT("linked_layers");
	}

	bool ParsePreviewMethod(
		const FString& Text,
		EPreviewAnimationBlueprintApplicationMethod& OutMethod,
		FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("linked_layers"))
		{
			OutMethod = EPreviewAnimationBlueprintApplicationMethod::LinkedLayers;
		}
		else if (Key == TEXT("linked_anim_graph"))
		{
			OutMethod = EPreviewAnimationBlueprintApplicationMethod::LinkedAnimGraph;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown preview_method '%s'"), *Text);
			return false;
		}
		return true;
	}

	FString GroupRoleToString(EAnimGroupRole::Type Role){
		switch (Role)
		{
		case EAnimGroupRole::AlwaysFollower:
			return TEXT("always_follower");
		case EAnimGroupRole::AlwaysLeader:
			return TEXT("always_leader");
		case EAnimGroupRole::TransitionLeader:
			return TEXT("transition_leader");
		case EAnimGroupRole::TransitionFollower:
			return TEXT("transition_follower");
		case EAnimGroupRole::CanBeLeader:
		default:
			return TEXT("can_be_leader");
		}
	}

	FString GroupScopeToString(EAnimSyncGroupScope Scope){
		return Scope == EAnimSyncGroupScope::Component ? TEXT("component") : TEXT("local");
	}

	FString LogicToString(ETransitionLogicType::Type Logic){
		switch (Logic)
		{
		case ETransitionLogicType::TLT_Inertialization:
			return TEXT("inertialization");
		case ETransitionLogicType::TLT_Custom:
			return TEXT("custom");
		case ETransitionLogicType::TLT_StandardBlend:
		default:
			return TEXT("standard_blend");
		}
	}

	FString GraphKind(UBlueprint* Blueprint, UEdGraph* Graph){
		if (Graph->IsA<UAnimationStateMachineGraph>())
		{
			return TEXT("state_machine");
		}
		if (Graph->IsA<UAnimationCustomTransitionGraph>())
		{
			return TEXT("custom_transition");
		}
		if (Graph->IsA<UAnimationTransitionGraph>())
		{
			return TEXT("transition");
		}
		if (Graph->IsA<UAnimationStateGraph>())
		{
			return TEXT("state");
		}
		if (Graph->IsA<UAnimationGraph>())
		{
			return TEXT("anim");
		}
		if (Blueprint)
		{
			if (Blueprint->FunctionGraphs.Contains(Graph))
			{
				return TEXT("function");
			}
			if (Blueprint->MacroGraphs.Contains(Graph))
			{
				return TEXT("macro");
			}
			if (Blueprint->UbergraphPages.Contains(Graph))
			{
				return TEXT("event");
			}
		}
		return TEXT("graph");
	}

	bool CanAssign(const UAnimGraphNode_AssetPlayerBase* Node){
		if (!Node)
		{
			return false;
		}
		const UClass* Class = Node->GetClass();
		return Class->IsChildOf(UAnimGraphNode_SequencePlayer::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_SequenceEvaluator::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_BlendSpacePlayer::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_BlendSpaceEvaluator::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_AimOffsetLookAt::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_RotationOffsetBlendSpace::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_PoseHandler::StaticClass())
			|| Class->IsChildOf(UAnimGraphNode_PoseByName::StaticClass());
	}

	bool IsAnimationCompatible(
		const USkeleton* Skeleton,
		const UAnimationAsset* Asset,
		FString& OutCode,
		FString& OutError){
		if (!Skeleton)
		{
			OutCode = TEXT("SkeletonMissing");
			OutError = TEXT("Anim Blueprint has no target skeleton");
			return false;
		}
		const USkeleton* AssetSkeleton = Asset ? Asset->GetSkeleton() : nullptr;
		if (!AssetSkeleton || !Skeleton->IsCompatible(AssetSkeleton))
		{
			OutCode = TEXT("SkeletonMismatch");
			OutError = FString::Printf(
				TEXT("Animation '%s' uses a different skeleton"),
				Asset ? *Asset->GetPathName() : TEXT(""));
			return false;
		}
		return true;
	}

	UAnimationAsset* LoadAnimation(const FString& Path, FString& OutCode, FString& OutError){
		if (Path.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("animation is required");
			return nullptr;
		}
		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = TEXT("AnimationNotFound");
			return nullptr;
		}
		UAnimationAsset* Asset = Cast<UAnimationAsset>(Object);
		if (!Asset)
		{
			OutCode = TEXT("NotAnimation");
			OutError = FString::Printf(TEXT("Asset '%s' is not an animation"), *Path);
			return nullptr;
		}
		return Asset;
	}

	FString LocalOverridePath(const UAnimBlueprint* View, const FGuid& Guid){
		if (!View)
		{
			return FString();
		}
		const FAnimParentNodeAssetOverride* Found = View->ParentAssetOverrides.FindByPredicate(
			[&Guid](const FAnimParentNodeAssetOverride& Item)
			{
				return Item.ParentNodeGuid == Guid;
			});
		return Found ? FUnrealMCPUtils::AssetPathOrEmpty(Found->NewAsset) : FString();
	}

	UAnimationAsset* EffectiveAsset(
		UAnimBlueprint* View,
		const UAnimGraphNode_Base* Node,
		bool bInherited){
		UAnimationAsset* Authored = Node ? Node->GetAnimationAsset() : nullptr;
		if (!bInherited || !View || !Node)
		{
			return Authored;
		}
		if (FAnimParentNodeAssetOverride* Override = View->GetAssetOverrideForNode(Node->NodeGuid, false))
		{
			return Override->NewAsset;
		}
		return Authored;
	}

	void CollectChain(UAnimBlueprint* Root, TArray<UAnimBlueprint*>& Out){
		TSet<const UAnimBlueprint*> Seen;
		for (UAnimBlueprint* Current = Root; Current && !Seen.Contains(Current);)
		{
			Seen.Add(Current);
			Out.Add(Current);
			UAnimBlueprint* Next = nullptr;
			if (Current->ParentClass)
			{
				Next = Cast<UAnimBlueprint>(Current->ParentClass->ClassGeneratedBy);
			}
			Current = Next;
		}
	}

	bool PropertyPinConnected(const UEdGraphNode* Node, const TCHAR* PinName){
		if (!Node)
		{
			return false;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bOrphanedPin && Pin->LinkedTo.Num() > 0 && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	void SetPropertyPin(UEdGraphNode* Node, const TCHAR* PinName, const FString& Value){
		if (!Node)
		{
			return;
		}
		const UEdGraphSchema* Schema = Node->GetSchema();
		if (!Schema)
		{
			return;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bOrphanedPin && Pin->LinkedTo.Num() == 0 && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				Schema->TrySetDefaultValue(*Pin, Value);
			}
		}
	}

	void AppendPlayback(const TSharedPtr<FJsonObject>& Json, const UAnimGraphNode_AssetPlayerBase* Node){
		if (const UAnimGraphNode_SequencePlayer* Sequence = Cast<UAnimGraphNode_SequencePlayer>(Node))
		{
			Json->SetBoolField(TEXT("loop"), Sequence->Node.bLoopAnimation);
			Json->SetNumberField(TEXT("play_rate"), Sequence->Node.PlayRate);
			Json->SetNumberField(TEXT("start_position"), Sequence->Node.StartPosition);
		}
		else if (const UAnimGraphNode_BlendSpacePlayer* Blend = Cast<UAnimGraphNode_BlendSpacePlayer>(Node))
		{
			Json->SetNumberField(TEXT("x"), Blend->Node.X);
			Json->SetNumberField(TEXT("y"), Blend->Node.Y);
			Json->SetNumberField(TEXT("z"), Blend->Node.Z);
			Json->SetBoolField(TEXT("loop"), Blend->Node.bLoop);
			Json->SetNumberField(TEXT("play_rate"), Blend->Node.PlayRate);
		}
		else if (const UAnimGraphNode_SequenceEvaluator* Evaluator = Cast<UAnimGraphNode_SequenceEvaluator>(Node))
		{
			Json->SetNumberField(TEXT("explicit_time"), Evaluator->Node.ExplicitTime);
			Json->SetBoolField(TEXT("loop"), Evaluator->Node.bShouldLoop);
			Json->SetBoolField(TEXT("teleport"), Evaluator->Node.bTeleportToExplicitTime);
			Json->SetNumberField(TEXT("start_position"), Evaluator->Node.StartPosition);
		}
		else if (const UAnimGraphNode_AimOffsetLookAt* Aim = Cast<UAnimGraphNode_AimOffsetLookAt>(Node))
		{
			Json->SetStringField(TEXT("source_socket"), Aim->Node.SourceSocketName.ToString());
			Json->SetStringField(TEXT("pivot_socket"), Aim->Node.PivotSocketName.ToString());
			Json->SetObjectField(TEXT("look_at"), FUnrealMCPUtils::VectorToJson(Aim->Node.LookAtLocation));
			Json->SetNumberField(TEXT("alpha"), Aim->Node.Alpha);
		}
	}

	void AppendLinkedGraph(const TSharedPtr<FJsonObject>& Json, const FAnimNode_LinkedAnimGraph& Node){
		TArray<TSharedPtr<FJsonValue>> Poses;
		for (const FName& PoseName : Node.InputPoseNames)
		{
			Poses.Add(MakeShared<FJsonValueString>(PoseName.ToString()));
		}
		Json->SetArrayField(TEXT("input_poses"), Poses);
		Json->SetBoolField(TEXT("receive_notifies"), Node.bReceiveNotifiesFromLinkedInstances != 0);
		Json->SetBoolField(TEXT("propagate_notifies"), Node.bPropagateNotifiesToLinkedInstances != 0);
	}

	bool ValidateLinkedClass(
		const UAnimBlueprint* AnimBP,
		UClass* InstanceClass,
		FString& OutCode,
		FString& OutError){
		if (!InstanceClass)
		{
			return true;
		}
		if (InstanceClass == AnimBP->GeneratedClass || InstanceClass->ClassGeneratedBy == AnimBP)
		{
			OutCode = TEXT("LinkedSelf");
			OutError = TEXT("An Anim Blueprint cannot link itself");
			return false;
		}
		if (const UAnimBlueprintGeneratedClass* Generated = Cast<UAnimBlueprintGeneratedClass>(InstanceClass))
		{
			const USkeleton* OtherSkeleton = Generated->GetTargetSkeleton();
			if (AnimBP->TargetSkeleton && OtherSkeleton && !AnimBP->TargetSkeleton->IsCompatible(OtherSkeleton))
			{
				OutCode = TEXT("SkeletonMismatch");
				OutError = TEXT("Linked Anim Graph uses a different skeleton");
				return false;
			}
		}
		return true;
	}

	TSharedPtr<FJsonObject> PlayerToJson(
		UAnimGraphNode_AssetPlayerBase* Node,
		const FContext& Context){
		const UAnimationAsset* Authored = Node->GetAnimationAsset();
		const UAnimationAsset* Effective = EffectiveAsset(Context.View, Node, Context.bInherited);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Json->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		Json->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		Json->SetStringField(TEXT("graph"), Context.Graph);
		Json->SetStringField(TEXT("state_machine"), Context.StateMachine);
		Json->SetStringField(TEXT("state"), Context.State);
		Json->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Effective));
		Json->SetStringField(TEXT("authored"), FUnrealMCPUtils::AssetPathOrEmpty(Authored));
		Json->SetStringField(TEXT("override"), LocalOverridePath(Context.View, Node->NodeGuid));
		Json->SetStringField(TEXT("sync_group"), Node->SyncGroup.GroupName.ToString());
		Json->SetStringField(TEXT("sync_role"), GroupRoleToString(Node->SyncGroup.GroupRole));
		Json->SetStringField(TEXT("sync_scope"), GroupScopeToString(Node->SyncGroup.GroupScope));
		Json->SetBoolField(TEXT("inherited"), Context.bInherited);
		Json->SetBoolField(TEXT("assignable"), !Context.bInherited && CanAssign(Node));
		Json->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());
		AppendPlayback(Json, Node);
		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> DirectPlayers(
		UEdGraph* Graph,
		FContext Context){
		TArray<TSharedPtr<FJsonValue>> Values;
		if (!Graph)
		{
			return Values;
		}
		Context.Graph = Graph->GetName();
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(Node))
			{
				Values.Add(MakeShared<FJsonValueObject>(PlayerToJson(Player, Context)));
			}
		}
		return Values;
	}

	TSharedPtr<FJsonObject> StateMachineToJson(
		UAnimationStateMachineGraph* Graph,
		const FContext& Context){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Graph->GetName());
		Json->SetStringField(TEXT("guid"), Graph->OwnerAnimGraphNode ? Graph->OwnerAnimGraphNode->NodeGuid.ToString() : FString());
		Json->SetStringField(TEXT("graph"), Graph->GetName());
		Json->SetBoolField(TEXT("inherited"), Context.bInherited);
		Json->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());

		FString Entry;
		if (Graph->EntryNode)
		{
			if (const UAnimStateNodeBase* Next = Cast<UAnimStateNodeBase>(Graph->EntryNode->GetOutputNode()))
			{
				Entry = Next->GetStateName();
			}
		}
		Json->SetStringField(TEXT("entry"), Entry);

		TArray<TSharedPtr<FJsonValue>> States;
		TArray<TSharedPtr<FJsonValue>> Conduits;
		TArray<TSharedPtr<FJsonValue>> Transitions;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UAnimStateNode* State = Cast<UAnimStateNode>(Node))
			{
				FContext StateContext = Context;
				StateContext.State = State->GetStateName();
				TSharedPtr<FJsonObject> StateJson = MakeShared<FJsonObject>();
				StateJson->SetStringField(TEXT("name"), StateContext.State);
				StateJson->SetStringField(TEXT("guid"), State->NodeGuid.ToString());
				StateJson->SetStringField(
					TEXT("type"),
					State->StateType == AST_BlendGraph ? TEXT("blend_graph") : TEXT("single_animation"));
				StateJson->SetStringField(TEXT("entered"), State->StateEntered.NotifyName.ToString());
				StateJson->SetStringField(TEXT("left"), State->StateLeft.NotifyName.ToString());
				StateJson->SetStringField(TEXT("fully_blended"), State->StateFullyBlended.NotifyName.ToString());
				StateJson->SetBoolField(TEXT("always_reset"), State->bAlwaysResetOnEntry);
				StateJson->SetArrayField(TEXT("players"), DirectPlayers(State->BoundGraph, StateContext));
				States.Add(MakeShared<FJsonValueObject>(StateJson));
			}
			else if (UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Node))
			{
				TSharedPtr<FJsonObject> ConduitJson = MakeShared<FJsonObject>();
				ConduitJson->SetStringField(TEXT("name"), Conduit->GetStateName());
				ConduitJson->SetStringField(TEXT("guid"), Conduit->NodeGuid.ToString());
				ConduitJson->SetStringField(TEXT("rule_graph"), Conduit->BoundGraph ? Conduit->BoundGraph->GetName() : FString());
				Conduits.Add(MakeShared<FJsonValueObject>(ConduitJson));
			}
			else if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				const UAnimStateNodeBase* Previous = Transition->GetPreviousState();
				const UAnimStateNodeBase* Next = Transition->GetNextState();
				TSharedPtr<FJsonObject> TransitionJson = MakeShared<FJsonObject>();
				TransitionJson->SetStringField(TEXT("guid"), Transition->NodeGuid.ToString());
				TransitionJson->SetStringField(TEXT("from"), Previous ? Previous->GetStateName() : FString());
				TransitionJson->SetStringField(TEXT("to"), Next ? Next->GetStateName() : FString());
				TransitionJson->SetNumberField(TEXT("priority"), Transition->PriorityOrder);
				TransitionJson->SetNumberField(TEXT("crossfade_duration"), Transition->CrossfadeDuration);
				TransitionJson->SetStringField(TEXT("blend_mode"), FUnrealMCPUtils::BlendOptionToString(Transition->BlendMode));
				TransitionJson->SetStringField(TEXT("logic"), LogicToString(Transition->LogicType));
				TransitionJson->SetBoolField(TEXT("bidirectional"), Transition->Bidirectional);
				TransitionJson->SetBoolField(TEXT("automatic"), Transition->bAutomaticRuleBasedOnSequencePlayerInState);
				TransitionJson->SetStringField(TEXT("rule_graph"), Transition->BoundGraph ? Transition->BoundGraph->GetName() : FString());
				Transitions.Add(MakeShared<FJsonValueObject>(TransitionJson));
			}
		}
		Json->SetArrayField(TEXT("states"), States);
		Json->SetArrayField(TEXT("conduits"), Conduits);
		Json->SetArrayField(TEXT("transitions"), Transitions);
		return Json;
	}

	void Visit(
		UEdGraph* Graph,
		FContext Context,
		TSet<UEdGraph*>& Seen,
		FIndex& Out){
		if (!Graph || Seen.Contains(Graph))
		{
			return;
		}
		Seen.Add(Graph);
		Context.Graph = Graph->GetName();

		TSharedPtr<FJsonObject> GraphJson = MakeShared<FJsonObject>();
		GraphJson->SetStringField(TEXT("name"), Context.Graph);
		GraphJson->SetStringField(TEXT("kind"), GraphKind(Context.Owner, Graph));
		GraphJson->SetBoolField(TEXT("inherited"), Context.bInherited);
		GraphJson->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());
		Out.Graphs.Add(MakeShared<FJsonValueObject>(GraphJson));

		if (UAnimationStateMachineGraph* Machine = Cast<UAnimationStateMachineGraph>(Graph))
		{
			if (Context.StateMachine.IsEmpty())
			{
				Context.StateMachine = Context.Graph;
			}
			Out.StateMachines.Add(MakeShared<FJsonValueObject>(StateMachineToJson(Machine, Context)));
		}

		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			if (UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(Node))
			{
				Out.Players.Add(MakeShared<FJsonValueObject>(PlayerToJson(Player, Context)));
			}
			if (UAnimGraphNode_Slot* Slot = Cast<UAnimGraphNode_Slot>(Node))
			{
				TSharedPtr<FJsonObject> SlotJson = MakeShared<FJsonObject>();
				SlotJson->SetStringField(TEXT("guid"), Slot->NodeGuid.ToString());
				SlotJson->SetStringField(TEXT("slot"), Slot->Node.SlotName.ToString());
				SlotJson->SetBoolField(TEXT("always_update_source"), Slot->Node.bAlwaysUpdateSourcePose);
				SlotJson->SetStringField(TEXT("graph"), Context.Graph);
				SlotJson->SetStringField(TEXT("state_machine"), Context.StateMachine);
				SlotJson->SetStringField(TEXT("state"), Context.State);
				SlotJson->SetBoolField(TEXT("inherited"), Context.bInherited);
				SlotJson->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());
				Out.Slots.Add(MakeShared<FJsonValueObject>(SlotJson));
			}
			if (UAnimGraphNode_LinkedAnimLayer* Layer = Cast<UAnimGraphNode_LinkedAnimLayer>(Node))
			{
				TSharedPtr<FJsonObject> LayerJson = MakeShared<FJsonObject>();
				LayerJson->SetStringField(TEXT("kind"), TEXT("linked_anim_layer"));
				LayerJson->SetStringField(TEXT("guid"), Layer->NodeGuid.ToString());
				LayerJson->SetStringField(TEXT("title"), Layer->GetNodeTitle(ENodeTitleType::ListView).ToString());
				LayerJson->SetStringField(TEXT("graph"), Context.Graph);
				LayerJson->SetStringField(TEXT("interface"), Layer->Node.Interface ? Layer->Node.Interface->GetPathName() : FString());
				LayerJson->SetStringField(TEXT("layer"), Layer->Node.Layer.ToString());
				LayerJson->SetStringField(TEXT("instance_class"), Layer->Node.InstanceClass ? Layer->Node.InstanceClass->GetPathName() : FString());
				LayerJson->SetStringField(TEXT("tag"), Layer->Node.Tag.ToString());
				LayerJson->SetBoolField(TEXT("inherited"), Context.bInherited);
				LayerJson->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());
				Out.Layers.Add(MakeShared<FJsonValueObject>(LayerJson));
			}
			else if (UAnimGraphNode_LinkedAnimGraph* Linked = Cast<UAnimGraphNode_LinkedAnimGraph>(Node))
			{
				TSharedPtr<FJsonObject> LayerJson = MakeShared<FJsonObject>();
				LayerJson->SetStringField(TEXT("kind"), TEXT("linked_anim_graph"));
				LayerJson->SetStringField(TEXT("guid"), Linked->NodeGuid.ToString());
				LayerJson->SetStringField(TEXT("title"), Linked->GetNodeTitle(ENodeTitleType::ListView).ToString());
				LayerJson->SetStringField(TEXT("graph"), Context.Graph);
				LayerJson->SetStringField(TEXT("instance_class"), Linked->Node.InstanceClass ? Linked->Node.InstanceClass->GetPathName() : FString());
				LayerJson->SetStringField(TEXT("tag"), Linked->Node.Tag.ToString());
				AppendLinkedGraph(LayerJson, Linked->Node);
				LayerJson->SetBoolField(TEXT("inherited"), Context.bInherited);
				LayerJson->SetStringField(TEXT("owner"), Context.Owner ? Context.Owner->GetPathName() : FString());
				Out.Layers.Add(MakeShared<FJsonValueObject>(LayerJson));
			}

			if (UAnimGraphNode_StateMachineBase* MachineNode = Cast<UAnimGraphNode_StateMachineBase>(Node))
			{
				FContext Child = Context;
				Child.State.Empty();
				if (MachineNode->EditorStateMachineGraph)
				{
					Child.StateMachine = MachineNode->EditorStateMachineGraph->GetName();
				}
				Visit(MachineNode->EditorStateMachineGraph, Child, Seen, Out);
			}
			if (UAnimStateNode* StateNode = Cast<UAnimStateNode>(Node))
			{
				FContext Child = Context;
				Child.State = StateNode->GetStateName();
				Visit(StateNode->BoundGraph, Child, Seen, Out);
			}
			if (UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Node))
			{
				Visit(Conduit->BoundGraph, Context, Seen, Out);
			}
			if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				Visit(Transition->BoundGraph, Context, Seen, Out);
				Visit(Transition->CustomTransitionGraph, Context, Seen, Out);
			}
		}
	}

	void BuildIndex(UAnimBlueprint* Root, FIndex& Out){
		TArray<UAnimBlueprint*> Chain;
		CollectChain(Root, Chain);
		for (UAnimBlueprint* Current : Chain)
		{
			FContext Context;
			Context.View = Root;
			Context.Owner = Current;
			Context.bInherited = Current != Root;
			TSet<UEdGraph*> Seen;
			TArray<UEdGraph*> Graphs;
			Current->GetAllGraphs(Graphs);
			for (UEdGraph* Graph : Graphs)
			{
				Visit(Graph, Context, Seen, Out);
			}
		}
	}

	bool SearchGraph(
		UEdGraph* Graph,
		const FGuid& Guid,
		TSet<UEdGraph*>& Seen,
		UEdGraphNode*& OutNode){
		if (!Graph || Seen.Contains(Graph))
		{
			return false;
		}
		Seen.Add(Graph);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			if (Node->NodeGuid == Guid)
			{
				OutNode = Node;
				return true;
			}
			if (UAnimGraphNode_StateMachineBase* MachineNode = Cast<UAnimGraphNode_StateMachineBase>(Node))
			{
				if (SearchGraph(MachineNode->EditorStateMachineGraph, Guid, Seen, OutNode))
				{
					return true;
				}
			}
			if (UAnimStateNode* StateNode = Cast<UAnimStateNode>(Node))
			{
				if (SearchGraph(StateNode->BoundGraph, Guid, Seen, OutNode))
				{
					return true;
				}
			}
			if (UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Node))
			{
				if (SearchGraph(Conduit->BoundGraph, Guid, Seen, OutNode))
				{
					return true;
				}
			}
			if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				if (SearchGraph(Transition->BoundGraph, Guid, Seen, OutNode)
					|| SearchGraph(Transition->CustomTransitionGraph, Guid, Seen, OutNode))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool FindNode(UAnimBlueprint* Root, const FGuid& Guid, FFoundNode& Out){
		TArray<UAnimBlueprint*> Chain;
		CollectChain(Root, Chain);
		for (UAnimBlueprint* Current : Chain)
		{
			TSet<UEdGraph*> Seen;
			TArray<UEdGraph*> Graphs;
			Current->GetAllGraphs(Graphs);
			for (UEdGraph* Graph : Graphs)
			{
				UEdGraphNode* Node = nullptr;
				if (SearchGraph(Graph, Guid, Seen, Node))
				{
					Out.Node = Node;
					Out.Owner = Current;
					Out.bInherited = Current != Root;
					return true;
				}
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> Describe(UAnimBlueprint* AnimBP){
		FIndex Index;
		BuildIndex(AnimBP, Index);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetStringField(TEXT("name"), AnimBP->GetName());
		Payload->SetStringField(TEXT("blueprint_type"), FUnrealMCPUtils::BlueprintTypeToString(static_cast<EBlueprintType>(AnimBP->BlueprintType)));
		Payload->SetBoolField(TEXT("is_interface"), AnimBP->BlueprintType == BPTYPE_Interface);
		Payload->SetStringField(TEXT("parent_class"), AnimBP->ParentClass ? AnimBP->ParentClass->GetPathName() : FString());
		Payload->SetStringField(TEXT("generated_class"), AnimBP->GeneratedClass ? AnimBP->GeneratedClass->GetPathName() : FString());
		Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(AnimBP->TargetSkeleton));
		Payload->SetStringField(TEXT("preview_mesh"), FUnrealMCPUtils::AssetPathOrEmpty(static_cast<const UAnimBlueprint*>(AnimBP)->GetPreviewMesh()));
		Payload->SetStringField(TEXT("preview_animation_blueprint"), FUnrealMCPUtils::AssetPathOrEmpty(AnimBP->GetPreviewAnimationBlueprint()));
		Payload->SetStringField(TEXT("preview_method"), PreviewMethodToString(AnimBP->GetPreviewAnimationBlueprintApplicationMethod()));
		Payload->SetStringField(TEXT("preview_tag"), AnimBP->GetPreviewAnimationBlueprintTag().ToString());
		Payload->SetBoolField(TEXT("use_multi_threaded_animation_update"), AnimBP->bUseMultiThreadedAnimationUpdate);
		Payload->SetBoolField(TEXT("warn_about_blueprint_usage"), AnimBP->bWarnAboutBlueprintUsage);

		TArray<TSharedPtr<FJsonValue>> Groups;
		for (const FAnimGroupInfo& Group : AnimBP->Groups)
		{
			TSharedPtr<FJsonObject> GroupJson = MakeShared<FJsonObject>();
			GroupJson->SetStringField(TEXT("name"), Group.Name.ToString());
			GroupJson->SetObjectField(TEXT("color"), FUnrealMCPUtils::ColorToJson(Group.Color));
			Groups.Add(MakeShared<FJsonValueObject>(GroupJson));
		}
		Payload->SetArrayField(TEXT("groups"), Groups);
		Payload->SetNumberField(TEXT("graph_count"), Index.Graphs.Num());
		Payload->SetNumberField(TEXT("state_machine_count"), Index.StateMachines.Num());
		Payload->SetNumberField(TEXT("player_count"), Index.Players.Num());
		Payload->SetNumberField(TEXT("slot_count"), Index.Slots.Num());
		Payload->SetNumberField(TEXT("layer_count"), Index.Layers.Num());
		Payload->SetNumberField(TEXT("override_count"), AnimBP->ParentAssetOverrides.Num());
		return Payload;
	}

	TSharedPtr<FJsonObject> ListPayload(
		const TSharedPtr<FJsonObject>& Params,
		const UAnimBlueprint* AnimBP,
		const TCHAR* Field,
		const TArray<TSharedPtr<FJsonValue>>& Values){
		const int32 Total = Values.Num();
		const int32 Offset = FMath::Clamp(FUnrealMCPUtils::GetIntParam(Params, TEXT("offset"), 0), 0, Total);
		const int32 Limit = FMath::Clamp(FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), 0), 0, 2000);
		const int32 PageCount = Limit > 0 ? FMath::Min(Limit, Total - Offset) : Total - Offset;
		TArray<TSharedPtr<FJsonValue>> Page;
		Page.Reserve(PageCount);
		for (int32 Index = Offset; Index < Offset + PageCount; ++Index)
		{
			Page.Add(Values[Index]);
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetArrayField(Field, Page);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), Offset);
		Payload->SetNumberField(TEXT("count"), Page.Num());
		Payload->SetBoolField(TEXT("truncated"), Offset + PageCount < Total);
		return Payload;
	}

	bool ParseGroupRole(const FString& Text, EAnimGroupRole::Type& OutRole, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("can_be_leader"))
		{
			OutRole = EAnimGroupRole::CanBeLeader;
		}
		else if (Key == TEXT("always_leader"))
		{
			OutRole = EAnimGroupRole::AlwaysLeader;
		}
		else if (Key == TEXT("always_follower"))
		{
			OutRole = EAnimGroupRole::AlwaysFollower;
		}
		else if (Key == TEXT("transition_leader"))
		{
			OutRole = EAnimGroupRole::TransitionLeader;
		}
		else if (Key == TEXT("transition_follower"))
		{
			OutRole = EAnimGroupRole::TransitionFollower;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown sync_role '%s'"), *Text);
			return false;
		}
		return true;
	}

	bool ParseGroupScope(const FString& Text, EAnimSyncGroupScope& OutScope, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("local"))
		{
			OutScope = EAnimSyncGroupScope::Local;
		}
		else if (Key == TEXT("component"))
		{
			OutScope = EAnimSyncGroupScope::Component;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown sync_scope '%s'"), *Text);
			return false;
		}
		return true;
	}

	bool ParseLogic(const FString& Text, ETransitionLogicType::Type& OutLogic, FString& OutError){
		const FString Key = Text.ToLower();
		if (Key == TEXT("standard_blend"))
		{
			OutLogic = ETransitionLogicType::TLT_StandardBlend;
		}
		else if (Key == TEXT("inertialization"))
		{
			OutLogic = ETransitionLogicType::TLT_Inertialization;
		}
		else if (Key == TEXT("custom"))
		{
			OutLogic = ETransitionLogicType::TLT_Custom;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown logic '%s'"), *Text);
			return false;
		}
		return true;
	}

	bool ReadGuid(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		FGuid& OutGuid,
		FString& OutError){
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, Key);
		if (!FGuid::Parse(Text, OutGuid))
		{
			OutError = FString::Printf(TEXT("%s must be a guid"), Key);
			return false;
		}
		return true;
	}

	bool ReadPosition(
		const TSharedPtr<FJsonObject>& Params,
		int32& OutX,
		int32& OutY,
		FString& OutError){
		bool bHasX = false;
		bool bHasY = false;
		double X = 0.0;
		double Y = 0.0;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, OutError)
			|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, OutError))
		{
			return false;
		}
		OutX = bHasX ? FMath::RoundToInt(X) : 0;
		OutY = bHasY ? FMath::RoundToInt(Y) : 0;
		return true;
	}

	void NotifyProperty(UObject* Object, FName PropertyName){
		if (!Object)
		{
			return;
		}
		FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName);
		if (!Property)
		{
			return;
		}
		FPropertyChangedEvent Event(Property);
		Object->PostEditChangeProperty(Event);
	}

	bool ResolveAnimClass(
		const FString& Path,
		UClass* RequiredClass,
		UClass*& OutClass,
		FString& OutCode,
		FString& OutError){
		OutClass = nullptr;
		if (Path.IsEmpty())
		{
			return true;
		}
		UClass* Class = FUnrealMCPUtils::ResolveClass(Path, OutError);
		if (!Class)
		{
			OutCode = TEXT("ClassNotFound");
			return false;
		}
		if (!Class->IsChildOf(RequiredClass))
		{
			OutCode = TEXT("InvalidClass");
			OutError = FString::Printf(TEXT("'%s' is not a %s"), *Path, *RequiredClass->GetName());
			return false;
		}
		OutClass = Class;
		return true;
	}

	void WalkGraph(UEdGraph* Graph, TSet<UEdGraph*>& Seen, TFunctionRef<void(UEdGraph*)> Visitor){
		if (!Graph || Seen.Contains(Graph))
		{
			return;
		}
		Seen.Add(Graph);
		Visitor(Graph);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			if (UAnimGraphNode_StateMachineBase* MachineNode = Cast<UAnimGraphNode_StateMachineBase>(Node))
			{
				WalkGraph(MachineNode->EditorStateMachineGraph, Seen, Visitor);
			}
			if (UAnimStateNodeBase* StateNode = Cast<UAnimStateNodeBase>(Node))
			{
				WalkGraph(StateNode->GetBoundGraph(), Seen, Visitor);
			}
			if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				WalkGraph(Transition->GetCustomTransitionGraph(), Seen, Visitor);
			}
		}
	}

	void CollectGraphsByName(
		UAnimBlueprint* Root,
		const FString& Name,
		TArray<FGraphRef>& Out){
		TArray<UAnimBlueprint*> Chain;
		CollectChain(Root, Chain);
		for (UAnimBlueprint* Current : Chain)
		{
			const bool bInherited = Current != Root;
			TSet<UEdGraph*> Seen;
			TArray<UEdGraph*> Roots;
			Current->GetAllGraphs(Roots);
			for (UEdGraph* Graph : Roots)
			{
				WalkGraph(Graph, Seen, [&Out, bInherited, &Name](UEdGraph* Visited)
				{
					if (Visited->GetName() == Name)
					{
						FGraphRef Ref;
						Ref.Graph = Visited;
						Ref.bInherited = bInherited;
						Out.Add(Ref);
					}
				});
			}
		}
	}

	void CollectAllGraphs(
		UAnimBlueprint* Root,
		TArray<FGraphRef>& Out){
		TArray<UAnimBlueprint*> Chain;
		CollectChain(Root, Chain);
		for (UAnimBlueprint* Current : Chain)
		{
			const bool bInherited = Current != Root;
			TSet<UEdGraph*> Seen;
			TArray<UEdGraph*> Roots;
			Current->GetAllGraphs(Roots);
			for (UEdGraph* Graph : Roots)
			{
				WalkGraph(Graph, Seen, [&Out, bInherited](UEdGraph* Visited)
				{
					FGraphRef Ref;
					Ref.Graph = Visited;
					Ref.bInherited = bInherited;
					Out.Add(Ref);
				});
			}
		}
	}

	FUnrealMCPResult NodeNotFoundError(
		UAnimBlueprint* Root, const FString& Requested, const FString& Message){
		TArray<FString> Candidates;
		TArray<FGraphRef> Graphs;
		CollectAllGraphs(Root, Graphs);
		for (const FGraphRef& Ref : Graphs)
		{
			if (!Ref.Graph)
			{
				continue;
			}
			for (UEdGraphNode* Node : Ref.Graph->Nodes)
			{
				if (Node)
				{
					Candidates.AddUnique(Node->NodeGuid.ToString());
					Candidates.AddUnique(Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
				}
			}
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("NodeNotFound"), TEXT("node"), Requested, Message, Candidates);
	}

	FUnrealMCPResult PinNotFoundError(
		UEdGraphNode* Node, const FString& PinName, const FString& Message){
		TArray<FString> Candidates;
		if (Node)
		{
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin)
				{
					Candidates.AddUnique(Pin->GetName());
				}
			}
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("PinNotFound"), TEXT("pin"), PinName, Message, Candidates);
	}

	bool IsPoseGraph(const UEdGraph* Graph){
		return Graph
			&& (Graph->GetClass() == UAnimationGraph::StaticClass() || Graph->IsA<UAnimationStateGraph>());
	}

	UEdGraph* FindPoseGraph(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails){
		if (Name.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("graph is required");
			return nullptr;
		}
		TArray<FGraphRef> Matches;
		CollectGraphsByName(Root, Name, Matches);
		TArray<UEdGraph*> Owned;
		bool bInherited = false;
		bool bOther = false;
		for (const FGraphRef& Match : Matches)
		{
			if (!IsPoseGraph(Match.Graph))
			{
				bOther = true;
				continue;
			}
			if (Match.bInherited)
			{
				bInherited = true;
			}
			else
			{
				Owned.Add(Match.Graph);
			}
		}
		if (Owned.Num() > 1)
		{
			OutCode = TEXT("GraphAmbiguous");
			OutError = FString::Printf(TEXT("More than one graph is named '%s'"), *Name);
			return nullptr;
		}
		if (Owned.Num() == 1)
		{
			return Owned[0];
		}
		if (bInherited)
		{
			OutCode = TEXT("InheritedGraph");
			OutError = TEXT("Inherited graphs cannot be edited");
			return nullptr;
		}
		if (bOther)
		{
			OutCode = TEXT("GraphNotSupported");
			OutError = TEXT("Nodes can only be added to an animation graph or a state graph");
			return nullptr;
		}
		TArray<FGraphRef> AllGraphs;
		CollectAllGraphs(Root, AllGraphs);
		TArray<FString> Names;
		for (const FGraphRef& Ref : AllGraphs)
		{
			if (Ref.Graph && IsPoseGraph(Ref.Graph))
			{
				Names.AddUnique(Ref.Graph->GetName());
			}
		}
		OutCode = TEXT("GraphNotFound");
		OutError = FString::Printf(TEXT("Graph '%s' was not found"), *Name);
		if (OutDetails)
		{
			*OutDetails = FUnrealMCPUtils::NotFoundDetails(
				TEXT("graph"), Name, FUnrealMCPUtils::SuggestNameMatches(Names, Name, 5));
		}
		return nullptr;
	}

	UEdGraph* FindListedGraph(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails){
		if (Name.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("graph is required");
			return nullptr;
		}
		TArray<FGraphRef> Matches;
		CollectGraphsByName(Root, Name, Matches);
		if (Matches.Num() > 1)
		{
			OutCode = TEXT("GraphAmbiguous");
			OutError = FString::Printf(TEXT("More than one graph is named '%s'"), *Name);
			return nullptr;
		}
		if (Matches.Num() == 0)
		{
			TArray<FGraphRef> AllGraphs;
			CollectAllGraphs(Root, AllGraphs);
			TArray<FString> Names;
			for (const FGraphRef& Ref : AllGraphs)
			{
				if (Ref.Graph && IsPoseGraph(Ref.Graph))
				{
					Names.AddUnique(Ref.Graph->GetName());
				}
			}
			OutCode = TEXT("GraphNotFound");
			OutError = FString::Printf(TEXT("Graph '%s' was not found"), *Name);
			if (OutDetails)
			{
				*OutDetails = FUnrealMCPUtils::NotFoundDetails(
					TEXT("graph"), Name, FUnrealMCPUtils::SuggestNameMatches(Names, Name, 5));
			}
			return nullptr;
		}
		return Matches[0].Graph;
	}

	UAnimationStateMachineGraph* FindOwnedStateMachine(
		UAnimBlueprint* Root,
		const FString& Name,
		FString& OutCode,
		FString& OutError){
		if (Name.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("state_machine is required");
			return nullptr;
		}
		TArray<FGraphRef> Matches;
		CollectGraphsByName(Root, Name, Matches);
		TArray<UAnimationStateMachineGraph*> Owned;
		bool bInherited = false;
		for (const FGraphRef& Match : Matches)
		{
			UAnimationStateMachineGraph* Machine = Cast<UAnimationStateMachineGraph>(Match.Graph);
			if (!Machine)
			{
				continue;
			}
			if (Match.bInherited)
			{
				bInherited = true;
			}
			else
			{
				Owned.Add(Machine);
			}
		}
		if (Owned.Num() > 1)
		{
			OutCode = TEXT("GraphAmbiguous");
			OutError = FString::Printf(TEXT("More than one state machine is named '%s'"), *Name);
			return nullptr;
		}
		if (Owned.Num() == 1)
		{
			return Owned[0];
		}
		if (bInherited)
		{
			OutCode = TEXT("InheritedGraph");
			OutError = TEXT("Inherited state machines cannot be edited");
			return nullptr;
		}
		TArray<FGraphRef> AllGraphs;
		CollectAllGraphs(Root, AllGraphs);
		TArray<FString> Names;
		for (const FGraphRef& Ref : AllGraphs)
		{
			if (Ref.Graph && Cast<UAnimationStateMachineGraph>(Ref.Graph))
			{
				Names.AddUnique(Ref.Graph->GetName());
			}
		}
		OutCode = TEXT("StateMachineNotFound");
		OutError = FString::Printf(
			TEXT("State machine '%s' was not found.%s"),
			*Name,
			*FUnrealMCPUtils::SuggestNames(Names, Name, 5));
		return nullptr;
	}

	bool IsNamedState(const UEdGraphNode* Node){
		return Node && (Node->IsA<UAnimStateNode>() || Node->IsA<UAnimStateConduitNode>());
	}

	UAnimStateNodeBase* FindNamedState(
		UAnimationStateMachineGraph* Machine,
		const FString& Name,
		bool& bAmbiguous){
		bAmbiguous = false;
		UAnimStateNodeBase* Found = nullptr;
		if (!Machine)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : Machine->Nodes)
		{
			if (!IsNamedState(Node))
			{
				continue;
			}
			UAnimStateNodeBase* State = Cast<UAnimStateNodeBase>(Node);
			if (State && State->GetStateName() == Name)
			{
				if (Found)
				{
					bAmbiguous = true;
					return nullptr;
				}
				Found = State;
			}
		}
		return Found;
	}

	void CollectStateNames(UAnimationStateMachineGraph* Machine, TArray<FString>& Out){
		if (!Machine)
		{
			return;
		}
		for (UEdGraphNode* Node : Machine->Nodes)
		{
			if (!IsNamedState(Node))
			{
				continue;
			}
			if (const UAnimStateNodeBase* State = Cast<UAnimStateNodeBase>(Node))
			{
				Out.AddUnique(State->GetStateName());
			}
		}
	}

	bool StateNameTaken(UAnimationStateMachineGraph* Machine, const FString& Name, const UEdGraphNode* Except){
		for (UEdGraphNode* Node : Machine->Nodes)
		{
			if (Node == Except || !IsNamedState(Node))
			{
				continue;
			}
			const UAnimStateNodeBase* State = Cast<UAnimStateNodeBase>(Node);
			if (State && State->GetStateName() == Name)
			{
				return true;
			}
		}
		return false;
	}

	void CollectLinkedTransitions(UAnimStateNodeBase* State, TArray<UAnimStateTransitionNode*>& Out){
		if (!State)
		{
			return;
		}
		for (UEdGraphPin* Pin : State->Pins)
		{
			if (!Pin)
			{
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Linked ? Linked->GetOwningNode() : nullptr))
				{
					Out.AddUnique(Transition);
				}
			}
		}
	}

	UEdGraphNode* PlaceAnimNode(UEdGraph* Graph, const FString& NodeClass, int32 X, int32 Y){
		if (NodeClass == TEXT("sequence_player"))
		{
			return PlaceNode<UAnimGraphNode_SequencePlayer>(Graph, X, Y);
		}
		if (NodeClass == TEXT("blendspace_player"))
		{
			return PlaceNode<UAnimGraphNode_BlendSpacePlayer>(Graph, X, Y);
		}
		if (NodeClass == TEXT("slot"))
		{
			return PlaceNode<UAnimGraphNode_Slot>(Graph, X, Y);
		}
		if (NodeClass == TEXT("state_machine"))
		{
			return PlaceNode<UAnimGraphNode_StateMachine>(Graph, X, Y);
		}
		if (NodeClass == TEXT("blend_by_bool"))
		{
			return PlaceNode<UAnimGraphNode_BlendListByBool>(Graph, X, Y);
		}
		if (NodeClass == TEXT("two_way_blend"))
		{
			return PlaceNode<UAnimGraphNode_TwoWayBlend>(Graph, X, Y);
		}
		if (NodeClass == TEXT("apply_additive"))
		{
			return PlaceNode<UAnimGraphNode_ApplyAdditive>(Graph, X, Y);
		}
		if (NodeClass == TEXT("two_bone_ik"))
		{
			return PlaceNode<UAnimGraphNode_TwoBoneIK>(Graph, X, Y);
		}
		if (NodeClass == TEXT("modify_bone"))
		{
			return PlaceNode<UAnimGraphNode_ModifyBone>(Graph, X, Y);
		}
		if (NodeClass == TEXT("linked_anim_graph"))
		{
			return PlaceNode<UAnimGraphNode_LinkedAnimGraph>(Graph, X, Y);
		}
		if (NodeClass == TEXT("layered_bone_blend"))
		{
			return PlaceNode<UAnimGraphNode_LayeredBoneBlend>(Graph, X, Y);
		}
		if (NodeClass == TEXT("inertialization"))
		{
			return PlaceNode<UAnimGraphNode_Inertialization>(Graph, X, Y);
		}
		if (NodeClass == TEXT("sequence_evaluator"))
		{
			return PlaceNode<UAnimGraphNode_SequenceEvaluator>(Graph, X, Y);
		}
		if (NodeClass == TEXT("aim_offset"))
		{
			return PlaceNode<UAnimGraphNode_AimOffsetLookAt>(Graph, X, Y);
		}
		if (NodeClass == TEXT("rotation_offset"))
		{
			return PlaceNode<UAnimGraphNode_RotationOffsetBlendSpace>(Graph, X, Y);
		}
		if (NodeClass == TEXT("save_cached_pose"))
		{
			return PlaceNode<UAnimGraphNode_SaveCachedPose>(Graph, X, Y);
		}
		if (NodeClass == TEXT("use_cached_pose"))
		{
			return PlaceNode<UAnimGraphNode_UseCachedPose>(Graph, X, Y);
		}
		if (NodeClass == TEXT("local_to_component"))
		{
			return PlaceNode<UAnimGraphNode_LocalToComponentSpace>(Graph, X, Y);
		}
		if (NodeClass == TEXT("component_to_local"))
		{
			return PlaceNode<UAnimGraphNode_ComponentToLocalSpace>(Graph, X, Y);
		}
		if (NodeClass == TEXT("linked_anim_layer"))
		{
			return PlaceNode<UAnimGraphNode_LinkedAnimLayer>(Graph, X, Y);
		}
		if (NodeClass == TEXT("blend_by_int"))
		{
			return PlaceNode<UAnimGraphNode_BlendListByInt>(Graph, X, Y);
		}
		if (NodeClass == TEXT("blend_by_enum"))
		{
			return PlaceNode<UAnimGraphNode_BlendListByEnum>(Graph, X, Y);
		}
		return nullptr;
	}

	bool IsPlayerClass(const FString& NodeClass){
		return NodeClass == TEXT("sequence_player")
			|| NodeClass == TEXT("blendspace_player")
			|| NodeClass == TEXT("sequence_evaluator")
			|| NodeClass == TEXT("aim_offset")
			|| NodeClass == TEXT("rotation_offset");
	}

	UClass* PlayerNodeClass(const FString& NodeClass){
		if (NodeClass == TEXT("sequence_player"))
		{
			return UAnimGraphNode_SequencePlayer::StaticClass();
		}
		if (NodeClass == TEXT("blendspace_player"))
		{
			return UAnimGraphNode_BlendSpacePlayer::StaticClass();
		}
		if (NodeClass == TEXT("sequence_evaluator"))
		{
			return UAnimGraphNode_SequenceEvaluator::StaticClass();
		}
		if (NodeClass == TEXT("aim_offset"))
		{
			return UAnimGraphNode_AimOffsetLookAt::StaticClass();
		}
		if (NodeClass == TEXT("rotation_offset"))
		{
			return UAnimGraphNode_RotationOffsetBlendSpace::StaticClass();
		}
		return nullptr;
	}

	void CollectSavePoses(UAnimBlueprint* AnimBP, const FString& Name, TArray<UAnimGraphNode_SaveCachedPose*>& Out){
		if (!AnimBP || Name.IsEmpty())
		{
			return;
		}
		TSet<UEdGraph*> Seen;
		TArray<UEdGraph*> Roots;
		AnimBP->GetAllGraphs(Roots);
		for (UEdGraph* Graph : Roots)
		{
			WalkGraph(Graph, Seen, [&Out, &Name](UEdGraph* Visited)
			{
				for (UEdGraphNode* Node : Visited->Nodes)
				{
					UAnimGraphNode_SaveCachedPose* Save = Cast<UAnimGraphNode_SaveCachedPose>(Node);
					if (Save && Save->CacheName == Name)
					{
						Out.Add(Save);
					}
				}
			});
		}
	}

	void CollectSavePoseNames(UAnimBlueprint* AnimBP, TArray<FString>& Out){
		if (!AnimBP)
		{
			return;
		}
		TSet<UEdGraph*> Seen;
		TArray<UEdGraph*> Roots;
		AnimBP->GetAllGraphs(Roots);
		for (UEdGraph* Graph : Roots)
		{
			WalkGraph(Graph, Seen, [&Out](UEdGraph* Visited)
			{
				for (UEdGraphNode* Node : Visited->Nodes)
				{
					if (const UAnimGraphNode_SaveCachedPose* Save = Cast<UAnimGraphNode_SaveCachedPose>(Node))
					{
						Out.AddUnique(Save->CacheName);
					}
				}
			});
		}
	}

	UEdGraphPin* FindPin(
		UEdGraphNode* Node,
		const FString& PinName,
		EEdGraphPinDirection Preferred,
		FString& OutCode,
		FString& OutError){
		TArray<UEdGraphPin*> PreferredPins;
		TArray<UEdGraphPin*> OtherPins;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->bHidden || Pin->bOrphanedPin || !Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (Pin->Direction == Preferred)
			{
				PreferredPins.Add(Pin);
			}
			else
			{
				OtherPins.Add(Pin);
			}
		}
		const TArray<UEdGraphPin*>& Chosen = PreferredPins.Num() > 0 ? PreferredPins : OtherPins;
		if (Chosen.Num() > 1)
		{
			OutCode = TEXT("PinAmbiguous");
			OutError = FString::Printf(TEXT("More than one pin is named '%s'"), *PinName);
			return nullptr;
		}
		if (Chosen.Num() == 0)
		{
			TArray<FString> PinNames;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && !Pin->bHidden && !Pin->bOrphanedPin)
				{
					PinNames.AddUnique(Pin->GetName());
				}
			}
			OutCode = TEXT("PinNotFound");
			OutError = FString::Printf(TEXT("Pin '%s' was not found"), *PinName)
				+ FUnrealMCPUtils::SuggestNames(PinNames, PinName);
			return nullptr;
		}
		return Chosen[0];
	}

	bool PinsLinked(const UEdGraphPin* PinA, const UEdGraphPin* PinB){
		return PinA && PinB && (PinA->LinkedTo.Contains(const_cast<UEdGraphPin*>(PinB)) || PinB->LinkedTo.Contains(const_cast<UEdGraphPin*>(PinA)));
	}

	FString BindingText(const UAnimGraphNode_Base* AnimNode, const FName PropertyName){
		if (!AnimNode)
		{
			return FString();
		}
		const FAnimGraphNodePropertyBinding* Binding = AnimNode->PropertyBindings.Find(PropertyName);
		if (!Binding || !Binding->bIsBound || Binding->PropertyPath.Num() == 0)
		{
			return FString();
		}
		FString Text = Binding->PropertyPath[0];
		for (int32 Index = 1; Index < Binding->PropertyPath.Num(); ++Index)
		{
			Text += TEXT(".");
			Text += Binding->PropertyPath[Index];
		}
		return Text;
	}

	TSharedPtr<FJsonObject> NodeToJson(UEdGraphNode* Node, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const auto Wants = [Fields](const TCHAR* Field) { return !Fields || Fields->Matches(Field); };
		if (Wants(TEXT("guid")))
		{
			Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		}
		if (Wants(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		}
		if (Wants(TEXT("title")))
		{
			Json->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		}
		if (Wants(TEXT("x")))
		{
			Json->SetNumberField(TEXT("x"), Node->NodePosX);
		}
		if (Wants(TEXT("y")))
		{
			Json->SetNumberField(TEXT("y"), Node->NodePosY);
		}
		if (Wants(TEXT("pins")))
		{
			TArray<TSharedPtr<FJsonValue>> Pins;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin || Pin->bHidden || Pin->bOrphanedPin)
				{
					continue;
				}
				TSharedPtr<FJsonObject> PinJson = MakeShared<FJsonObject>();
				PinJson->SetStringField(TEXT("name"), Pin->GetName());
				PinJson->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
				PinJson->SetStringField(TEXT("default_value"), Pin->LinkedTo.Num() > 0 ? FString() : Pin->GetDefaultAsString());
				TArray<TSharedPtr<FJsonValue>> Links;
				for (UEdGraphPin* Linked : Pin->LinkedTo)
				{
					if (!Linked || !Linked->GetOwningNode())
					{
						continue;
					}
					TSharedPtr<FJsonObject> Link = MakeShared<FJsonObject>();
					Link->SetStringField(TEXT("node"), Linked->GetOwningNode()->NodeGuid.ToString());
					Link->SetStringField(TEXT("pin"), Linked->GetName());
					Links.Add(MakeShared<FJsonValueObject>(Link));
				}
				PinJson->SetArrayField(TEXT("linked_to"), Links);
				Pins.Add(MakeShared<FJsonValueObject>(PinJson));
			}
			Json->SetArrayField(TEXT("pins"), Pins);
		}
		if (Wants(TEXT("optional_pins")))
		{
			TArray<TSharedPtr<FJsonValue>> OptionalPins;
			if (const UAnimGraphNode_Base* AnimNode = Cast<UAnimGraphNode_Base>(Node))
			{
				for (const FOptionalPinFromProperty& Optional : AnimNode->ShowPinForProperties)
				{
					TSharedPtr<FJsonObject> OptionalJson = MakeShared<FJsonObject>();
					OptionalJson->SetStringField(TEXT("property"), Optional.PropertyName.ToString());
					OptionalJson->SetBoolField(TEXT("shown"), Optional.bShowPin != 0);
					OptionalJson->SetBoolField(TEXT("can_toggle"), Optional.bCanToggleVisibility != 0);
					OptionalJson->SetStringField(TEXT("binding"), BindingText(AnimNode, Optional.PropertyName));
					OptionalPins.Add(MakeShared<FJsonValueObject>(OptionalJson));
				}
			}
			Json->SetArrayField(TEXT("optional_pins"), OptionalPins);
		}
		return Json;
	}

	bool IsProtectedNode(const UEdGraphNode* Node){
		return Node
			&& (Node->IsA<UAnimStateEntryNode>()
				|| Node->IsA<UAnimGraphNode_Root>()
				|| Node->IsA<UAnimGraphNode_StateResult>()
				|| Node->IsA<UAnimGraphNode_TransitionResult>()
				|| Node->IsA<UAnimGraphNode_CustomTransitionResult>());
	}

	TSharedPtr<FJsonObject> TransitionToJson(UAnimStateTransitionNode* Transition){
		const UAnimStateNodeBase* Previous = Transition->GetPreviousState();
		const UAnimStateNodeBase* Next = Transition->GetNextState();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("guid"), Transition->NodeGuid.ToString());
		Json->SetStringField(TEXT("from"), Previous ? Previous->GetStateName() : FString());
		Json->SetStringField(TEXT("to"), Next ? Next->GetStateName() : FString());
		Json->SetNumberField(TEXT("priority"), Transition->PriorityOrder);
		Json->SetNumberField(TEXT("crossfade_duration"), Transition->CrossfadeDuration);
		Json->SetStringField(TEXT("blend_mode"), FUnrealMCPUtils::BlendOptionToString(Transition->BlendMode));
		Json->SetStringField(TEXT("logic"), LogicToString(Transition->LogicType));
		Json->SetBoolField(TEXT("bidirectional"), Transition->Bidirectional);
		Json->SetBoolField(TEXT("automatic"), Transition->bAutomaticRuleBasedOnSequencePlayerInState);
		Json->SetStringField(TEXT("rule_graph"), Transition->BoundGraph ? Transition->BoundGraph->GetName() : FString());
		return Json;
	}

	TSharedPtr<FJsonObject> StatePayload(UAnimStateNodeBase* State){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("guid"), State->NodeGuid.ToString());
		Payload->SetStringField(TEXT("name"), State->GetStateName());
		Payload->SetStringField(TEXT("graph"), State->GetBoundGraph() ? State->GetBoundGraph()->GetName() : FString());
		Payload->SetStringField(TEXT("kind"), State->IsA<UAnimStateConduitNode>() ? TEXT("conduit") : TEXT("state"));
		return Payload;
	}

	TSharedPtr<FJsonObject> BlendLayersPayload(UAnimGraphNode_LayeredBoneBlend* Blend){
		TArray<TSharedPtr<FJsonValue>> Layers;
		const int32 Count = FMath::Min3(Blend->Node.BlendPoses.Num(), Blend->Node.BlendWeights.Num(), Blend->Node.LayerSetup.Num());
		for (int32 Index = 0; Index < Count; ++Index)
		{
			TSharedPtr<FJsonObject> LayerJson = MakeShared<FJsonObject>();
			LayerJson->SetNumberField(TEXT("index"), Index);
			LayerJson->SetNumberField(TEXT("weight"), Blend->Node.BlendWeights[Index]);
			TArray<TSharedPtr<FJsonValue>> Bones;
			for (const FBranchFilter& Filter : Blend->Node.LayerSetup[Index].BranchFilters)
			{
				TSharedPtr<FJsonObject> BoneJson = MakeShared<FJsonObject>();
				BoneJson->SetStringField(TEXT("bone"), Filter.BoneName.ToString());
				BoneJson->SetNumberField(TEXT("depth"), Filter.BlendDepth);
				Bones.Add(MakeShared<FJsonValueObject>(BoneJson));
			}
			LayerJson->SetArrayField(TEXT("bones"), Bones);
			Layers.Add(MakeShared<FJsonValueObject>(LayerJson));
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("node"), Blend->NodeGuid.ToString());
		Payload->SetArrayField(TEXT("layers"), Layers);
		Payload->SetNumberField(TEXT("count"), Layers.Num());
		return Payload;
	}

	UEdGraphPin* FindBlendPosePin(UAnimGraphNode_LayeredBoneBlend* Blend, int32 Index){
		const FString PinName = FString::Printf(TEXT("BlendPoses_%d"), Index);
		for (UEdGraphPin* Pin : Blend->Pins)
		{
			if (Pin && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				return Pin;
			}
		}
		return nullptr;
	}

	UEdGraphPin* FindBlendListPosePin(UEdGraphNode* Node, int32 Index){
		const FString PinName = FString::Printf(TEXT("BlendPose_%d"), Index);
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bOrphanedPin && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				return Pin;
			}
		}
		return nullptr;
	}

	bool LayerExists(UAnimBlueprint* AnimBP, UClass* InterfaceClass, const FName LayerName){
		if (!AnimBP || LayerName.IsNone())
		{
			return false;
		}
		if (InterfaceClass)
		{
			return InterfaceClass->FindFunctionByName(LayerName) != nullptr;
		}
		UClass* TargetClass = AnimBP->SkeletonGeneratedClass;
		if (!TargetClass)
		{
			TargetClass = AnimBP->GeneratedClass;
		}
		if (TargetClass && TargetClass->FindFunctionByName(LayerName) && LayerName != UEdGraphSchema_K2::GN_AnimGraph)
		{
			return true;
		}
		for (UEdGraph* Graph : AnimBP->FunctionGraphs)
		{
			if (Graph && Graph->GetFName() == LayerName)
			{
				return true;
			}
		}
		for (const FBPInterfaceDescription& InterfaceDesc : AnimBP->ImplementedInterfaces)
		{
			for (UEdGraph* InterfaceGraph : InterfaceDesc.Graphs)
			{
				if (InterfaceGraph && InterfaceGraph->GetFName() == LayerName)
				{
					return true;
				}
			}
		}
		return false;
	}

	void CollectLayerNames(
		UAnimBlueprint* AnimBP,
		UClass* InterfaceClass,
		TArray<FString>& Out){
		if (InterfaceClass)
		{
			for (TFieldIterator<UFunction> It(InterfaceClass); It; ++It)
			{
				Out.AddUnique(It->GetName());
			}
		}
		if (AnimBP)
		{
			for (UEdGraph* Graph : AnimBP->FunctionGraphs)
			{
				if (Graph)
				{
					Out.AddUnique(Graph->GetName());
				}
			}
			for (const FBPInterfaceDescription& InterfaceDesc : AnimBP->ImplementedInterfaces)
			{
				for (UEdGraph* InterfaceGraph : InterfaceDesc.Graphs)
				{
					if (InterfaceGraph)
					{
						Out.AddUnique(InterfaceGraph->GetName());
					}
				}
			}
		}
	}

	void RefreshLayerGuid(UAnimBlueprint* AnimBP, UAnimGraphNode_LinkedAnimLayer* Layer){
		if (!AnimBP || !Layer || Layer->InterfaceGuid.IsValid())
		{
			return;
		}
		for (const FBPInterfaceDescription& InterfaceDesc : AnimBP->ImplementedInterfaces)
		{
			for (UEdGraph* InterfaceGraph : InterfaceDesc.Graphs)
			{
				if (InterfaceGraph && InterfaceGraph->GetFName() == Layer->Node.Layer)
				{
					Layer->InterfaceGuid = InterfaceGraph->InterfaceGuid;
					return;
				}
			}
		}
	}

	UEnum* LoadEnum(const FString& Path, FString& OutCode, FString& OutError){
		UEnum* Enum = LoadObject<UEnum>(nullptr, *Path);
		if (!Enum)
		{
			Enum = FindObject<UEnum>(ANY_PACKAGE, *Path);
		}
		if (!Enum)
		{
			OutCode = TEXT("EnumNotFound");
			OutError = FString::Printf(TEXT("Enum '%s' was not found"), *Path);
		}
		return Enum;
	}

	bool BindEnumPoses(UAnimGraphNode_BlendListByEnum* Node, UEnum* Enum, FString& OutCode, FString& OutError){
		FObjectProperty* BoundEnumProperty = FindFProperty<FObjectProperty>(Node->GetClass(), TEXT("BoundEnum"));
		FArrayProperty* VisibleProperty = FindFProperty<FArrayProperty>(Node->GetClass(), TEXT("VisibleEnumEntries"));
		FNameProperty* NameProperty = VisibleProperty ? CastField<FNameProperty>(VisibleProperty->Inner) : nullptr;
		if (!BoundEnumProperty || !NameProperty)
		{
			OutCode = TEXT("AddNodeFailed");
			OutError = TEXT("Blend Poses by Enum could not store its enum");
			return false;
		}
		BoundEnumProperty->SetObjectPropertyValue_InContainer(Node, Enum);
		FScriptArrayHelper Entries(VisibleProperty, VisibleProperty->ContainerPtrToValuePtr<void>(Node));
		Entries.EmptyValues();
		const int32 Count = FMath::Max(0, Enum->NumEnums() - 1);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 Added = Entries.AddValue();
			NameProperty->SetPropertyValue(Entries.GetRawPtr(Added), Enum->GetNameByIndex(Index));
			Node->Node.AddPose();
		}
		Node->ReconstructNode();
		return true;
	}

	bool ReadRuleSpec(
		const TSharedPtr<FJsonObject>& Params,
		FRuleSpec& Out,
		FString& OutCode,
		FString& OutError){
		Out.Getter = FUnrealMCPUtils::GetStringParam(Params, TEXT("getter")).ToLower();
		if (Out.Getter == TEXT("time_remaining"))
		{
			Out.GetterType = ETransitionGetter::AnimationAsset_GetTimeFromEnd;
			Out.bNeedsPlayer = true;
		}
		else if (Out.Getter == TEXT("time_remaining_ratio"))
		{
			Out.GetterType = ETransitionGetter::AnimationAsset_GetTimeFromEndFraction;
			Out.bNeedsPlayer = true;
		}
		else if (Out.Getter == TEXT("current_time"))
		{
			Out.GetterType = ETransitionGetter::AnimationAsset_GetCurrentTime;
			Out.bNeedsPlayer = true;
		}
		else if (Out.Getter == TEXT("current_time_ratio"))
		{
			Out.GetterType = ETransitionGetter::AnimationAsset_GetCurrentTimeFraction;
			Out.bNeedsPlayer = true;
		}
		else if (Out.Getter == TEXT("state_weight"))
		{
			Out.GetterType = ETransitionGetter::CurrentState_GetBlendWeight;
			Out.bStateWeight = true;
		}
		else if (Out.Getter == TEXT("transition_duration"))
		{
			Out.GetterType = ETransitionGetter::CurrentTransitionDuration;
		}
		else
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Unknown getter '%s'"), *Out.Getter);
			return false;
		}
		bool bHasCompare = false;
		if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("compare"), bHasCompare, Out.Compare, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		if (!bHasCompare)
		{
			Out.Compare = TEXT("less");
		}
		Out.Compare = Out.Compare.ToLower();
		if (Out.Compare == TEXT("less"))
		{
			Out.CompareFunction = TEXT("Less_FloatFloat");
		}
		else if (Out.Compare == TEXT("less_equal"))
		{
			Out.CompareFunction = TEXT("LessEqual_FloatFloat");
		}
		else if (Out.Compare == TEXT("greater"))
		{
			Out.CompareFunction = TEXT("Greater_FloatFloat");
		}
		else if (Out.Compare == TEXT("greater_equal"))
		{
			Out.CompareFunction = TEXT("GreaterEqual_FloatFloat");
		}
		else if (Out.Compare == TEXT("equal"))
		{
			Out.CompareFunction = TEXT("EqualEqual_FloatFloat");
		}
		else
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Unknown compare '%s'"), *Out.Compare);
			return false;
		}
		bool bHasThreshold = false;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("threshold"), bHasThreshold, Out.Threshold, OutError) || !bHasThreshold)
		{
			OutCode = TEXT("InvalidRequest");
			if (OutError.IsEmpty())
			{
				OutError = TEXT("threshold is required");
			}
			return false;
		}
		return true;
	}

	bool WriteRule(
		UAnimBlueprint* AnimBP,
		UEdGraph* RuleGraph,
		const FRuleSpec& Spec,
		UAnimGraphNode_AssetPlayerBase* Player,
		UAnimStateNode* State,
		FString& OutCode,
		FString& OutError){
		TArray<UEdGraphNode*> RemoveNodes;
		UAnimGraphNode_TransitionResult* ResultNode = nullptr;
		for (UEdGraphNode* GraphNode : RuleGraph->Nodes)
		{
			if (UAnimGraphNode_TransitionResult* Result = Cast<UAnimGraphNode_TransitionResult>(GraphNode))
			{
				ResultNode = Result;
			}
			else if (GraphNode)
			{
				RemoveNodes.Add(GraphNode);
			}
		}
		for (UEdGraphNode* GraphNode : RemoveNodes)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, GraphNode, true);
		}
		if (!ResultNode)
		{
			OutCode = TEXT("PinNotFound");
			OutError = TEXT("The rule result node was not found");
			return false;
		}
		FGraphNodeCreator<UK2Node_TransitionRuleGetter> GetterCreator(*RuleGraph);
		UK2Node_TransitionRuleGetter* Getter = GetterCreator.CreateNode(false);
		Getter->GetterType = Spec.GetterType;
		Getter->AssociatedAnimAssetPlayerNode = Player;
		Getter->AssociatedStateNode = State;
		Getter->NodePosX = ResultNode->NodePosX - 500;
		Getter->NodePosY = ResultNode->NodePosY - 80;
		GetterCreator.Finalize();
		FGraphNodeCreator<UK2Node_CallFunction> CompareCreator(*RuleGraph);
		UK2Node_CallFunction* Compare = CompareCreator.CreateNode(false);
		Compare->FunctionReference.SetExternalMember(Spec.CompareFunction, UKismetMathLibrary::StaticClass());
		Compare->NodePosX = ResultNode->NodePosX - 250;
		Compare->NodePosY = ResultNode->NodePosY;
		CompareCreator.Finalize();
		UEdGraphPin* GetterPin = Getter->GetOutputPin();
		UEdGraphPin* CompareA = Compare->FindPin(TEXT("A"));
		UEdGraphPin* CompareB = Compare->FindPin(TEXT("B"));
		UEdGraphPin* CompareResult = Compare->FindPin(TEXT("ReturnValue"));
		UEdGraphPin* ResultPin = ResultNode->FindPin(TEXT("bCanEnterTransition"));
		const UEdGraphSchema* Schema = RuleGraph->GetSchema();
		if (!GetterPin || !CompareA || !CompareB || !CompareResult || !ResultPin || !Schema
			|| !Schema->TryCreateConnection(GetterPin, CompareA)
			|| !Schema->TryCreateConnection(CompareResult, ResultPin))
		{
			OutCode = TEXT("ConnectionFailed");
			OutError = TEXT("Failed to connect the rule");
			return false;
		}
		Schema->TrySetDefaultValue(*CompareB, FString::SanitizeFloat(Spec.Threshold));
		return true;
	}

	bool SamePinType(const FEdGraphPinType& Left, const FEdGraphPinType& Right){
		return Left.PinCategory == Right.PinCategory
			&& Left.PinSubCategory == Right.PinSubCategory
			&& Left.PinSubCategoryObject == Right.PinSubCategoryObject
			&& Left.ContainerType == Right.ContainerType;
	}

	bool FindMemberPinType(UAnimBlueprint* AnimBP, const FName Name, FEdGraphPinType& OutType){
		TArray<UAnimBlueprint*> Chain;
		CollectChain(AnimBP, Chain);
		for (UAnimBlueprint* Current : Chain)
		{
			const int32 Index = FBlueprintEditorUtils::FindNewVariableIndex(Current, Name);
			if (Index != INDEX_NONE)
			{
				OutType = Current->NewVariables[Index].VarType;
				return true;
			}
		}
		UClass* Class = AnimBP->SkeletonGeneratedClass ? AnimBP->SkeletonGeneratedClass : AnimBP->GeneratedClass;
		if (!Class)
		{
			Class = AnimBP->ParentClass;
		}
		FProperty* Property = Class ? Class->FindPropertyByName(Name) : nullptr;
		if (!Property || !Property->HasAnyPropertyFlags(CPF_BlueprintVisible))
		{
			return false;
		}
		return GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(Property, OutType);
	}

	FProperty* FindNodeStructProperty(UAnimGraphNode_Base* AnimNode, const FName PropertyName){
		FStructProperty* NodeProperty = AnimNode ? CastField<FStructProperty>(AnimNode->GetClass()->FindPropertyByName(TEXT("Node"))) : nullptr;
		if (!NodeProperty || !NodeProperty->Struct)
		{
			return nullptr;
		}
		return FindFProperty<FProperty>(NodeProperty->Struct, PropertyName);
	}

	FUnrealMCPResult Finish(
		UAnimBlueprint* AnimBP,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload,
		bool bNewAsset,
		bool bCompile){
		if (bCompile && FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true))
		{
			Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(AnimBP));
		}
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPUtils::FinishAssetWrite(AnimBP, Params, Payload, bNewAsset);
	}

	bool LoadOwnedNode(
		const TSharedPtr<FJsonObject>& Params,
		UAnimBlueprint*& OutBlueprint,
		UEdGraphNode*& OutNode,
		FString& OutCode,
		FString& OutError){
		OutBlueprint = Load(Params, OutCode, OutError);
		OutNode = nullptr;
		if (!OutBlueprint)
		{
			return false;
		}
		FGuid Guid;
		if (!ReadGuid(Params, TEXT("node"), Guid, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		FFoundNode Found;
		if (!FindNode(OutBlueprint, Guid, Found) || !Found.Node)
		{
			OutCode = TEXT("NodeNotFound");
			OutError = FString::Printf(TEXT("Node '%s' was not found"), *Guid.ToString());
			return false;
		}
		if (Found.bInherited)
		{
			OutCode = TEXT("InheritedNode");
			OutError = TEXT("Inherited nodes cannot be edited");
			return false;
		}
		OutNode = Found.Node;
		return true;
	}
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_graphs")) return HandleListGraphs(Params);
	if (Method == TEXT("list_state_machines")) return HandleListStateMachines(Params);
	if (Method == TEXT("list_players")) return HandleListPlayers(Params);
	if (Method == TEXT("list_slots")) return HandleListSlots(Params);
	if (Method == TEXT("list_layers")) return HandleListLayers(Params);
	if (Method == TEXT("list_overrides")) return HandleListOverrides(Params);
	if (Method == TEXT("create")) return HandleCreate(Params);
		if (Method == TEXT("set_preview")) return HandleSetPreview(Params);
	if (Method == TEXT("set_player")) return HandleSetPlayer(Params);
	if (Method == TEXT("set_node")) return HandleSetNode(Params);
	if (Method == TEXT("rename_cache")) return HandleRenameCache(Params);
	if (Method == TEXT("rename_state_machine")) return HandleRenameStateMachine(Params);
	if (Method == TEXT("list_blend_layers")) return HandleListBlendLayers(Params);
	if (Method == TEXT("add_blend_pose")) return HandleAddBlendPose(Params);
	if (Method == TEXT("remove_blend_pose")) return HandleRemoveBlendPose(Params);
	if (Method == TEXT("set_blend_layer")) return HandleSetBlendLayer(Params);
	if (Method == TEXT("set_pin_visibility")) return HandleSetPinVisibility(Params);
	if (Method == TEXT("set_slot")) return HandleSetSlot(Params);
	if (Method == TEXT("set_layer")) return HandleSetLayer(Params);
	if (Method == TEXT("set_transition")) return HandleSetTransition(Params);
	if (Method == TEXT("set_transition_rule")) return HandleSetTransitionRule(Params);
	if (Method == TEXT("set_conduit_rule")) return HandleSetConduitRule(Params);
	if (Method == TEXT("set_pin_binding")) return HandleSetPinBinding(Params);
	if (Method == TEXT("add_blend_list_pose")) return HandleAddBlendListPose(Params);
	if (Method == TEXT("remove_blend_list_pose")) return HandleRemoveBlendListPose(Params);
	if (Method == TEXT("set_ik")) return HandleSetIk(Params);
	if (Method == TEXT("set_modify_bone")) return HandleSetModifyBone(Params);
	if (Method == TEXT("set_additive")) return HandleSetAdditive(Params);
	if (Method == TEXT("add_state")) return HandleAddState(Params);
	if (Method == TEXT("add_conduit")) return HandleAddConduit(Params);
	if (Method == TEXT("rename_state")) return HandleRenameState(Params);
	if (Method == TEXT("remove_state")) return HandleRemoveState(Params);
	if (Method == TEXT("add_transition")) return HandleAddTransition(Params);
	if (Method == TEXT("remove_transition")) return HandleRemoveTransition(Params);
	if (Method == TEXT("set_entry")) return HandleSetEntry(Params);
	if (Method == TEXT("set_state")) return HandleSetState(Params);
	if (Method == TEXT("list_nodes")) return HandleListNodes(Params);
	if (Method == TEXT("set_pin")) return HandleSetPin(Params);
	if (Method == TEXT("add_node")) return HandleAddNode(Params);
	if (Method == TEXT("connect")) return HandleConnect(Params);
	if (Method == TEXT("disconnect")) return HandleDisconnect(Params);
	if (Method == TEXT("remove_node")) return HandleRemoveNode(Params);
	if (Method == TEXT("set_override")) return HandleSetOverride(Params);
	if (Method == TEXT("set_settings")) return HandleSetSettings(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}





