// Methods split out of UnrealMCPAnimBlueprintHandler.cpp as an independent translation unit.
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
#include "Handlers/Animation/UnrealMCPAnimBlueprintHandlerShared.h"

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleConnect(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid FromGuid;
	FGuid ToGuid;
	if (!_AnimBlueprintHandler::ReadGuid(Params, TEXT("from_node"), FromGuid, Error)
		|| !_AnimBlueprintHandler::ReadGuid(Params, TEXT("to_node"), ToGuid, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_AnimBlueprintHandler::FFoundNode From;
	_AnimBlueprintHandler::FFoundNode To;
	if (!_AnimBlueprintHandler::FindNode(AnimBP, FromGuid, From) || !From.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, FromGuid.ToString(), FString::Printf(TEXT("Node '%s' was not found"), *FromGuid.ToString()));
	}
	if (!_AnimBlueprintHandler::FindNode(AnimBP, ToGuid, To) || !To.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, ToGuid.ToString(), FString::Printf(TEXT("Node '%s' was not found"), *ToGuid.ToString()));
	}
	if (From.bInherited || To.bInherited)
	{
		return FUnrealMCPResult::Error(TEXT("InheritedNode"), TEXT("Inherited nodes cannot be edited"));
	}
	if (From.Node->GetGraph() != To.Node->GetGraph())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pins are not on the same graph"));
	}
	UEdGraphPin* FromPin = _AnimBlueprintHandler::FindPin(From.Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_pin")), EGPD_Output, Code, Error);
	if (!FromPin)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UEdGraphPin* ToPin = _AnimBlueprintHandler::FindPin(To.Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_pin")), EGPD_Input, Code, Error);
	if (!ToPin)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (_AnimBlueprintHandler::PinsLinked(FromPin, ToPin))
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetBoolField(TEXT("connected"), true);
		return FUnrealMCPResult::Ok(Payload);
	}
	const UEdGraphSchema* Schema = From.Node->GetGraph()->GetSchema();
	const FPinConnectionResponse Response = Schema->CanCreateConnection(FromPin, ToPin);
	if (Response.Response == CONNECT_RESPONSE_DISALLOW)
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionRejected"), Response.Message.ToString());
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Schema->TryCreateConnection(FromPin, ToPin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect pins"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("connected"), true);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleDisconnect(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid FromGuid;
	FGuid ToGuid;
	if (!_AnimBlueprintHandler::ReadGuid(Params, TEXT("from_node"), FromGuid, Error)
		|| !_AnimBlueprintHandler::ReadGuid(Params, TEXT("to_node"), ToGuid, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_AnimBlueprintHandler::FFoundNode From;
	_AnimBlueprintHandler::FFoundNode To;
	if (!_AnimBlueprintHandler::FindNode(AnimBP, FromGuid, From) || !From.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, FromGuid.ToString(), FString::Printf(TEXT("Node '%s' was not found"), *FromGuid.ToString()));
	}
	if (!_AnimBlueprintHandler::FindNode(AnimBP, ToGuid, To) || !To.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, ToGuid.ToString(), FString::Printf(TEXT("Node '%s' was not found"), *ToGuid.ToString()));
	}
	if (From.bInherited || To.bInherited)
	{
		return FUnrealMCPResult::Error(TEXT("InheritedNode"), TEXT("Inherited nodes cannot be edited"));
	}
	if (From.Node->GetGraph() != To.Node->GetGraph())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Pins are not on the same graph"));
	}
	UEdGraphPin* FromPin = _AnimBlueprintHandler::FindPin(From.Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("from_pin")), EGPD_Output, Code, Error);
	if (!FromPin)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UEdGraphPin* ToPin = _AnimBlueprintHandler::FindPin(To.Node, FUnrealMCPUtils::GetStringParam(Params, TEXT("to_pin")), EGPD_Input, Code, Error);
	if (!ToPin)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_AnimBlueprintHandler::PinsLinked(FromPin, ToPin))
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetBoolField(TEXT("disconnected"), false);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	From.Node->GetGraph()->GetSchema()->BreakSinglePinLink(FromPin, ToPin);
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("disconnected"), true);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FGuid Guid;
	if (!_AnimBlueprintHandler::ReadGuid(Params, TEXT("node"), Guid, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_AnimBlueprintHandler::FFoundNode Found;
	if (!_AnimBlueprintHandler::FindNode(AnimBP, Guid, Found) || !Found.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, Guid.ToString(), FString::Printf(TEXT("Node '%s' was not found"), *Guid.ToString()));
	}
	if (Found.bInherited)
	{
		return FUnrealMCPResult::Error(TEXT("InheritedNode"), TEXT("Inherited nodes cannot be edited"));
	}
	if (_AnimBlueprintHandler::IsProtectedNode(Found.Node))
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotDeletable"), TEXT("This node cannot be removed"));
	}
	if (Found.Node->IsA<UAnimStateNode>() || Found.Node->IsA<UAnimStateConduitNode>() || Found.Node->IsA<UAnimStateTransitionNode>())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Use the state machine tools to remove states, conduits, and transitions"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RemoveNode(AnimBP, Found.Node, true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Guid.ToString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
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
	if (!bHasX && !bHasY)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one of x or y is required"));
	}
	const int32 PosX = bHasX ? FMath::RoundToInt(X) : Node->NodePosX;
	const int32 PosY = bHasY ? FMath::RoundToInt(Y) : Node->NodePosY;
	if (Node->NodePosX == PosX && Node->NodePosY == PosY)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
		Unchanged->SetNumberField(TEXT("x"), Node->NodePosX);
		Unchanged->SetNumberField(TEXT("y"), Node->NodePosY);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Node->Modify();
	Node->NodePosX = PosX;
	Node->NodePosY = PosY;
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
	Payload->SetNumberField(TEXT("x"), Node->NodePosX);
	Payload->SetNumberField(TEXT("y"), Node->NodePosY);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRenameCache(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_SaveCachedPose* Save = Cast<UAnimGraphNode_SaveCachedPose>(Node);
	if (!Save)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotCache"), TEXT("Node is not a Save Cached Pose"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (Save->CacheName == Name)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Save->NodeGuid.ToString());
		Unchanged->SetStringField(TEXT("name"), Save->CacheName);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	TArray<UAnimGraphNode_SaveCachedPose*> Existing;
	_AnimBlueprintHandler::CollectSavePoses(AnimBP, Name, Existing);
	for (UAnimGraphNode_SaveCachedPose* Other : Existing)
	{
		if (Other != Save)
		{
			return FUnrealMCPResult::Error(TEXT("CacheExists"), FString::Printf(TEXT("Cached pose '%s' already exists"), *Name));
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Save->OnRenameNode(Name);
	if (Save->CacheName != Name)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Cache name '%s' was rejected"), *Name));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Save->NodeGuid.ToString());
	Payload->SetStringField(TEXT("name"), Save->CacheName);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRenameStateMachine(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString CurrentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("state_machine"));
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	UAnimationStateMachineGraph* Machine = _AnimBlueprintHandler::FindOwnedStateMachine(AnimBP, CurrentName, Code, Error);
	if (!Machine)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Machine->GetName() == Name)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("state_machine"), Machine->GetName());
		return FUnrealMCPResult::Ok(Unchanged);
	}
	TArray<_AnimBlueprintHandler::FGraphRef> Matches;
	_AnimBlueprintHandler::CollectGraphsByName(AnimBP, Name, Matches);
	if (Matches.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("GraphExists"), FString::Printf(TEXT("A graph named '%s' already exists"), *Name));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RenameGraph(Machine, Name);
	if (Machine->GetName() != Name)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("State machine name '%s' was rejected"), *Name));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("state_machine"), Machine->GetName());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListBlendLayers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		if (Code == TEXT("InheritedNode"))
		{
			FGuid Guid;
			FString GuidError;
			UAnimBlueprint* View = _AnimBlueprintHandler::Load(Params, Code, Error);
			if (View && _AnimBlueprintHandler::ReadGuid(Params, TEXT("node"), Guid, GuidError))
			{
				_AnimBlueprintHandler::FFoundNode Found;
				if (_AnimBlueprintHandler::FindNode(View, Guid, Found) && Found.Node)
				{
					UAnimGraphNode_LayeredBoneBlend* Blend = Cast<UAnimGraphNode_LayeredBoneBlend>(Found.Node);
					if (!Blend)
					{
						return FUnrealMCPResult::Error(TEXT("NodeNotBlend"), TEXT("Node is not a Layered Bone Blend"));
					}
					TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::BlendLayersPayload(Blend);
					Payload->SetStringField(TEXT("path"), View->GetPathName());
					return FUnrealMCPResult::Ok(Payload);
				}
			}
		}
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_LayeredBoneBlend* Blend = Cast<UAnimGraphNode_LayeredBoneBlend>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlend"), TEXT("Node is not a Layered Bone Blend"));
	}
	TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::BlendLayersPayload(Blend);
	Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddBlendPose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_LayeredBoneBlend* Blend = Cast<UAnimGraphNode_LayeredBoneBlend>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlend"), TEXT("Node is not a Layered Bone Blend"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blend->AddPinToBlendByFilter();
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::BlendLayersPayload(Blend), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRemoveBlendPose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_LayeredBoneBlend* Blend = Cast<UAnimGraphNode_LayeredBoneBlend>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlend"), TEXT("Node is not a Layered Bone Blend"));
	}
	bool bHasIndex = false;
	int32 Index = 0;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("index"), bHasIndex, Index, Error) || !bHasIndex)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("index is required") : Error);
	}
	UEdGraphPin* Pin = _AnimBlueprintHandler::FindBlendPosePin(Blend, Index);
	if (!Pin)
	{
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("blend_layer"), FString::FromInt(Index), TArray<FString>());
		Details->SetNumberField(TEXT("layer_count"), Blend->Node.LayerSetup.Num());
		return FUnrealMCPResult::Error(
			TEXT("BlendLayerNotFound"),
			FString::Printf(TEXT("Blend layer %d was not found"), Index),
			Details);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blend->RemovePinFromBlendByFilter(Pin);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::BlendLayersPayload(Blend), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetBlendLayer(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_LayeredBoneBlend* Blend = Cast<UAnimGraphNode_LayeredBoneBlend>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlend"), TEXT("Node is not a Layered Bone Blend"));
	}
	bool bHasIndex = false;
	int32 Index = 0;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("index"), bHasIndex, Index, Error) || !bHasIndex)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("index is required") : Error);
	}
	if (!Blend->Node.LayerSetup.IsValidIndex(Index))
	{
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("blend_layer"), FString::FromInt(Index), TArray<FString>());
		Details->SetNumberField(TEXT("layer_count"), Blend->Node.LayerSetup.Num());
		return FUnrealMCPResult::Error(
			TEXT("BlendLayerNotFound"),
			FString::Printf(TEXT("Blend layer %d was not found"), Index),
			Details);
	}
	bool bHasWeight = false;
	double Weight = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("weight"), bHasWeight, Weight, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Bones = nullptr;
	const bool bHasBones = Params.IsValid() && Params->TryGetArrayField(TEXT("bones"), Bones) && Bones != nullptr;
	if (!bHasBones && !bHasWeight)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bones or weight is required"));
	}
	const FString WeightPin = FString::Printf(TEXT("BlendWeights_%d"), Index);
	if (bHasWeight && !Blend->Node.BlendWeights.IsValidIndex(Index))
	{
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("blend_layer"), FString::FromInt(Index), TArray<FString>());
		Details->SetNumberField(TEXT("layer_count"), Blend->Node.LayerSetup.Num());
		return FUnrealMCPResult::Error(
			TEXT("BlendLayerNotFound"),
			FString::Printf(TEXT("Blend layer %d was not found"), Index),
			Details);
	}
	if (bHasWeight && _AnimBlueprintHandler::PropertyPinConnected(Blend, *WeightPin))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The weight pin is already connected"));
	}
	if (bHasBones && Bones->Num() > 0 && !AnimBP->TargetSkeleton)
	{
		return FUnrealMCPResult::Error(TEXT("SkeletonMissing"), TEXT("Anim Blueprint has no target skeleton"));
	}
	TArray<FBranchFilter> Filters;
	if (bHasBones)
	{
	for (const TSharedPtr<FJsonValue>& Item : *Bones)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Item.IsValid() || !Item->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bones entries must be objects"));
		}
		FString BoneName;
		if (!(*Object)->TryGetStringField(TEXT("bone"), BoneName) || BoneName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bone is required"));
		}
		if (AnimBP->TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(*BoneName) == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(
				TEXT("BoneNotFound"),
				FString::Printf(TEXT("Bone '%s' was not found"), *BoneName),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("bone"),
					BoneName,
					FUnrealMCPUtils::SuggestNameMatches(
						FUnrealMCPUtils::SkeletonBoneNames(AnimBP->TargetSkeleton),
						BoneName,
						5)));
		}
		int32 Depth = 0;
		double DepthNumber = 0.0;
		if ((*Object)->HasField(TEXT("depth")))
		{
			if (!(*Object)->TryGetNumberField(TEXT("depth"), DepthNumber) || !FMath::IsFinite(DepthNumber))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("depth must be an integer"));
			}
			const double Rounded = FMath::RoundToDouble(DepthNumber);
			if (!FMath::IsNearlyEqual(DepthNumber, Rounded) || Rounded < 0.0)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("depth must be an integer >= 0"));
			}
			Depth = static_cast<int32>(Rounded);
		}
		FBranchFilter& Filter = Filters.AddDefaulted_GetRef();
		Filter.BoneName = FName(*BoneName);
		Filter.BlendDepth = Depth;
	}
	}
	const TArray<FBranchFilter>& Current = Blend->Node.LayerSetup[Index].BranchFilters;
	bool bSame = !bHasBones || Current.Num() == Filters.Num();
	for (int32 FilterIndex = 0; bHasBones && bSame && FilterIndex < Current.Num(); ++FilterIndex)
	{
		bSame = Current[FilterIndex].BoneName == Filters[FilterIndex].BoneName
			&& Current[FilterIndex].BlendDepth == Filters[FilterIndex].BlendDepth;
	}
	const bool bWeightChanged = bHasWeight && Blend->Node.BlendWeights.IsValidIndex(Index)
		&& !FMath::IsNearlyEqual(static_cast<double>(Blend->Node.BlendWeights[Index]), Weight);
	if (bSame && !bWeightChanged)
	{
		TSharedPtr<FJsonObject> Unchanged = _AnimBlueprintHandler::BlendLayersPayload(Blend);
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blend->Modify();
	if (bHasBones)
	{
		Blend->Node.LayerSetup[Index].BranchFilters = Filters;
	}
	if (bWeightChanged)
	{
		Blend->Node.BlendWeights[Index] = static_cast<float>(Weight);
		_AnimBlueprintHandler::SetPropertyPin(Blend, *WeightPin, FString::SanitizeFloat(Weight));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::BlendLayersPayload(Blend), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetPinVisibility(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_Base* AnimNode = Cast<UAnimGraphNode_Base>(Node);
	if (!AnimNode)
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), TEXT("This node has no optional pins"));
	}
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}
	bool bHasShown = false;
	bool bShown = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("shown"), bHasShown, bShown, Error) || !bHasShown)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("shown is required") : Error);
	}
	FOptionalPinFromProperty* Optional = nullptr;
	for (FOptionalPinFromProperty& Item : AnimNode->ShowPinForProperties)
	{
		if (Item.PropertyName.ToString().Equals(PropertyName, ESearchCase::IgnoreCase))
		{
			Optional = &Item;
			break;
		}
	}
	if (!Optional)
	{
		TArray<FString> PropertyNames;
		for (const FOptionalPinFromProperty& Item : AnimNode->ShowPinForProperties)
		{
			PropertyNames.Add(Item.PropertyName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("PropertyNotFound"),
			FString::Printf(TEXT("Property '%s' was not found"), *PropertyName)
				+ FUnrealMCPUtils::SuggestNames(PropertyNames, PropertyName, 5),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("property"),
				PropertyName,
				FUnrealMCPUtils::SuggestNameMatches(PropertyNames, PropertyName, 5)));
	}
	if (!Optional->bCanToggleVisibility)
	{
		return FUnrealMCPResult::Error(TEXT("PinNotToggleable"), FString::Printf(TEXT("Property '%s' cannot be shown or hidden"), *PropertyName));
	}
	if (!bShown && _AnimBlueprintHandler::PropertyPinConnected(Node, *Optional->PropertyName.ToString()))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The pin is already connected"));
	}
	if ((Optional->bShowPin != 0) == bShown)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
		Unchanged->SetStringField(TEXT("property"), Optional->PropertyName.ToString());
		Unchanged->SetBoolField(TEXT("shown"), Optional->bShowPin != 0);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString AppliedProperty = Optional->PropertyName.ToString();
	AnimNode->Modify();
	Optional->bShowPin = bShown;
	AnimNode->ReconstructNode();
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("property"), AppliedProperty);
	Payload->SetBoolField(TEXT("shown"), bShown);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetTransitionRule(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node);
	if (!Transition || !Transition->BoundGraph)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotTransition"), TEXT("Node is not a transition"));
	}
	_AnimBlueprintHandler::FRuleSpec Spec;
	if (!_AnimBlueprintHandler::ReadRuleSpec(Params, Spec, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimStateNode* PreviousState = Cast<UAnimStateNode>(Transition->GetPreviousState());
	UAnimGraphNode_AssetPlayerBase* Player = nullptr;
	if (PreviousState && PreviousState->BoundGraph)
	{
		for (UEdGraphNode* GraphNode : PreviousState->BoundGraph->Nodes)
		{
			UAnimGraphNode_AssetPlayerBase* Candidate = Cast<UAnimGraphNode_AssetPlayerBase>(GraphNode);
			if (Candidate && _AnimBlueprintHandler::CanAssign(Candidate))
			{
				Player = Candidate;
				break;
			}
		}
	}
	if (Spec.bNeedsPlayer && !Player)
	{
		return FUnrealMCPResult::Error(TEXT("PlayerNotFound"), TEXT("The source state has no asset player"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_AnimBlueprintHandler::WriteRule(AnimBP, Transition->BoundGraph, Spec, Player, PreviousState, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	Transition->Modify();
	Transition->bAutomaticRuleBasedOnSequencePlayerInState = false;
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::TransitionToJson(Transition), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetConduitRule(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Node);
	if (!Conduit || !Conduit->BoundGraph)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotConduit"), TEXT("Node is not a conduit"));
	}
	_AnimBlueprintHandler::FRuleSpec Spec;
	if (!_AnimBlueprintHandler::ReadRuleSpec(Params, Spec, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Spec.bStateWeight)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("state_weight is not valid on a conduit"));
	}
	UAnimGraphNode_AssetPlayerBase* Player = nullptr;
	if (Spec.bNeedsPlayer)
	{
		FGuid PlayerGuid;
		if (!_AnimBlueprintHandler::ReadGuid(Params, TEXT("player"), PlayerGuid, Error))
		{
			return FUnrealMCPResult::Error(TEXT("PlayerNotFound"), TEXT("player is required"));
		}
		_AnimBlueprintHandler::FFoundNode FoundPlayer;
		if (!_AnimBlueprintHandler::FindNode(AnimBP, PlayerGuid, FoundPlayer) || !FoundPlayer.Node || FoundPlayer.bInherited)
		{
			return FUnrealMCPResult::Error(TEXT("PlayerNotFound"), FString::Printf(TEXT("Player '%s' was not found"), *PlayerGuid.ToString()));
		}
		Player = Cast<UAnimGraphNode_AssetPlayerBase>(FoundPlayer.Node);
		if (!Player || !_AnimBlueprintHandler::CanAssign(Player))
		{
			return FUnrealMCPResult::Error(TEXT("PlayerNotFound"), TEXT("player is not an asset player in this Blueprint"));
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_AnimBlueprintHandler::WriteRule(AnimBP, Conduit->BoundGraph, Spec, Player, nullptr, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Conduit->NodeGuid.ToString());
	Payload->SetStringField(TEXT("name"), Conduit->GetStateName());
	Payload->SetStringField(TEXT("rule_graph"), Conduit->BoundGraph->GetName());
	Payload->SetStringField(TEXT("getter"), Spec.Getter);
	Payload->SetStringField(TEXT("compare"), Spec.Compare);
	Payload->SetNumberField(TEXT("threshold"), Spec.Threshold);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetPinBinding(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_Base* AnimNode = Cast<UAnimGraphNode_Base>(Node);
	if (!AnimNode)
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), TEXT("This node has no optional pins"));
	}
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}
	bool bHasVariable = false;
	FString Variable;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("variable"), bHasVariable, Variable, Error) || !bHasVariable)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("variable is required") : Error);
	}
	FOptionalPinFromProperty* Optional = nullptr;
	for (FOptionalPinFromProperty& Item : AnimNode->ShowPinForProperties)
	{
		if (Item.PropertyName.ToString().Equals(PropertyName, ESearchCase::IgnoreCase))
		{
			Optional = &Item;
			break;
		}
	}
	if (!Optional)
	{
		TArray<FString> PropertyNames;
		for (const FOptionalPinFromProperty& Item : AnimNode->ShowPinForProperties)
		{
			PropertyNames.Add(Item.PropertyName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("PropertyNotFound"),
			FString::Printf(TEXT("Property '%s' was not found"), *PropertyName)
				+ FUnrealMCPUtils::SuggestNames(PropertyNames, PropertyName, 5),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("property"),
				PropertyName,
				FUnrealMCPUtils::SuggestNameMatches(PropertyNames, PropertyName, 5)));
	}
	if (_AnimBlueprintHandler::PropertyPinConnected(Node, *Optional->PropertyName.ToString()))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The pin is already connected"));
	}
	const FName PropertyKey = Optional->PropertyName;
	const FString CurrentBinding = _AnimBlueprintHandler::BindingText(AnimNode, PropertyKey);
	if (Variable.IsEmpty())
	{
		if (CurrentBinding.IsEmpty())
		{
			TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
			Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
			Unchanged->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
			Unchanged->SetStringField(TEXT("property"), PropertyKey.ToString());
			Unchanged->SetStringField(TEXT("binding"), FString());
			return FUnrealMCPResult::Ok(Unchanged);
		}
	}
	else
	{
		FEdGraphPinType VariableType;
		if (!_AnimBlueprintHandler::FindMemberPinType(AnimBP, FName(*Variable), VariableType))
		{
			TArray<FString> VariableNames;
			for (const FBPVariableDescription& VariableDescription : AnimBP->NewVariables)
			{
				VariableNames.Add(VariableDescription.VarName.ToString());
			}
			return FUnrealMCPResult::Error(
				TEXT("VariableNotFound"),
				FString::Printf(TEXT("Variable '%s' was not found"), *Variable)
					+ FUnrealMCPUtils::SuggestNames(VariableNames, Variable, 5),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("variable"),
					Variable,
					FUnrealMCPUtils::SuggestNameMatches(VariableNames, Variable, 5)));
		}
		FProperty* NodeProperty = _AnimBlueprintHandler::FindNodeStructProperty(AnimNode, PropertyKey);
		FEdGraphPinType PropertyType;
		if (!NodeProperty || !GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(NodeProperty, PropertyType)
			|| !_AnimBlueprintHandler::SamePinType(VariableType, PropertyType))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidType"), FString::Printf(TEXT("Variable '%s' does not match %s"), *Variable, *PropertyKey.ToString()));
		}
		if (CurrentBinding.Equals(Variable, ESearchCase::IgnoreCase))
		{
			TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
			Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
			Unchanged->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
			Unchanged->SetStringField(TEXT("property"), PropertyKey.ToString());
			Unchanged->SetStringField(TEXT("binding"), CurrentBinding);
			return FUnrealMCPResult::Ok(Unchanged);
		}
		if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		AnimNode->Modify();
		FAnimGraphNodePropertyBinding Binding;
		Binding.PropertyName = PropertyKey;
		Binding.PropertyPath.Add(Variable);
		Binding.PathAsText = FText::FromString(Variable);
		Binding.Type = EAnimGraphNodePropertyBindingType::Property;
		Binding.bIsBound = true;
		Binding.PinType = VariableType;
		AnimNode->PropertyBindings.Add(PropertyKey, Binding);
		const bool bCanShow = Optional->bCanToggleVisibility && Optional->bShowPin == 0;
		if (bCanShow)
		{
			Optional->bShowPin = true;
			AnimNode->ReconstructNode();
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
		Payload->SetStringField(TEXT("property"), PropertyKey.ToString());
		Payload->SetStringField(TEXT("binding"), Variable);
		return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	AnimNode->Modify();
	AnimNode->PropertyBindings.Remove(PropertyKey);
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("property"), PropertyKey.ToString());
	Payload->SetStringField(TEXT("binding"), FString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddBlendListPose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_BlendListByInt* Blend = Cast<UAnimGraphNode_BlendListByInt>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlendList"), TEXT("Node is not a Blend Poses by Int"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blend->AddPinToBlendList();
	TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::NodeToJson(Blend);
	Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRemoveBlendListPose(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_BlendListByInt* Blend = Cast<UAnimGraphNode_BlendListByInt>(Node);
	if (!Blend)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotBlendList"), TEXT("Node is not a Blend Poses by Int"));
	}
	bool bHasIndex = false;
	int32 Index = 0;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("index"), bHasIndex, Index, Error) || !bHasIndex)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("index is required") : Error);
	}
	UEdGraphPin* Pin = _AnimBlueprintHandler::FindBlendListPosePin(Blend, Index);
	if (!Pin)
	{
		int32 PoseCount = 0;
		for (UEdGraphPin* Existing : Blend->Pins)
		{
			if (Existing && !Existing->bOrphanedPin && Existing->GetName().StartsWith(TEXT("BlendPose_")))
			{
				++PoseCount;
			}
		}
		return _AnimBlueprintHandler::BlendPoseNotFoundError(Index, PoseCount);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Blend->RemovePinFromBlendList(Pin);
	TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::NodeToJson(Blend);
	Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetIk(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_TwoBoneIK* Ik = Cast<UAnimGraphNode_TwoBoneIK>(Node);
	if (!Ik)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotIk"), TEXT("Node is not a Two Bone IK"));
	}
	bool bHasBone = false;
	bool bHasEffectorBone = false;
	bool bHasSpace = false;
	bool bHasStretch = false;
	FString Bone;
	FString EffectorBone;
	FString SpaceText;
	bool bStretch = false;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("bone"), bHasBone, Bone, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("effector_bone"), bHasEffectorBone, EffectorBone, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("effector_space"), bHasSpace, SpaceText, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("allow_stretching"), bHasStretch, bStretch, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHasEffector = false;
	bool bHasJoint = false;
	FVector Effector = Ik->Node.EffectorLocation;
	FVector Joint = Ik->Node.JointTargetLocation;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("effector"), Effector, bHasEffector, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("joint_target"), Joint, bHasJoint, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasBone && !bHasEffectorBone && !bHasSpace && !bHasStretch && !bHasEffector && !bHasJoint)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one IK field is required"));
	}
	auto RequireBone = [&AnimBP](const FString& Name, FString& OutCode, FString& OutError) -> bool
	{
		if (!AnimBP->TargetSkeleton)
		{
			OutCode = TEXT("SkeletonMissing");
			OutError = TEXT("Anim Blueprint has no target skeleton");
			return false;
		}
		if (AnimBP->TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(*Name) == INDEX_NONE)
		{
			OutCode = TEXT("BoneNotFound");
			OutError = FString::Printf(TEXT("Bone '%s' was not found"), *Name);
			return false;
		}
		return true;
	};
	if (bHasBone && !Bone.IsEmpty() && !RequireBone(Bone, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bHasEffectorBone && !EffectorBone.IsEmpty() && !RequireBone(EffectorBone, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	EBoneControlSpace Space = Ik->Node.EffectorLocationSpace;
	if (bHasSpace)
	{
		const FString Key = SpaceText.ToLower();
		if (Key == TEXT("world"))
		{
			Space = BCS_WorldSpace;
		}
		else if (Key == TEXT("component"))
		{
			Space = BCS_ComponentSpace;
		}
		else if (Key == TEXT("parent_bone"))
		{
			Space = BCS_ParentBoneSpace;
		}
		else if (Key == TEXT("bone"))
		{
			Space = BCS_BoneSpace;
		}
		else
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Unknown effector_space '%s'"), *SpaceText));
		}
	}
	if ((bHasEffector && _AnimBlueprintHandler::PropertyPinConnected(Ik, TEXT("EffectorLocation")))
		|| (bHasJoint && _AnimBlueprintHandler::PropertyPinConnected(Ik, TEXT("JointTargetLocation"))))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The IK pin is already connected"));
	}
	const bool bBoneChanged = bHasBone && Ik->Node.IKBone.BoneName != FName(*Bone);
	const bool bEffectorBoneChanged = bHasEffectorBone && Ik->Node.EffectorTarget.BoneReference.BoneName != FName(*EffectorBone);
	const bool bSpaceChanged = bHasSpace && Ik->Node.EffectorLocationSpace != Space;
	const bool bStretchChanged = bHasStretch && (Ik->Node.bAllowStretching != 0) != bStretch;
	const bool bEffectorChanged = bHasEffector && !Ik->Node.EffectorLocation.Equals(Effector);
	const bool bJointChanged = bHasJoint && !Ik->Node.JointTargetLocation.Equals(Joint);
	if (!bBoneChanged && !bEffectorBoneChanged && !bSpaceChanged && !bStretchChanged && !bEffectorChanged && !bJointChanged)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Ik->NodeGuid.ToString());
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Ik->Modify();
	if (bBoneChanged)
	{
		Ik->Node.IKBone.BoneName = FName(*Bone);
	}
	if (bEffectorBoneChanged)
	{
		Ik->Node.EffectorTarget.bUseSocket = false;
		Ik->Node.EffectorTarget.BoneReference.BoneName = FName(*EffectorBone);
	}
	if (bSpaceChanged)
	{
		Ik->Node.EffectorLocationSpace = Space;
	}
	if (bStretchChanged)
	{
		Ik->Node.bAllowStretching = bStretch;
	}
	if (bEffectorChanged)
	{
		Ik->Node.EffectorLocation = Effector;
		_AnimBlueprintHandler::SetPropertyPin(Ik, TEXT("EffectorLocation"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), Effector.X, Effector.Y, Effector.Z));
	}
	if (bJointChanged)
	{
		Ik->Node.JointTargetLocation = Joint;
		_AnimBlueprintHandler::SetPropertyPin(Ik, TEXT("JointTargetLocation"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), Joint.X, Joint.Y, Joint.Z));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Ik->NodeGuid.ToString());
	Payload->SetStringField(TEXT("bone"), Ik->Node.IKBone.BoneName.ToString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetModifyBone(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_ModifyBone* ModifyBone = Cast<UAnimGraphNode_ModifyBone>(Node);
	if (!ModifyBone)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotModifyBone"), TEXT("Node is not a Modify Bone"));
	}
	bool bHasBone = false;
	bool bHasTranslationMode = false;
	bool bHasRotationMode = false;
	bool bHasScaleMode = false;
	bool bHasTranslationSpace = false;
	bool bHasRotationSpace = false;
	bool bHasScaleSpace = false;
	FString Bone;
	FString TranslationModeText;
	FString RotationModeText;
	FString ScaleModeText;
	FString TranslationSpaceText;
	FString RotationSpaceText;
	FString ScaleSpaceText;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("bone"), bHasBone, Bone, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("translation_mode"), bHasTranslationMode, TranslationModeText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("rotation_mode"), bHasRotationMode, RotationModeText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("scale_mode"), bHasScaleMode, ScaleModeText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("translation_space"), bHasTranslationSpace, TranslationSpaceText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("rotation_space"), bHasRotationSpace, RotationSpaceText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("scale_space"), bHasScaleSpace, ScaleSpaceText, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHasTranslation = false;
	bool bHasRotation = false;
	bool bHasScale = false;
	FVector Translation = ModifyBone->Node.Translation;
	FRotator Rotation = ModifyBone->Node.Rotation;
	FVector Scale = ModifyBone->Node.Scale;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("translation"), Translation, bHasTranslation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bHasRotation, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bHasScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasBone && !bHasTranslationMode && !bHasRotationMode && !bHasScaleMode && !bHasTranslationSpace && !bHasRotationSpace && !bHasScaleSpace
		&& !bHasTranslation && !bHasRotation && !bHasScale)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one modify bone field is required"));
	}
	auto ParseMode = [](const FString& Text, EBoneModificationMode& OutMode, FString& OutError) -> bool
	{
		const FString Key = Text.ToLower();
		if (Key == TEXT("ignore"))
		{
			OutMode = BMM_Ignore;
		}
		else if (Key == TEXT("replace"))
		{
			OutMode = BMM_Replace;
		}
		else if (Key == TEXT("additive"))
		{
			OutMode = BMM_Additive;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown mode '%s'"), *Text);
			return false;
		}
		return true;
	};
	auto ParseSpace = [](const FString& Text, EBoneControlSpace& OutSpace, FString& OutError) -> bool
	{
		const FString Key = Text.ToLower();
		if (Key == TEXT("world"))
		{
			OutSpace = BCS_WorldSpace;
		}
		else if (Key == TEXT("component"))
		{
			OutSpace = BCS_ComponentSpace;
		}
		else if (Key == TEXT("parent_bone"))
		{
			OutSpace = BCS_ParentBoneSpace;
		}
		else if (Key == TEXT("bone"))
		{
			OutSpace = BCS_BoneSpace;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unknown space '%s'"), *Text);
			return false;
		}
		return true;
	};
	EBoneModificationMode TranslationMode = ModifyBone->Node.TranslationMode;
	EBoneModificationMode RotationMode = ModifyBone->Node.RotationMode;
	EBoneModificationMode ScaleMode = ModifyBone->Node.ScaleMode;
	EBoneControlSpace TranslationSpace = ModifyBone->Node.TranslationSpace;
	EBoneControlSpace RotationSpace = ModifyBone->Node.RotationSpace;
	EBoneControlSpace ScaleSpace = ModifyBone->Node.ScaleSpace;
	if ((bHasTranslationMode && !ParseMode(TranslationModeText, TranslationMode, Error))
		|| (bHasRotationMode && !ParseMode(RotationModeText, RotationMode, Error))
		|| (bHasScaleMode && !ParseMode(ScaleModeText, ScaleMode, Error))
		|| (bHasTranslationSpace && !ParseSpace(TranslationSpaceText, TranslationSpace, Error))
		|| (bHasRotationSpace && !ParseSpace(RotationSpaceText, RotationSpace, Error))
		|| (bHasScaleSpace && !ParseSpace(ScaleSpaceText, ScaleSpace, Error)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bHasBone && !Bone.IsEmpty())
	{
		if (!AnimBP->TargetSkeleton)
		{
			return FUnrealMCPResult::Error(TEXT("SkeletonMissing"), TEXT("Anim Blueprint has no target skeleton"));
		}
		if (AnimBP->TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(*Bone) == INDEX_NONE)
		{
			return FUnrealMCPResult::Error(
				TEXT("BoneNotFound"),
				FString::Printf(TEXT("Bone '%s' was not found"), *Bone),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("bone"),
					Bone,
					FUnrealMCPUtils::SuggestNameMatches(
						FUnrealMCPUtils::SkeletonBoneNames(AnimBP->TargetSkeleton),
						Bone,
						5)));
		}
	}
	if ((bHasTranslation && _AnimBlueprintHandler::PropertyPinConnected(ModifyBone, TEXT("Translation")))
		|| (bHasRotation && _AnimBlueprintHandler::PropertyPinConnected(ModifyBone, TEXT("Rotation")))
		|| (bHasScale && _AnimBlueprintHandler::PropertyPinConnected(ModifyBone, TEXT("Scale"))))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The modify bone pin is already connected"));
	}
	const bool bChanged = (bHasBone && ModifyBone->Node.BoneToModify.BoneName != FName(*Bone))
		|| (bHasTranslationMode && ModifyBone->Node.TranslationMode != TranslationMode)
		|| (bHasRotationMode && ModifyBone->Node.RotationMode != RotationMode)
		|| (bHasScaleMode && ModifyBone->Node.ScaleMode != ScaleMode)
		|| (bHasTranslationSpace && ModifyBone->Node.TranslationSpace != TranslationSpace)
		|| (bHasRotationSpace && ModifyBone->Node.RotationSpace != RotationSpace)
		|| (bHasScaleSpace && ModifyBone->Node.ScaleSpace != ScaleSpace)
		|| (bHasTranslation && !ModifyBone->Node.Translation.Equals(Translation))
		|| (bHasRotation && !ModifyBone->Node.Rotation.Equals(Rotation))
		|| (bHasScale && !ModifyBone->Node.Scale.Equals(Scale));
	if (!bChanged)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), ModifyBone->NodeGuid.ToString());
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	ModifyBone->Modify();
	if (bHasBone)
	{
		ModifyBone->Node.BoneToModify.BoneName = FName(*Bone);
	}
	if (bHasTranslationMode)
	{
		ModifyBone->Node.TranslationMode = TranslationMode;
	}
	if (bHasRotationMode)
	{
		ModifyBone->Node.RotationMode = RotationMode;
	}
	if (bHasScaleMode)
	{
		ModifyBone->Node.ScaleMode = ScaleMode;
	}
	if (bHasTranslationSpace)
	{
		ModifyBone->Node.TranslationSpace = TranslationSpace;
	}
	if (bHasRotationSpace)
	{
		ModifyBone->Node.RotationSpace = RotationSpace;
	}
	if (bHasScaleSpace)
	{
		ModifyBone->Node.ScaleSpace = ScaleSpace;
	}
	if (bHasTranslation)
	{
		ModifyBone->Node.Translation = Translation;
		_AnimBlueprintHandler::SetPropertyPin(ModifyBone, TEXT("Translation"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), Translation.X, Translation.Y, Translation.Z));
	}
	if (bHasRotation)
	{
		ModifyBone->Node.Rotation = Rotation;
		_AnimBlueprintHandler::SetPropertyPin(ModifyBone, TEXT("Rotation"), FString::Printf(TEXT("(Pitch=%f,Yaw=%f,Roll=%f)"), Rotation.Pitch, Rotation.Yaw, Rotation.Roll));
	}
	if (bHasScale)
	{
		ModifyBone->Node.Scale = Scale;
		_AnimBlueprintHandler::SetPropertyPin(ModifyBone, TEXT("Scale"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), Scale.X, Scale.Y, Scale.Z));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), ModifyBone->NodeGuid.ToString());
	Payload->SetStringField(TEXT("bone"), ModifyBone->Node.BoneToModify.BoneName.ToString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetAdditive(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = nullptr;
	UEdGraphNode* Node = nullptr;
	if (!_AnimBlueprintHandler::LoadOwnedNode(Params, AnimBP, Node, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimGraphNode_ApplyAdditive* Additive = Cast<UAnimGraphNode_ApplyAdditive>(Node);
	if (!Additive)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotAdditive"), TEXT("Node is not an Apply Additive"));
	}
	bool bHasAlpha = false;
	double Alpha = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("alpha"), bHasAlpha, Alpha, Error) || !bHasAlpha)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("alpha is required") : Error);
	}
	if (_AnimBlueprintHandler::PropertyPinConnected(Additive, TEXT("Alpha")))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The alpha pin is already connected"));
	}
	if (FMath::IsNearlyEqual(static_cast<double>(Additive->Node.Alpha), Alpha))
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Additive->NodeGuid.ToString());
		Unchanged->SetNumberField(TEXT("alpha"), Additive->Node.Alpha);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Additive->Modify();
	Additive->Node.Alpha = static_cast<float>(Alpha);
	_AnimBlueprintHandler::SetPropertyPin(Additive, TEXT("Alpha"), FString::SanitizeFloat(Alpha));
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Additive->NodeGuid.ToString());
	Payload->SetNumberField(TEXT("alpha"), Additive->Node.Alpha);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}
