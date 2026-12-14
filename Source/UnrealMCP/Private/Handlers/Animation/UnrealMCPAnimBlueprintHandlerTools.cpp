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

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::Describe(AnimBP));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListGraphs(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_AnimBlueprintHandler::FIndex Index;
	_AnimBlueprintHandler::BuildIndex(AnimBP, Index);
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("graphs"), Index.Graphs));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListStateMachines(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_AnimBlueprintHandler::FIndex Index;
	_AnimBlueprintHandler::BuildIndex(AnimBP, Index);
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("state_machines"), Index.StateMachines));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListPlayers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_AnimBlueprintHandler::FIndex Index;
	_AnimBlueprintHandler::BuildIndex(AnimBP, Index);
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("players"), Index.Players));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListSlots(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_AnimBlueprintHandler::FIndex Index;
	_AnimBlueprintHandler::BuildIndex(AnimBP, Index);
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("slots"), Index.Slots));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListLayers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	_AnimBlueprintHandler::FIndex Index;
	_AnimBlueprintHandler::BuildIndex(AnimBP, Index);
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("layers"), Index.Layers));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListOverrides(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<TSharedPtr<FJsonValue>> Overrides;
	for (const FAnimParentNodeAssetOverride& Override : AnimBP->ParentAssetOverrides)
	{
		_AnimBlueprintHandler::FFoundNode Found;
		const bool bFound = _AnimBlueprintHandler::FindNode(AnimBP, Override.ParentNodeGuid, Found);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("guid"), Override.ParentNodeGuid.ToString());
		Json->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Override.NewAsset));
		Json->SetBoolField(TEXT("found"), bFound);
		Json->SetStringField(TEXT("class"), bFound && Found.Node ? Found.Node->GetClass()->GetName() : FString());
		Json->SetStringField(
			TEXT("title"),
			bFound && Found.Node ? Found.Node->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
		Json->SetStringField(TEXT("owner"), bFound && Found.Owner ? Found.Owner->GetPathName() : FString());
		Overrides.Add(MakeShared<FJsonValueObject>(Json));
	}
	return FUnrealMCPResult::Ok(_AnimBlueprintHandler::ListPayload(Params, AnimBP, TEXT("overrides"), Overrides));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString TypeText = FUnrealMCPUtils::GetStringParam(Params, TEXT("blueprint_type"), TEXT("normal")).ToLower();
	const bool bInterface = TypeText == TEXT("interface");
	if (!bInterface && TypeText != TEXT("normal"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Unknown blueprint_type '%s'"), *TypeText));
	}

	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(Path, Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	USkeleton* Skeleton = nullptr;
	USkeletalMesh* PreviewMesh = nullptr;
	UClass* ParentClass = UAnimInstance::StaticClass();
	if (!bInterface)
	{
		const FString SkeletonPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("skeleton"));
		if (SkeletonPath.IsEmpty())
		{
			Package->MarkPendingKill();
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("skeleton is required"));
		}
		UObject* SkeletonObject = FUnrealMCPUtils::LoadAsset(SkeletonPath, Error);
		Skeleton = Cast<USkeleton>(SkeletonObject);
		if (!SkeletonObject)
		{
			Package->MarkPendingKill();
			return FUnrealMCPResult::Error(TEXT("SkeletonNotFound"), Error);
		}
		if (!Skeleton)
		{
			Package->MarkPendingKill();
			return FUnrealMCPResult::Error(TEXT("NotSkeleton"), FString::Printf(TEXT("Asset '%s' is not a Skeleton"), *SkeletonPath));
		}

		const FString ParentClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_class"), TEXT("/Script/Engine.AnimInstance"));
		ParentClass = FUnrealMCPUtils::ResolveClass(ParentClassName, Error);
		if (!ParentClass)
		{
			Package->MarkPendingKill();
			return FUnrealMCPUtils::ClassNotFoundError(ParentClassName, Error);
		}
		if (!ParentClass->IsChildOf(UAnimInstance::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
		{
			Package->MarkPendingKill();
			return FUnrealMCPResult::Error(
				TEXT("InvalidParentClass"),
				FString::Printf(TEXT("Cannot create an Anim Blueprint from %s"), *ParentClass->GetName()));
		}
		if (UAnimBlueprintGeneratedClass* GeneratedParent = Cast<UAnimBlueprintGeneratedClass>(ParentClass))
		{
			USkeleton* ParentSkeleton = GeneratedParent->GetTargetSkeleton();
			if (ParentSkeleton && !ParentSkeleton->IsCompatible(Skeleton))
			{
				Package->MarkPendingKill();
				return FUnrealMCPResult::Error(TEXT("SkeletonMismatch"), TEXT("Parent Anim Blueprint uses a different skeleton"));
			}
		}

		const FString PreviewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("preview_mesh"));
		if (!PreviewPath.IsEmpty())
		{
			UObject* MeshObject = FUnrealMCPUtils::LoadAsset(PreviewPath, Error);
			PreviewMesh = Cast<USkeletalMesh>(MeshObject);
			if (!MeshObject)
			{
				Package->MarkPendingKill();
				return FUnrealMCPResult::Error(TEXT("MeshNotFound"), Error);
			}
			if (!PreviewMesh)
			{
				Package->MarkPendingKill();
				return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), FString::Printf(TEXT("Asset '%s' is not a Skeletal Mesh"), *PreviewPath));
			}
			if (!Skeleton->IsCompatibleMesh(PreviewMesh))
			{
				Package->MarkPendingKill();
				return FUnrealMCPResult::Error(TEXT("MeshIncompatible"), TEXT("Preview mesh is not compatible with the target skeleton"));
			}
		}
	}

	UAnimBlueprintFactory* Factory = bInterface
		? NewObject<UAnimLayerInterfaceFactory>()
		: NewObject<UAnimBlueprintFactory>();
	Factory->bEditAfterNew = false;
	Factory->BlueprintType = bInterface ? BPTYPE_Interface : BPTYPE_Normal;
	Factory->ParentClass = ParentClass;
	Factory->TargetSkeleton = Skeleton;
	Factory->PreviewSkeletalMesh = PreviewMesh;

	UAnimBlueprint* AnimBP = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(
		UAnimBlueprint::StaticClass(),
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone,
		nullptr,
		GWarn));
	if (!AnimBP)
	{
		Package->MarkPendingKill();
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Anim Blueprint factory failed"));
	}

	FUnrealMCPUtils::RegisterCreatedAsset(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::Describe(AnimBP), true, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleCompile(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(AnimBP));
	Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(AnimBP, Params, Payload);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetPreview(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bHasMesh = false;
	bool bHasPreviewBlueprint = false;
	bool bHasMethod = false;
	bool bHasTag = false;
	FString MeshPath;
	FString PreviewBlueprintPath;
	FString MethodText;
	FString Tag;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("preview_mesh"), bHasMesh, MeshPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("preview_animation_blueprint"), bHasPreviewBlueprint, PreviewBlueprintPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("preview_method"), bHasMethod, MethodText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("preview_tag"), bHasTag, Tag, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasMesh && !bHasPreviewBlueprint && !bHasMethod && !bHasTag)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one preview field is required"));
	}

	USkeletalMesh* Mesh = nullptr;
	if (bHasMesh && !MeshPath.IsEmpty())
	{
		UObject* MeshObject = FUnrealMCPUtils::LoadAsset(MeshPath, Error);
		Mesh = Cast<USkeletalMesh>(MeshObject);
		if (!MeshObject)
		{
			return FUnrealMCPResult::Error(TEXT("MeshNotFound"), Error);
		}
		if (!Mesh)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeletalMesh"), FString::Printf(TEXT("Asset '%s' is not a Skeletal Mesh"), *MeshPath));
		}
		if (!AnimBP->TargetSkeleton)
		{
			return FUnrealMCPResult::Error(TEXT("SkeletonMissing"), TEXT("Anim Blueprint has no target skeleton"));
		}
		if (!AnimBP->TargetSkeleton->IsCompatibleMesh(Mesh))
		{
			return FUnrealMCPResult::Error(TEXT("MeshIncompatible"), TEXT("Preview mesh is not compatible with the target skeleton"));
		}
	}

	UAnimBlueprint* PreviewBlueprint = nullptr;
	if (bHasPreviewBlueprint && !PreviewBlueprintPath.IsEmpty())
	{
		UObject* PreviewObject = FUnrealMCPUtils::LoadAsset(PreviewBlueprintPath, Error);
		PreviewBlueprint = Cast<UAnimBlueprint>(PreviewObject);
		if (!PreviewObject)
		{
			return FUnrealMCPResult::Error(TEXT("AnimBlueprintNotFound"), Error);
		}
		if (!PreviewBlueprint)
		{
			return FUnrealMCPResult::Error(
				TEXT("NotAnimBlueprint"),
				FString::Printf(TEXT("Asset '%s' is not an Anim Blueprint"), *PreviewBlueprintPath));
		}
		if (PreviewBlueprint == AnimBP)
		{
			return FUnrealMCPResult::Error(TEXT("PreviewSelf"), TEXT("An Anim Blueprint cannot preview itself"));
		}
		if (AnimBP->TargetSkeleton && PreviewBlueprint->TargetSkeleton
			&& !AnimBP->TargetSkeleton->IsCompatible(PreviewBlueprint->TargetSkeleton))
		{
			return FUnrealMCPResult::Error(TEXT("SkeletonMismatch"), TEXT("Preview Anim Blueprint uses a different skeleton"));
		}
	}

	EPreviewAnimationBlueprintApplicationMethod Method = AnimBP->GetPreviewAnimationBlueprintApplicationMethod();
	if (bHasMethod && !_AnimBlueprintHandler::ParsePreviewMethod(MethodText, Method, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bMeshChanged = bHasMesh && static_cast<const UAnimBlueprint*>(AnimBP)->GetPreviewMesh() != Mesh;
	const bool bPreviewChanged = bHasPreviewBlueprint && AnimBP->GetPreviewAnimationBlueprint() != PreviewBlueprint;
	const bool bMethodChanged = bHasMethod && AnimBP->GetPreviewAnimationBlueprintApplicationMethod() != Method;
	const bool bTagChanged = bHasTag && AnimBP->GetPreviewAnimationBlueprintTag() != FName(*Tag);
	if (!bMeshChanged && !bPreviewChanged && !bMethodChanged && !bTagChanged)
	{
		return FUnrealMCPResult::Ok(_AnimBlueprintHandler::Describe(AnimBP));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bMeshChanged)
	{
		AnimBP->SetPreviewMesh(Mesh, true);
	}
	if (bPreviewChanged)
	{
		AnimBP->SetPreviewAnimationBlueprint(PreviewBlueprint);
	}
	if (bMethodChanged)
	{
		AnimBP->SetPreviewAnimationBlueprintApplicationMethod(Method);
	}
	if (bTagChanged)
	{
		AnimBP->SetPreviewAnimationBlueprintTag(FName(*Tag));
	}
	return FUnrealMCPUtils::FinishAssetWrite(AnimBP, Params, _AnimBlueprintHandler::Describe(AnimBP));
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetPlayer(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FGuid Guid;
	const FString NodeText = FUnrealMCPUtils::GetStringParam(Params, TEXT("node"));
	if (!FGuid::Parse(NodeText, Guid))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("node must be a guid"));
	}
	_AnimBlueprintHandler::FFoundNode Found;
	if (!_AnimBlueprintHandler::FindNode(AnimBP, Guid, Found) || !Found.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, NodeText, FString::Printf(TEXT("Node '%s' was not found"), *NodeText));
	}
	UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(Found.Node);
	if (!Player)
	{
		return FUnrealMCPResult::Error(TEXT("PlayerNotSupported"), TEXT("This node cannot be assigned an animation"));
	}
	if (Found.bInherited)
	{
		return FUnrealMCPResult::Error(TEXT("InheritedNode"), TEXT("Inherited players are changed with set_override"));
	}

	bool bHasAnimation = false;
	bool bHasGroup = false;
	bool bHasRole = false;
	bool bHasScope = false;
	bool bHasLoop = false;
	bool bHasPlayRate = false;
	bool bHasStart = false;
	bool bHasX = false;
	bool bHasY = false;
	bool bHasZ = false;
	bool bHasExplicit = false;
	bool bHasTeleport = false;
	bool bHasSource = false;
	bool bHasPivot = false;
	bool bHasAlpha = false;
	FString AnimationPath;
	FString GroupText;
	FString RoleText;
	FString ScopeText;
	FString SourceSocket;
	FString PivotSocket;
	bool bLoop = false;
	bool bTeleport = false;
	double PlayRate = 1.0;
	double StartPosition = 0.0;
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	double ExplicitTime = 0.0;
	double Alpha = 1.0;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("animation"), bHasAnimation, AnimationPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("sync_group"), bHasGroup, GroupText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("sync_role"), bHasRole, RoleText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("sync_scope"), bHasScope, ScopeText, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("loop"), bHasLoop, bLoop, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("play_rate"), bHasPlayRate, PlayRate, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("start_position"), bHasStart, StartPosition, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("z"), bHasZ, Z, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("explicit_time"), bHasExplicit, ExplicitTime, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("teleport"), bHasTeleport, bTeleport, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("source_socket"), bHasSource, SourceSocket, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("pivot_socket"), bHasPivot, PivotSocket, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("alpha"), bHasAlpha, Alpha, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	UAnimGraphNode_SequencePlayer* SequencePlayer = Cast<UAnimGraphNode_SequencePlayer>(Player);
	UAnimGraphNode_BlendSpacePlayer* BlendPlayer = Cast<UAnimGraphNode_BlendSpacePlayer>(Player);
	UAnimGraphNode_SequenceEvaluator* Evaluator = Cast<UAnimGraphNode_SequenceEvaluator>(Player);
	UAnimGraphNode_AimOffsetLookAt* Aim = Cast<UAnimGraphNode_AimOffsetLookAt>(Player);
	bool bHasLook = false;
	FVector LookAt = Aim ? Aim->Node.LookAtLocation : FVector::ZeroVector;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("look_at"), LookAt, bHasLook, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasAnimation && !bHasGroup && !bHasRole && !bHasScope && !bHasLoop && !bHasPlayRate && !bHasStart && !bHasX && !bHasY && !bHasZ
		&& !bHasExplicit && !bHasTeleport && !bHasSource && !bHasPivot && !bHasAlpha && !bHasLook)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one player field is required"));
	}
	if ((bHasPlayRate && !SequencePlayer && !BlendPlayer)
		|| (bHasLoop && !SequencePlayer && !BlendPlayer && !Evaluator)
		|| (bHasStart && !SequencePlayer && !Evaluator)
		|| ((bHasX || bHasY || bHasZ) && !BlendPlayer)
		|| ((bHasExplicit || bHasTeleport) && !Evaluator)
		|| ((bHasSource || bHasPivot || bHasLook || bHasAlpha) && !Aim))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("This player does not have that playback field"));
	}
	auto SocketMissing = [&AnimBP](const FString& SocketName) -> bool
	{
		return !SocketName.IsEmpty()
			&& (!AnimBP->TargetSkeleton || AnimBP->TargetSkeleton->FindSocket(*SocketName) == nullptr);
	};
	if ((bHasSource && SocketMissing(SourceSocket)) || (bHasPivot && SocketMissing(PivotSocket)))
	{
		const FString MissingSocket = (bHasSource && SocketMissing(SourceSocket))
			? SourceSocket
			: PivotSocket;
		TArray<FString> Candidates;
		if (AnimBP->TargetSkeleton)
		{
			for (const USkeletalMeshSocket* Socket : AnimBP->TargetSkeleton->Sockets)
			{
				if (Socket)
				{
					Candidates.AddUnique(Socket->SocketName.ToString());
				}
			}
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("SocketNotFound"),
			TEXT("socket"),
			MissingSocket,
			TEXT("The socket was not found on the target skeleton"),
			Candidates);
	}
	const TCHAR* LoopPin = Evaluator ? TEXT("bShouldLoop") : (SequencePlayer ? TEXT("bLoopAnimation") : TEXT("bLoop"));
	if ((bHasLoop && _AnimBlueprintHandler::PropertyPinConnected(Player, LoopPin))
		|| (bHasPlayRate && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("PlayRate")))
		|| (bHasStart && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("StartPosition")))
		|| (bHasX && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("X")))
		|| (bHasY && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("Y")))
		|| (bHasZ && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("Z")))
		|| (bHasExplicit && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("ExplicitTime")))
		|| (bHasTeleport && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("bTeleportToExplicitTime")))
		|| (bHasSource && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("SourceSocketName")))
		|| (bHasPivot && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("PivotSocketName")))
		|| (bHasLook && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("LookAtLocation")))
		|| (bHasAlpha && _AnimBlueprintHandler::PropertyPinConnected(Player, TEXT("Alpha"))))
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The playback pin is already connected"));
	}

	UAnimationAsset* Asset = nullptr;
	if (bHasAnimation)
	{
		if (!_AnimBlueprintHandler::CanAssign(Player))
		{
			return FUnrealMCPResult::Error(TEXT("PlayerNotSupported"), TEXT("This node cannot be assigned an animation"));
		}
		Asset = _AnimBlueprintHandler::LoadAnimation(AnimationPath, Code, Error);
		if (!Asset)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (Player->SupportsAssetClass(Asset->GetClass()) == EAnimAssetHandlerType::NotSupported)
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotSupported"),
				FString::Printf(TEXT("%s cannot play %s"), *Player->GetClass()->GetName(), *Asset->GetClass()->GetName()));
		}
		if (!_AnimBlueprintHandler::IsAnimationCompatible(AnimBP->TargetSkeleton, Asset, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	EAnimGroupRole::Type Role = Player->SyncGroup.GroupRole;
	EAnimSyncGroupScope Scope = Player->SyncGroup.GroupScope;
	if ((bHasRole && !_AnimBlueprintHandler::ParseGroupRole(RoleText, Role, Error))
		|| (bHasScope && !_AnimBlueprintHandler::ParseGroupScope(ScopeText, Scope, Error)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bAnimationChanged = bHasAnimation && Player->GetAnimationAsset() != Asset;
	const bool bGroupChanged = bHasGroup && Player->SyncGroup.GroupName != FName(*GroupText);
	const bool bRoleChanged = bHasRole && Player->SyncGroup.GroupRole != Role;
	const bool bScopeChanged = bHasScope && Player->SyncGroup.GroupScope != Scope;
	const bool bLoopChanged = bHasLoop && ((SequencePlayer && SequencePlayer->Node.bLoopAnimation != bLoop) || (BlendPlayer && BlendPlayer->Node.bLoop != bLoop) || (Evaluator && Evaluator->Node.bShouldLoop != bLoop));
	const bool bPlayRateChanged = bHasPlayRate && ((SequencePlayer && !FMath::IsNearlyEqual(static_cast<double>(SequencePlayer->Node.PlayRate), PlayRate)) || (BlendPlayer && !FMath::IsNearlyEqual(static_cast<double>(BlendPlayer->Node.PlayRate), PlayRate)));
	const bool bStartChanged = bHasStart && ((SequencePlayer && !FMath::IsNearlyEqual(static_cast<double>(SequencePlayer->Node.StartPosition), StartPosition)) || (Evaluator && !FMath::IsNearlyEqual(static_cast<double>(Evaluator->Node.StartPosition), StartPosition)));
	const bool bXChanged = bHasX && BlendPlayer && !FMath::IsNearlyEqual(static_cast<double>(BlendPlayer->Node.X), X);
	const bool bYChanged = bHasY && BlendPlayer && !FMath::IsNearlyEqual(static_cast<double>(BlendPlayer->Node.Y), Y);
	const bool bZChanged = bHasZ && BlendPlayer && !FMath::IsNearlyEqual(static_cast<double>(BlendPlayer->Node.Z), Z);
	const bool bExplicitChanged = bHasExplicit && Evaluator && !FMath::IsNearlyEqual(static_cast<double>(Evaluator->Node.ExplicitTime), ExplicitTime);
	const bool bTeleportChanged = bHasTeleport && Evaluator && Evaluator->Node.bTeleportToExplicitTime != bTeleport;
	const bool bSourceChanged = bHasSource && Aim && Aim->Node.SourceSocketName != FName(*SourceSocket);
	const bool bPivotChanged = bHasPivot && Aim && Aim->Node.PivotSocketName != FName(*PivotSocket);
	const bool bLookChanged = bHasLook && Aim && !Aim->Node.LookAtLocation.Equals(LookAt);
	const bool bAlphaChanged = bHasAlpha && Aim && !FMath::IsNearlyEqual(static_cast<double>(Aim->Node.Alpha), Alpha);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Player->NodeGuid.ToString());
	Payload->SetStringField(TEXT("class"), Player->GetClass()->GetName());
	Payload->SetStringField(TEXT("title"), Player->GetNodeTitle(ENodeTitleType::ListView).ToString());
	if (!bAnimationChanged && !bGroupChanged && !bRoleChanged && !bScopeChanged
		&& !bLoopChanged && !bPlayRateChanged && !bStartChanged && !bXChanged && !bYChanged && !bZChanged
		&& !bExplicitChanged && !bTeleportChanged && !bSourceChanged && !bPivotChanged && !bLookChanged && !bAlphaChanged)
	{
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Player->GetAnimationAsset()));
		Payload->SetStringField(TEXT("sync_group"), Player->SyncGroup.GroupName.ToString());
		Payload->SetStringField(TEXT("sync_role"), _AnimBlueprintHandler::GroupRoleToString(Player->SyncGroup.GroupRole));
		Payload->SetStringField(TEXT("sync_scope"), _AnimBlueprintHandler::GroupScopeToString(Player->SyncGroup.GroupScope));
		_AnimBlueprintHandler::AppendPlayback(Payload, Player);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Player->Modify();
	if (bAnimationChanged)
	{
		Player->SetAnimationAsset(Asset);
		if (Player->GetAnimationAsset() != Asset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The player did not accept this animation"));
		}
	}
	if (bGroupChanged)
	{
		Player->SyncGroup.GroupName = FName(*GroupText);
	}
	if (bRoleChanged)
	{
		Player->SyncGroup.GroupRole = Role;
	}
	if (bScopeChanged)
	{
		Player->SyncGroup.GroupScope = Scope;
	}
	if (bLoopChanged && SequencePlayer)
	{
		SequencePlayer->Node.bLoopAnimation = bLoop;
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("bLoopAnimation"), bLoop ? TEXT("true") : TEXT("false"));
	}
	if (bLoopChanged && BlendPlayer)
	{
		BlendPlayer->Node.bLoop = bLoop;
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("bLoop"), bLoop ? TEXT("true") : TEXT("false"));
	}
	if (bPlayRateChanged && SequencePlayer)
	{
		SequencePlayer->Node.PlayRate = static_cast<float>(PlayRate);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("PlayRate"), FString::SanitizeFloat(PlayRate));
	}
	if (bPlayRateChanged && BlendPlayer)
	{
		BlendPlayer->Node.PlayRate = static_cast<float>(PlayRate);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("PlayRate"), FString::SanitizeFloat(PlayRate));
	}
	if (bStartChanged && SequencePlayer)
	{
		SequencePlayer->Node.StartPosition = static_cast<float>(StartPosition);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("StartPosition"), FString::SanitizeFloat(StartPosition));
	}
	if (bStartChanged && Evaluator)
	{
		Evaluator->Node.StartPosition = static_cast<float>(StartPosition);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("StartPosition"), FString::SanitizeFloat(StartPosition));
	}
	if (bLoopChanged && Evaluator)
	{
		Evaluator->Node.bShouldLoop = bLoop;
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("bShouldLoop"), bLoop ? TEXT("true") : TEXT("false"));
	}
	if (bExplicitChanged)
	{
		Evaluator->Node.ExplicitTime = static_cast<float>(ExplicitTime);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("ExplicitTime"), FString::SanitizeFloat(ExplicitTime));
	}
	if (bTeleportChanged)
	{
		Evaluator->Node.bTeleportToExplicitTime = bTeleport;
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("bTeleportToExplicitTime"), bTeleport ? TEXT("true") : TEXT("false"));
	}
	if (bSourceChanged)
	{
		Aim->Node.SourceSocketName = FName(*SourceSocket);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("SourceSocketName"), SourceSocket);
	}
	if (bPivotChanged)
	{
		Aim->Node.PivotSocketName = FName(*PivotSocket);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("PivotSocketName"), PivotSocket);
	}
	if (bLookChanged)
	{
		Aim->Node.LookAtLocation = LookAt;
		_AnimBlueprintHandler::SetPropertyPin(
			Player,
			TEXT("LookAtLocation"),
			FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), LookAt.X, LookAt.Y, LookAt.Z));
	}
	if (bAlphaChanged)
	{
		Aim->Node.Alpha = static_cast<float>(Alpha);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("Alpha"), FString::SanitizeFloat(Alpha));
	}
	if (bXChanged)
	{
		BlendPlayer->Node.X = static_cast<float>(X);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("X"), FString::SanitizeFloat(X));
	}
	if (bYChanged)
	{
		BlendPlayer->Node.Y = static_cast<float>(Y);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("Y"), FString::SanitizeFloat(Y));
	}
	if (bZChanged)
	{
		BlendPlayer->Node.Z = static_cast<float>(Z);
		_AnimBlueprintHandler::SetPropertyPin(Player, TEXT("Z"), FString::SanitizeFloat(Z));
	}
	Player->ReconstructNode();
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);

	Payload->SetStringField(TEXT("title"), Player->GetNodeTitle(ENodeTitleType::ListView).ToString());
	Payload->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(Player->GetAnimationAsset()));
	Payload->SetStringField(TEXT("sync_group"), Player->SyncGroup.GroupName.ToString());
	Payload->SetStringField(TEXT("sync_role"), _AnimBlueprintHandler::GroupRoleToString(Player->SyncGroup.GroupRole));
	Payload->SetStringField(TEXT("sync_scope"), _AnimBlueprintHandler::GroupScopeToString(Player->SyncGroup.GroupScope));
	_AnimBlueprintHandler::AppendPlayback(Payload, Player);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetOverride(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FGuid Guid;
	const FString NodeText = FUnrealMCPUtils::GetStringParam(Params, TEXT("node"));
	if (!FGuid::Parse(NodeText, Guid))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("node must be a guid"));
	}
	bool bHasAnimation = false;
	FString AnimationPath;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("animation"), bHasAnimation, AnimationPath, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasAnimation)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation is required"));
	}

	_AnimBlueprintHandler::FFoundNode Found;
	if (!_AnimBlueprintHandler::FindNode(AnimBP, Guid, Found) || !Found.Node)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, NodeText, FString::Printf(TEXT("Node '%s' was not found"), *NodeText));
	}
	if (!Found.bInherited)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotInherited"), TEXT("This node is owned by the Anim Blueprint; use set_player"));
	}
	UAnimGraphNode_Base* AnimNode = Cast<UAnimGraphNode_Base>(Found.Node);
	UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(Found.Node);
	if (!AnimNode || (!Player && !AnimNode->GetAnimationAsset()) || (Player && !_AnimBlueprintHandler::CanAssign(Player)))
	{
		return FUnrealMCPResult::Error(TEXT("PlayerNotSupported"), TEXT("This node cannot be overridden"));
	}

	UAnimationAsset* Asset = nullptr;
	if (!AnimationPath.IsEmpty())
	{
		Asset = _AnimBlueprintHandler::LoadAnimation(AnimationPath, Code, Error);
		if (!Asset)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (AnimNode->SupportsAssetClass(Asset->GetClass()) == EAnimAssetHandlerType::NotSupported)
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotSupported"),
				FString::Printf(TEXT("%s cannot play %s"), *AnimNode->GetClass()->GetName(), *Asset->GetClass()->GetName()));
		}
		if (!_AnimBlueprintHandler::IsAnimationCompatible(AnimBP->TargetSkeleton, Asset, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	FAnimParentNodeAssetOverride* Higher = AnimBP->GetAssetOverrideForNode(Guid, true);
	const UAnimationAsset* Authored = AnimNode->GetAnimationAsset();
	const bool bRemove = !Asset || Asset == Authored || (Higher && Asset == Higher->NewAsset);
	FAnimParentNodeAssetOverride* Existing = AnimBP->ParentAssetOverrides.FindByPredicate(
		[&Guid](const FAnimParentNodeAssetOverride& Item)
		{
			return Item.ParentNodeGuid == Guid;
		});
	if ((bRemove && !Existing) || (!bRemove && Existing && Existing->NewAsset == Asset))
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetStringField(TEXT("node"), Guid.ToString());
		Payload->SetStringField(TEXT("animation"), _AnimBlueprintHandler::LocalOverridePath(AnimBP, Guid));
		Payload->SetBoolField(TEXT("removed"), false);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bRemove)
	{
		AnimBP->ParentAssetOverrides.RemoveAll([&Guid](const FAnimParentNodeAssetOverride& Item)
		{
			return Item.ParentNodeGuid == Guid;
		});
	}
	else if (Existing)
	{
		Existing->NewAsset = Asset;
	}
	else
	{
		FAnimParentNodeAssetOverride& Added = AnimBP->ParentAssetOverrides.AddDefaulted_GetRef();
		Added.ParentNodeGuid = Guid;
		Added.NewAsset = Asset;
	}

	FAnimParentNodeAssetOverride Applied(Guid, Asset);
	AnimBP->NotifyOverrideChange(Applied);
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Guid.ToString());
	Payload->SetStringField(TEXT("animation"), bRemove ? FString() : Asset->GetPathName());
	Payload->SetBoolField(TEXT("removed"), bRemove);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bHasThreaded = false;
	bool bHasWarn = false;
	bool bThreaded = false;
	bool bWarn = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("use_multi_threaded_animation_update"), bHasThreaded, bThreaded, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("warn_about_blueprint_usage"), bHasWarn, bWarn, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasThreaded && !bHasWarn)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one setting is required"));
	}

	const bool bThreadedChanged = bHasThreaded && AnimBP->bUseMultiThreadedAnimationUpdate != bThreaded;
	const bool bWarnChanged = bHasWarn && AnimBP->bWarnAboutBlueprintUsage != bWarn;
	if (!bThreadedChanged && !bWarnChanged)
	{
		return FUnrealMCPResult::Ok(_AnimBlueprintHandler::Describe(AnimBP));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bThreadedChanged)
	{
		AnimBP->bUseMultiThreadedAnimationUpdate = bThreaded;
	}
	if (bWarnChanged)
	{
		AnimBP->bWarnAboutBlueprintUsage = bWarn;
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::Describe(AnimBP), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetSlot(const TSharedPtr<FJsonObject>& Params) const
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
	UAnimGraphNode_Slot* Slot = Cast<UAnimGraphNode_Slot>(Found.Node);
	if (!Slot)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotSlot"), TEXT("Node is not a Slot"));
	}

	bool bHasSlot = false;
	bool bHasUpdate = false;
	FString SlotName;
	bool bAlwaysUpdate = false;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("slot"), bHasSlot, SlotName, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("always_update_source"), bHasUpdate, bAlwaysUpdate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasSlot && !bHasUpdate)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one slot field is required"));
	}
	if (bHasSlot && SlotName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("slot must not be empty"));
	}
	const bool bSlotChanged = bHasSlot && Slot->Node.SlotName != FName(*SlotName);
	const bool bUpdateChanged = bHasUpdate && Slot->Node.bAlwaysUpdateSourcePose != bAlwaysUpdate;
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Slot->NodeGuid.ToString());
	Payload->SetStringField(TEXT("slot"), Slot->Node.SlotName.ToString());
	Payload->SetBoolField(TEXT("always_update_source"), Slot->Node.bAlwaysUpdateSourcePose);
	if (!bSlotChanged && !bUpdateChanged)
	{
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Slot->Modify();
	if (bSlotChanged)
	{
		Slot->Node.SlotName = FName(*SlotName);
	}
	if (bUpdateChanged)
	{
		Slot->Node.bAlwaysUpdateSourcePose = bAlwaysUpdate;
	}
	Slot->ReconstructNode();
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	Payload->SetStringField(TEXT("slot"), Slot->Node.SlotName.ToString());
	Payload->SetBoolField(TEXT("always_update_source"), Slot->Node.bAlwaysUpdateSourcePose);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetLayer(const TSharedPtr<FJsonObject>& Params) const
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
	UAnimGraphNode_LinkedAnimLayer* Layer = Cast<UAnimGraphNode_LinkedAnimLayer>(Found.Node);
	UAnimGraphNode_LinkedAnimGraph* Linked = Cast<UAnimGraphNode_LinkedAnimGraph>(Found.Node);
	if (!Layer && !Linked)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotLayer"), TEXT("Node is not a linked animation node"));
	}

	bool bHasInterface = false;
	bool bHasLayer = false;
	bool bHasClass = false;
	bool bHasTag = false;
	bool bHasReceive = false;
	bool bHasPropagate = false;
	FString InterfacePath;
	FString LayerName;
	FString ClassPath;
	FString Tag;
	bool bReceive = false;
	bool bPropagate = false;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("interface"), bHasInterface, InterfacePath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("layer"), bHasLayer, LayerName, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("instance_class"), bHasClass, ClassPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("tag"), bHasTag, Tag, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("receive_notifies"), bHasReceive, bReceive, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("propagate_notifies"), bHasPropagate, bPropagate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!Layer && (bHasInterface || bHasLayer))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("interface and layer apply only to a linked anim layer"));
	}
	if (!bHasInterface && !bHasLayer && !bHasClass && !bHasTag && !bHasReceive && !bHasPropagate)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one layer field is required"));
	}

	UClass* InterfaceClass = nullptr;
	UClass* InstanceClass = nullptr;
	if (bHasInterface && !_AnimBlueprintHandler::ResolveAnimClass(InterfacePath, UAnimLayerInterface::StaticClass(), InterfaceClass, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bHasClass && !_AnimBlueprintHandler::ResolveAnimClass(ClassPath, UAnimInstance::StaticClass(), InstanceClass, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Layer && !_AnimBlueprintHandler::ValidateLinkedClass(AnimBP, bHasClass ? InstanceClass : nullptr, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FAnimNode_LinkedAnimGraph& Node = Layer ? static_cast<FAnimNode_LinkedAnimGraph&>(Layer->Node) : Linked->Node;
	const bool bInterfaceChanged = Layer && bHasInterface && Layer->Node.Interface.Get() != InterfaceClass;
	const bool bLayerChanged = Layer && bHasLayer && Layer->Node.Layer != FName(*LayerName);
	const bool bClassChanged = bHasClass && Node.InstanceClass.Get() != InstanceClass;
	const bool bTagChanged = bHasTag && Node.Tag != FName(*Tag);
	const bool bReceiveChanged = bHasReceive && (Node.bReceiveNotifiesFromLinkedInstances != 0) != bReceive;
	const bool bPropagateChanged = bHasPropagate && (Node.bPropagateNotifiesToLinkedInstances != 0) != bPropagate;
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Found.Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("kind"), Layer ? TEXT("linked_anim_layer") : TEXT("linked_anim_graph"));
	Payload->SetStringField(TEXT("instance_class"), Node.InstanceClass ? Node.InstanceClass->GetPathName() : FString());
	Payload->SetStringField(TEXT("tag"), Node.Tag.ToString());
	if (!Layer)
	{
		_AnimBlueprintHandler::AppendLinkedGraph(Payload, Node);
	}
	if (Layer)
	{
		Payload->SetStringField(TEXT("interface"), Layer->Node.Interface ? Layer->Node.Interface->GetPathName() : FString());
		Payload->SetStringField(TEXT("layer"), Layer->Node.Layer.ToString());
	}
	if (!bInterfaceChanged && !bLayerChanged && !bClassChanged && !bTagChanged && !bReceiveChanged && !bPropagateChanged)
	{
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Found.Node->Modify();
	if (bInterfaceChanged)
	{
		Layer->Node.Interface = InterfaceClass;
	}
	if (bLayerChanged)
	{
		Layer->Node.Layer = FName(*LayerName);
	}
	if (bClassChanged)
	{
		Node.InstanceClass = InstanceClass;
	}
	if (bTagChanged)
	{
		Node.Tag = FName(*Tag);
	}
	if (bReceiveChanged)
	{
		Node.bReceiveNotifiesFromLinkedInstances = bReceive;
	}
	if (bPropagateChanged)
	{
		Node.bPropagateNotifiesToLinkedInstances = bPropagate;
	}
	if (Layer && (bInterfaceChanged || bLayerChanged) && !Layer->InterfaceGuid.IsValid())
	{
		for (const FBPInterfaceDescription& InterfaceDesc : AnimBP->ImplementedInterfaces)
		{
			for (UEdGraph* InterfaceGraph : InterfaceDesc.Graphs)
			{
				if (InterfaceGraph && InterfaceGraph->GetFName() == Layer->Node.Layer)
				{
					Layer->InterfaceGuid = InterfaceGraph->InterfaceGuid;
					break;
				}
			}
			if (Layer->InterfaceGuid.IsValid())
			{
				break;
			}
		}
	}
	Found.Node->ReconstructNode();
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	Payload->SetStringField(TEXT("instance_class"), Node.InstanceClass ? Node.InstanceClass->GetPathName() : FString());
	Payload->SetStringField(TEXT("tag"), Node.Tag.ToString());
	if (!Layer)
	{
		_AnimBlueprintHandler::AppendLinkedGraph(Payload, Node);
	}
	if (Layer)
	{
		Payload->SetStringField(TEXT("interface"), Layer->Node.Interface ? Layer->Node.Interface->GetPathName() : FString());
		Payload->SetStringField(TEXT("layer"), Layer->Node.Layer.ToString());
	}
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetTransition(const TSharedPtr<FJsonObject>& Params) const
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
	UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Found.Node);
	if (!Transition)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotTransition"), TEXT("Node is not a transition"));
	}

	bool bHasDuration = false;
	bool bHasBlend = false;
	bool bHasLogic = false;
	bool bHasPriority = false;
	bool bHasBidirectional = false;
	bool bHasAutomatic = false;
	double Duration = 0.0;
	FString BlendText;
	FString LogicText;
	int32 Priority = 0;
	bool bBidirectional = false;
	bool bAutomatic = false;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("crossfade_duration"), bHasDuration, Duration, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("blend_mode"), bHasBlend, BlendText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("logic"), bHasLogic, LogicText, Error)
		|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("priority"), bHasPriority, Priority, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("bidirectional"), bHasBidirectional, bBidirectional, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("automatic"), bHasAutomatic, bAutomatic, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasDuration && !bHasBlend && !bHasLogic && !bHasPriority && !bHasBidirectional && !bHasAutomatic)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one transition field is required"));
	}
	if (bHasDuration && Duration < 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("crossfade_duration must be >= 0"));
	}
	EAlphaBlendOption BlendMode = Transition->BlendMode;
	ETransitionLogicType::Type Logic = Transition->LogicType;
	if ((bHasBlend && !FUnrealMCPUtils::ParseBlendOption(BlendText, BlendMode, Error))
		|| (bHasLogic && !_AnimBlueprintHandler::ParseLogic(LogicText, Logic, Error)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bDurationChanged = bHasDuration && !FMath::IsNearlyEqual(static_cast<double>(Transition->CrossfadeDuration), Duration);
	const bool bBlendChanged = bHasBlend && Transition->BlendMode != BlendMode;
	const bool bLogicChanged = bHasLogic && Transition->LogicType != Logic;
	const bool bPriorityChanged = bHasPriority && Transition->PriorityOrder != Priority;
	const bool bBidirectionalChanged = bHasBidirectional && Transition->Bidirectional != bBidirectional;
	const bool bAutomaticChanged = bHasAutomatic && Transition->bAutomaticRuleBasedOnSequencePlayerInState != bAutomatic;
	if (!bDurationChanged && !bBlendChanged && !bLogicChanged && !bPriorityChanged && !bBidirectionalChanged && !bAutomaticChanged)
	{
		TSharedPtr<FJsonObject> Unchanged = _AnimBlueprintHandler::TransitionToJson(Transition);
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Transition->Modify();
	if (bDurationChanged)
	{
		Transition->CrossfadeDuration = static_cast<float>(Duration);
		_AnimBlueprintHandler::NotifyProperty(Transition, TEXT("CrossfadeDuration"));
	}
	if (bBlendChanged)
	{
		Transition->BlendMode = BlendMode;
		_AnimBlueprintHandler::NotifyProperty(Transition, TEXT("BlendMode"));
	}
	if (bPriorityChanged)
	{
		Transition->PriorityOrder = Priority;
	}
	if (bBidirectionalChanged)
	{
		Transition->Bidirectional = bBidirectional;
	}
	if (bAutomaticChanged)
	{
		Transition->bAutomaticRuleBasedOnSequencePlayerInState = bAutomatic;
	}
	if (bLogicChanged)
	{
		Transition->LogicType = Logic;
		_AnimBlueprintHandler::NotifyProperty(Transition, TEXT("LogicType"));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::TransitionToJson(Transition), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddState(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimationStateMachineGraph* Machine = _AnimBlueprintHandler::FindOwnedStateMachine(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("state_machine")), Code, Error);
	if (!Machine)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	int32 X = 0;
	int32 Y = 0;
	if (!_AnimBlueprintHandler::ReadPosition(Params, X, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	return _AnimBlueprintHandler::AddNamedState<UAnimStateNode>(AnimBP, Machine, Params, Name, X, Y, Error);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddConduit(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimationStateMachineGraph* Machine = _AnimBlueprintHandler::FindOwnedStateMachine(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("state_machine")), Code, Error);
	if (!Machine)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	int32 X = 0;
	int32 Y = 0;
	if (!_AnimBlueprintHandler::ReadPosition(Params, X, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	return _AnimBlueprintHandler::AddNamedState<UAnimStateConduitNode>(AnimBP, Machine, Params, Name, X, Y, Error);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRenameState(const TSharedPtr<FJsonObject>& Params) const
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
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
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
	UAnimStateNodeBase* State = Cast<UAnimStateNodeBase>(Found.Node);
	if (!State || !_AnimBlueprintHandler::IsNamedState(State))
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotState"), TEXT("Node is not a state or conduit"));
	}
	if (State->GetStateName() == Name)
	{
		TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::StatePayload(State);
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}
	UAnimationStateMachineGraph* Machine = Cast<UAnimationStateMachineGraph>(State->GetGraph());
	if (Machine && _AnimBlueprintHandler::StateNameTaken(Machine, Name, State))
	{
		return FUnrealMCPResult::Error(TEXT("StateExists"), FString::Printf(TEXT("State '%s' already exists"), *Name));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	State->OnRenameNode(Name);
	if (State->GetStateName() != Name)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("State name '%s' was rejected"), *Name));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::StatePayload(State), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRemoveState(const TSharedPtr<FJsonObject>& Params) const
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
	if (Found.Node->IsA<UAnimStateEntryNode>())
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotDeletable"), TEXT("The entry node cannot be removed"));
	}
	UAnimStateNodeBase* State = Cast<UAnimStateNodeBase>(Found.Node);
	if (!State || !_AnimBlueprintHandler::IsNamedState(State))
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotState"), TEXT("Node is not a state or conduit"));
	}
	TArray<UAnimStateTransitionNode*> Transitions;
	_AnimBlueprintHandler::CollectLinkedTransitions(State, Transitions);
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString RemovedName = State->GetStateName();
	for (UAnimStateTransitionNode* Transition : Transitions)
	{
		FBlueprintEditorUtils::RemoveNode(AnimBP, Transition, true);
	}
	FBlueprintEditorUtils::RemoveNode(AnimBP, State, true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Guid.ToString());
	Payload->SetStringField(TEXT("name"), RemovedName);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddTransition(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimationStateMachineGraph* Machine = _AnimBlueprintHandler::FindOwnedStateMachine(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("state_machine")), Code, Error);
	if (!Machine)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString FromName = FUnrealMCPUtils::GetStringParam(Params, TEXT("from"));
	const FString ToName = FUnrealMCPUtils::GetStringParam(Params, TEXT("to"));
	if (FromName.IsEmpty() || ToName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("from and to are required"));
	}
	bool bFromAmbiguous = false;
	bool bToAmbiguous = false;
	UAnimStateNodeBase* From = _AnimBlueprintHandler::FindNamedState(Machine, FromName, bFromAmbiguous);
	UAnimStateNodeBase* To = _AnimBlueprintHandler::FindNamedState(Machine, ToName, bToAmbiguous);
	if (bFromAmbiguous || bToAmbiguous)
	{
		return FUnrealMCPResult::Error(TEXT("StateAmbiguous"), TEXT("More than one state has that name"));
	}
	if (!From || !To)
	{
		const FString MissingState = !From ? FromName : ToName;
		TArray<FString> StateCandidates;
		_AnimBlueprintHandler::CollectStateNames(Machine, StateCandidates);
		return FUnrealMCPResult::Error(
			TEXT("StateNotFound"),
			FString::Printf(TEXT("State '%s' was not found"), *MissingState),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("state"),
				MissingState,
				FUnrealMCPUtils::SuggestNameMatches(StateCandidates, MissingState, 5)));
	}
	if (From == To)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("A transition cannot target the same state"));
	}
	UEdGraphPin* FromPin = From->GetOutputPin();
	UEdGraphPin* ToPin = To->GetInputPin();
	if (!FromPin || !ToPin)
	{
		return _AnimBlueprintHandler::PinNotFoundError(
			From, FString(), TEXT("State pins were not found"));
	}
	const UEdGraphSchema* Schema = Machine->GetSchema();
	const FPinConnectionResponse Response = Schema->CanCreateConnection(FromPin, ToPin);
	if (Response.Response == CONNECT_RESPONSE_DISALLOW)
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionRejected"), Response.Message.ToString());
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	TSet<FGuid> Before;
	for (UEdGraphNode* Node : Machine->Nodes)
	{
		if (UAnimStateTransitionNode* Existing = Cast<UAnimStateTransitionNode>(Node))
		{
			Before.Add(Existing->NodeGuid);
		}
	}
	if (!Schema->TryCreateConnection(FromPin, ToPin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to create the transition"));
	}
	UAnimStateTransitionNode* Created = nullptr;
	for (UEdGraphNode* Node : Machine->Nodes)
	{
		if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
		{
			if (!Before.Contains(Transition->NodeGuid))
			{
				Created = Transition;
				break;
			}
		}
	}
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to create the transition"));
	}
	return _AnimBlueprintHandler::Finish(AnimBP, Params, _AnimBlueprintHandler::TransitionToJson(Created), false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleRemoveTransition(const TSharedPtr<FJsonObject>& Params) const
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
	UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Found.Node);
	if (!Transition)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotTransition"), TEXT("Node is not a transition"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FBlueprintEditorUtils::RemoveNode(AnimBP, Transition, true);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Guid.ToString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetEntry(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UAnimationStateMachineGraph* Machine = _AnimBlueprintHandler::FindOwnedStateMachine(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("state_machine")), Code, Error);
	if (!Machine)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString StateName = FUnrealMCPUtils::GetStringParam(Params, TEXT("state"));
	if (StateName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("state is required"));
	}
	bool bAmbiguous = false;
	UAnimStateNodeBase* State = _AnimBlueprintHandler::FindNamedState(Machine, StateName, bAmbiguous);
	if (bAmbiguous)
	{
		return FUnrealMCPResult::Error(TEXT("StateAmbiguous"), TEXT("More than one state has that name"));
	}
	if (!State)
	{
		TArray<FString> StateCandidates;
		_AnimBlueprintHandler::CollectStateNames(Machine, StateCandidates);
		return FUnrealMCPResult::Error(
			TEXT("StateNotFound"),
			FString::Printf(TEXT("State '%s' was not found"), *StateName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("state"),
				StateName,
				FUnrealMCPUtils::SuggestNameMatches(StateCandidates, StateName, 5)));
	}
	if (!Machine->EntryNode)
	{
		return _AnimBlueprintHandler::NodeNotFoundError(
			AnimBP, FString(), TEXT("State machine has no entry node"));
	}
	UEdGraphPin* EntryPin = Machine->EntryNode->FindPin(TEXT("Entry"));
	UEdGraphPin* StatePin = State->GetInputPin();
	if (!EntryPin || !StatePin)
	{
		return _AnimBlueprintHandler::PinNotFoundError(
			Machine->EntryNode, TEXT("Entry"), TEXT("Entry pins were not found"));
	}
	if (_AnimBlueprintHandler::PinsLinked(EntryPin, StatePin))
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Payload->SetStringField(TEXT("state_machine"), Machine->GetName());
		Payload->SetStringField(TEXT("state"), State->GetStateName());
		return FUnrealMCPResult::Ok(Payload);
	}
	const UEdGraphSchema* Schema = Machine->GetSchema();
	const FPinConnectionResponse Response = Schema->CanCreateConnection(EntryPin, StatePin);
	if (Response.Response == CONNECT_RESPONSE_DISALLOW)
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionRejected"), Response.Message.ToString());
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Schema->TryCreateConnection(EntryPin, StatePin))
	{
		return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to set the entry state"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("state_machine"), Machine->GetName());
	Payload->SetStringField(TEXT("state"), State->GetStateName());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleListNodes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Details;
	UEdGraph* Graph = _AnimBlueprintHandler::FindListedGraph(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Code, Error, &Details);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(Code, Error, Details);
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
	for (UEdGraphNode* Node : Graph->Nodes)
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
	static const TArray<FString> NodeFields = {
		TEXT("guid"),
		TEXT("class"),
		TEXT("title"),
		TEXT("x"),
		TEXT("y"),
		TEXT("pins"),
		TEXT("optional_pins"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (Params.IsValid() && Params->HasField(TEXT("node_fields")))
	{
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("node_fields"), NodeFields, Fields, FieldsError))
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
	const int32 Count = Limit > 0 ? FMath::Min(Limit, ValidNodes.Num() - Offset) : ValidNodes.Num() - Offset;
	const bool bScanTruncated = !Stopped.IsEmpty();

	TArray<TSharedPtr<FJsonValue>> Nodes;
	for (int32 Index = Offset; Index < Offset + Count; ++Index)
	{
		Nodes.Add(MakeShared<FJsonValueObject>(_AnimBlueprintHandler::NodeToJson(ValidNodes[Index], &Fields)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), AnimBP->GetPathName());
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	Payload->SetArrayField(TEXT("nodes"), Nodes);
	Payload->SetNumberField(TEXT("total"), ValidNodes.Num());
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Nodes.Num());
	Payload->SetBoolField(TEXT("truncated"), Offset + Count < ValidNodes.Num() || bScanTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetNumberField(TEXT("scanned_nodes"), Scanned);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleAddNode(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UAnimBlueprint* AnimBP = _AnimBlueprintHandler::Load(Params, Code, Error);
	if (!AnimBP)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Details;
	UEdGraph* Graph = _AnimBlueprintHandler::FindPoseGraph(
		AnimBP, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Code, Error, &Details);
	if (!Graph)
	{
		return FUnrealMCPResult::Error(Code, Error, Details);
	}
	const FString NodeClass = FUnrealMCPUtils::GetStringParam(Params, TEXT("node_class")).ToLower();
	if (NodeClass.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("node_class is required"));
	}
	int32 X = 0;
	int32 Y = 0;
	if (!_AnimBlueprintHandler::ReadPosition(Params, X, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHasAnimation = false;
	FString AnimationPath;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("animation"), bHasAnimation, AnimationPath, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHasCacheName = false;
	FString CacheName;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("cache_name"), bHasCacheName, CacheName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHasInstanceClass = false;
	bool bHasTag = false;
	bool bHasInterface = false;
	bool bHasLayer = false;
	bool bHasEnum = false;
	FString InstanceClassPath;
	FString Tag;
	FString InterfacePath;
	FString LayerName;
	FString EnumPath;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("instance_class"), bHasInstanceClass, InstanceClassPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("tag"), bHasTag, Tag, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("interface"), bHasInterface, InterfacePath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("layer"), bHasLayer, LayerName, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("enum"), bHasEnum, EnumPath, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bSaveCache = NodeClass == TEXT("save_cached_pose");
	const bool bUseCache = NodeClass == TEXT("use_cached_pose");
	const bool bLinkedGraph = NodeClass == TEXT("linked_anim_graph");
	const bool bLinkedLayer = NodeClass == TEXT("linked_anim_layer");
	const bool bBlendByEnum = NodeClass == TEXT("blend_by_enum");
	if (bHasAnimation && !_AnimBlueprintHandler::IsPlayerClass(NodeClass))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation is only valid for an asset player node"));
	}
	if (bHasCacheName && !bSaveCache && !bUseCache)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("cache_name is only valid for cached pose nodes"));
	}
	if (bUseCache && (!bHasCacheName || CacheName.IsEmpty()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("cache_name is required"));
	}
	if (bSaveCache && bHasCacheName && CacheName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("cache_name must not be empty"));
	}
	if ((bHasInstanceClass || bHasTag) && !bLinkedGraph && !bLinkedLayer)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("instance_class and tag are only valid for a linked anim graph or linked anim layer"));
	}
	if ((bHasInterface || bHasLayer) && !bLinkedLayer)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("interface and layer are only valid for linked_anim_layer"));
	}
	if (bHasEnum && !bBlendByEnum)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enum is only valid for blend_by_enum"));
	}
	if (bBlendByEnum && (!bHasEnum || EnumPath.IsEmpty()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enum is required"));
	}
	if (bHasLayer && LayerName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer must not be empty"));
	}
	UClass* LinkedClass = nullptr;
	if (bHasInstanceClass && !_AnimBlueprintHandler::ResolveAnimClass(InstanceClassPath, UAnimInstance::StaticClass(), LinkedClass, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if ((bLinkedGraph || bLinkedLayer) && !_AnimBlueprintHandler::ValidateLinkedClass(AnimBP, LinkedClass, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	UClass* InterfaceClass = nullptr;
	if (bHasInterface && !InterfacePath.IsEmpty()
		&& !_AnimBlueprintHandler::ResolveAnimClass(InterfacePath, UAnimLayerInterface::StaticClass(), InterfaceClass, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bHasLayer && !_AnimBlueprintHandler::LayerExists(AnimBP, InterfaceClass, FName(*LayerName)))
	{
		TArray<FString> LayerCandidates;
		_AnimBlueprintHandler::CollectLayerNames(AnimBP, InterfaceClass, LayerCandidates);
		return FUnrealMCPResult::Error(
			TEXT("LayerNotFound"),
			FString::Printf(TEXT("Layer '%s' was not found"), *LayerName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("layer"),
				LayerName,
				FUnrealMCPUtils::SuggestNameMatches(LayerCandidates, LayerName, 5)));
	}
	UEnum* BoundEnum = nullptr;
	if (bBlendByEnum)
	{
		BoundEnum = _AnimBlueprintHandler::LoadEnum(EnumPath, Code, Error);
		if (!BoundEnum)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	UAnimationAsset* Asset = nullptr;
	UClass* PlayerClass = _AnimBlueprintHandler::PlayerNodeClass(NodeClass);
	if (NodeClass != TEXT("sequence_player")
		&& NodeClass != TEXT("blendspace_player")
		&& NodeClass != TEXT("slot")
		&& NodeClass != TEXT("state_machine")
		&& NodeClass != TEXT("blend_by_bool")
		&& NodeClass != TEXT("two_way_blend")
		&& NodeClass != TEXT("apply_additive")
		&& NodeClass != TEXT("two_bone_ik")
		&& NodeClass != TEXT("modify_bone")
		&& NodeClass != TEXT("linked_anim_graph")
		&& NodeClass != TEXT("linked_anim_layer")
		&& NodeClass != TEXT("local_to_component")
		&& NodeClass != TEXT("component_to_local")
		&& NodeClass != TEXT("blend_by_int")
		&& NodeClass != TEXT("blend_by_enum")
		&& NodeClass != TEXT("layered_bone_blend")
		&& NodeClass != TEXT("inertialization")
		&& NodeClass != TEXT("sequence_evaluator")
		&& NodeClass != TEXT("aim_offset")
		&& NodeClass != TEXT("rotation_offset")
		&& !bSaveCache
		&& !bUseCache)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Unknown node_class '%s'"), *NodeClass));
	}
	if (bHasAnimation)
	{
		Asset = _AnimBlueprintHandler::LoadAnimation(AnimationPath, Code, Error);
		if (!Asset)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (!PlayerClass || !SupportNodeClassForAsset(Asset->GetClass(), PlayerClass))
		{
			return FUnrealMCPResult::Error(
				TEXT("AssetNotSupported"),
				FString::Printf(TEXT("%s cannot play %s"), *NodeClass, *Asset->GetClass()->GetName()));
		}
		if (!_AnimBlueprintHandler::IsAnimationCompatible(AnimBP->TargetSkeleton, Asset, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UEdGraphNode* Node = _AnimBlueprintHandler::PlaceAnimNode(Graph, NodeClass, X, Y);
	if (!Node)
	{
		return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to create node"));
	}
	if (Asset)
	{
		UAnimGraphNode_AssetPlayerBase* Player = Cast<UAnimGraphNode_AssetPlayerBase>(Node);
		if (!Player)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The player did not accept this animation"));
		}
		Player->SetAnimationAsset(Asset);
		if (Player->GetAnimationAsset() != Asset)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The player did not accept this animation"));
		}
	}
	if (bSaveCache && bHasCacheName)
	{
		if (UAnimGraphNode_SaveCachedPose* Save = Cast<UAnimGraphNode_SaveCachedPose>(Node))
		{
			Save->OnRenameNode(CacheName);
		}
	}
	if (bUseCache)
	{
		TArray<UAnimGraphNode_SaveCachedPose*> Saves;
		_AnimBlueprintHandler::CollectSavePoses(AnimBP, CacheName, Saves);
		UAnimGraphNode_UseCachedPose* Use = Cast<UAnimGraphNode_UseCachedPose>(Node);
		if (!Use || Saves.Num() == 0)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			TArray<FString> Candidates;
			_AnimBlueprintHandler::CollectSavePoseNames(AnimBP, Candidates);
			return FUnrealMCPUtils::NotFoundError(
				TEXT("CacheNotFound"),
				TEXT("cached_pose"),
				CacheName,
				FString::Printf(TEXT("Cached pose '%s' was not found"), *CacheName),
				Candidates);
		}
		if (Saves.Num() > 1)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			return FUnrealMCPResult::Error(TEXT("CacheAmbiguous"), FString::Printf(TEXT("More than one cached pose is named '%s'"), *CacheName));
		}
		Use->SaveCachedPoseNode = Saves[0];
	}
	if (UAnimGraphNode_LinkedAnimLayer* LayerSetup = Cast<UAnimGraphNode_LinkedAnimLayer>(Node))
	{
		if (bHasInterface && !InterfacePath.IsEmpty())
		{
			LayerSetup->Node.Interface = InterfaceClass;
		}
		if (bHasLayer)
		{
			LayerSetup->Node.Layer = FName(*LayerName);
		}
		if (bHasInstanceClass)
		{
			LayerSetup->Node.InstanceClass = LinkedClass;
		}
		if (bHasTag)
		{
			LayerSetup->Node.Tag = FName(*Tag);
		}
		_AnimBlueprintHandler::RefreshLayerGuid(AnimBP, LayerSetup);
		LayerSetup->ReconstructNode();
	}
	else if (UAnimGraphNode_LinkedAnimGraph* LinkedSetup = Cast<UAnimGraphNode_LinkedAnimGraph>(Node))
	{
		if (bHasInstanceClass)
		{
			LinkedSetup->Node.InstanceClass = LinkedClass;
		}
		if (bHasTag)
		{
			LinkedSetup->Node.Tag = FName(*Tag);
		}
		LinkedSetup->ReconstructNode();
	}
	if (UAnimGraphNode_BlendListByEnum* EnumNode = Cast<UAnimGraphNode_BlendListByEnum>(Node))
	{
		if (!_AnimBlueprintHandler::BindEnumPoses(EnumNode, BoundEnum, Code, Error))
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Node, true);
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = _AnimBlueprintHandler::NodeToJson(Node);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	if (UAnimGraphNode_StateMachineBase* MachineNode = Cast<UAnimGraphNode_StateMachineBase>(Node))
	{
		Payload->SetStringField(
			TEXT("state_machine"),
			MachineNode->EditorStateMachineGraph ? MachineNode->EditorStateMachineGraph->GetName() : FString());
	}
	if (Asset)
	{
		Payload->SetStringField(TEXT("animation"), Asset->GetPathName());
	}
	if (UAnimGraphNode_SaveCachedPose* Save = Cast<UAnimGraphNode_SaveCachedPose>(Node))
	{
		Payload->SetStringField(TEXT("cache_name"), Save->CacheName);
	}
	if (UAnimGraphNode_UseCachedPose* Use = Cast<UAnimGraphNode_UseCachedPose>(Node))
	{
		Payload->SetStringField(TEXT("cache_name"), Use->SaveCachedPoseNode.IsValid() ? Use->SaveCachedPoseNode->CacheName : CacheName);
	}
	if (UAnimGraphNode_LinkedAnimLayer* LayerNode = Cast<UAnimGraphNode_LinkedAnimLayer>(Node))
	{
		Payload->SetStringField(TEXT("interface"), LayerNode->Node.Interface ? LayerNode->Node.Interface->GetPathName() : FString());
		Payload->SetStringField(TEXT("layer"), LayerNode->Node.Layer.ToString());
		Payload->SetStringField(TEXT("instance_class"), LayerNode->Node.InstanceClass ? LayerNode->Node.InstanceClass->GetPathName() : FString());
		Payload->SetStringField(TEXT("tag"), LayerNode->Node.Tag.ToString());
	}
	else if (UAnimGraphNode_LinkedAnimGraph* Linked = Cast<UAnimGraphNode_LinkedAnimGraph>(Node))
	{
		_AnimBlueprintHandler::AppendLinkedGraph(Payload, Linked->Node);
		Payload->SetStringField(TEXT("instance_class"), Linked->Node.InstanceClass ? Linked->Node.InstanceClass->GetPathName() : FString());
		Payload->SetStringField(TEXT("tag"), Linked->Node.Tag.ToString());
	}
	if (BoundEnum)
	{
		Payload->SetStringField(TEXT("enum"), BoundEnum->GetPathName());
	}
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetPin(const TSharedPtr<FJsonObject>& Params) const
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
	bool bHasValue = false;
	FString Value;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("value"), bHasValue, Value, Error) || !bHasValue)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("value is required") : Error);
	}
	const FString PinName = FUnrealMCPUtils::GetStringParam(Params, TEXT("pin"));
	TArray<UEdGraphPin*> Matches;
	for (UEdGraphPin* Pin : Found.Node->Pins)
	{
		if (Pin && !Pin->bHidden && !Pin->bOrphanedPin && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
		{
			Matches.Add(Pin);
		}
	}
	if (Matches.Num() == 0)
	{
		return _AnimBlueprintHandler::PinNotFoundError(
			Found.Node, PinName, FString::Printf(TEXT("Pin '%s' was not found"), *PinName));
	}
	if (Matches.Num() > 1)
	{
		return FUnrealMCPResult::Error(TEXT("PinAmbiguous"), FString::Printf(TEXT("More than one pin is named '%s'"), *PinName));
	}
	UEdGraphPin* Pin = Matches[0];
	if (Pin->LinkedTo.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("PinConnected"), TEXT("The pin is already connected"));
	}
	if (Pin->GetDefaultAsString() == Value)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("node"), Found.Node->NodeGuid.ToString());
		Unchanged->SetStringField(TEXT("pin"), Pin->GetName());
		Unchanged->SetStringField(TEXT("value"), Value);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	const UEdGraphSchema* Schema = Found.Node->GetSchema();
	if (!Schema)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("The graph has no schema"));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	const FString Previous = Pin->GetDefaultAsString();
	Schema->TrySetDefaultValue(*Pin, Value);
	if (Pin->GetDefaultAsString() == Previous)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("The pin did not accept this default value"));
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("node"), Found.Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("pin"), Pin->GetName());
	Payload->SetStringField(TEXT("value"), Pin->GetDefaultAsString());
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}

FUnrealMCPResult FUnrealMCPAnimBlueprintHandler::HandleSetState(const TSharedPtr<FJsonObject>& Params) const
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
	UAnimStateNode* State = Cast<UAnimStateNode>(Found.Node);
	if (!State)
	{
		return FUnrealMCPResult::Error(TEXT("NodeNotState"), TEXT("Node is not a state"));
	}
	bool bHasType = false;
	bool bHasAnimation = false;
	bool bHasEntered = false;
	bool bHasLeft = false;
	bool bHasFullyBlended = false;
	bool bHasReset = false;
	FString TypeText;
	FString AnimationPath;
	FString Entered;
	FString Left;
	FString FullyBlended;
	bool bReset = false;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("type"), bHasType, TypeText, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("animation"), bHasAnimation, AnimationPath, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("entered"), bHasEntered, Entered, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("left"), bHasLeft, Left, Error)
		|| !FUnrealMCPUtils::TryReadPresentString(Params, TEXT("fully_blended"), bHasFullyBlended, FullyBlended, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("always_reset"), bHasReset, bReset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasType && !bHasAnimation && !bHasEntered && !bHasLeft && !bHasFullyBlended && !bHasReset)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one state field is required"));
	}
	EAnimStateType NewType = State->StateType;
	if (bHasType)
	{
		const FString Key = TypeText.ToLower();
		if (Key == TEXT("single_animation"))
		{
			NewType = AST_SingleAnimation;
		}
		else if (Key == TEXT("blend_graph"))
		{
			NewType = AST_BlendGraph;
		}
		else
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Unknown type '%s'"), *TypeText));
		}
	}
	UAnimationAsset* AnimationAsset = nullptr;
	UAnimGraphNode_AssetPlayerBase* LinkedPlayer = nullptr;
	UEdGraphPin* Sink = nullptr;
	if (bHasAnimation)
	{
		AnimationAsset = _AnimBlueprintHandler::LoadAnimation(AnimationPath, Code, Error);
		if (!AnimationAsset)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (!Cast<UAnimSequence>(AnimationAsset) && !Cast<UAnimComposite>(AnimationAsset))
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("animation must be an AnimSequence or AnimComposite"));
		}
		if (!_AnimBlueprintHandler::IsAnimationCompatible(AnimBP->TargetSkeleton, AnimationAsset, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Sink = State->GetPoseSinkPinInsideState();
		if (!Sink)
		{
			return _AnimBlueprintHandler::PinNotFoundError(
				State, FString(), TEXT("The state result pin was not found"));
		}
		if (Sink->LinkedTo.Num() > 0)
		{
			UEdGraphNode* Source = Sink->LinkedTo[0] ? Sink->LinkedTo[0]->GetOwningNode() : nullptr;
			LinkedPlayer = Cast<UAnimGraphNode_AssetPlayerBase>(Source);
			if (!LinkedPlayer || !_AnimBlueprintHandler::CanAssign(LinkedPlayer))
			{
				return FUnrealMCPResult::Error(TEXT("StateOccupied"), TEXT("The state result is connected to another node"));
			}
			if (LinkedPlayer->SupportsAssetClass(AnimationAsset->GetClass()) == EAnimAssetHandlerType::NotSupported)
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The connected player cannot use this animation"));
			}
		}
	}
	const bool bTypeChanged = bHasType && State->StateType != NewType;
	const bool bSpawnPlayer = bHasAnimation && LinkedPlayer == nullptr;
	const bool bAnimationChanged = bHasAnimation && (bSpawnPlayer || LinkedPlayer->GetAnimationAsset() != AnimationAsset);
	const bool bEnteredChanged = bHasEntered && State->StateEntered.NotifyName != FName(*Entered);
	const bool bLeftChanged = bHasLeft && State->StateLeft.NotifyName != FName(*Left);
	const bool bFullyChanged = bHasFullyBlended && State->StateFullyBlended.NotifyName != FName(*FullyBlended);
	const bool bResetChanged = bHasReset && State->bAlwaysResetOnEntry != bReset;
	if (!bTypeChanged && !bAnimationChanged && !bEnteredChanged && !bLeftChanged && !bFullyChanged && !bResetChanged)
	{
		TSharedPtr<FJsonObject> Unchanged = MakeShared<FJsonObject>();
		Unchanged->SetStringField(TEXT("path"), AnimBP->GetPathName());
		Unchanged->SetStringField(TEXT("guid"), State->NodeGuid.ToString());
		Unchanged->SetStringField(TEXT("name"), State->GetStateName());
		Unchanged->SetStringField(TEXT("type"), State->StateType == AST_BlendGraph ? TEXT("blend_graph") : TEXT("single_animation"));
		Unchanged->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(LinkedPlayer ? LinkedPlayer->GetAnimationAsset() : nullptr));
		Unchanged->SetStringField(TEXT("entered"), State->StateEntered.NotifyName.ToString());
		Unchanged->SetStringField(TEXT("left"), State->StateLeft.NotifyName.ToString());
		Unchanged->SetStringField(TEXT("fully_blended"), State->StateFullyBlended.NotifyName.ToString());
		Unchanged->SetBoolField(TEXT("always_reset"), State->bAlwaysResetOnEntry);
		return FUnrealMCPResult::Ok(Unchanged);
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(AnimBP, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	State->Modify();
	if (bTypeChanged)
	{
		State->StateType = NewType;
	}
	auto ApplyNotify = [](FAnimNotifyEvent& Event, const FString& Name)
	{
		if (Name.IsEmpty())
		{
			Event = FAnimNotifyEvent();
		}
		else
		{
			Event.NotifyName = FName(*Name);
			Event.Notify = nullptr;
		}
	};
	if (bEnteredChanged)
	{
		ApplyNotify(State->StateEntered, Entered);
	}
	if (bLeftChanged)
	{
		ApplyNotify(State->StateLeft, Left);
	}
	if (bFullyChanged)
	{
		ApplyNotify(State->StateFullyBlended, FullyBlended);
	}
	if (bResetChanged)
	{
		State->bAlwaysResetOnEntry = bReset;
	}
	if (bAnimationChanged && LinkedPlayer)
	{
		LinkedPlayer->Modify();
		LinkedPlayer->SetAnimationAsset(AnimationAsset);
		if (LinkedPlayer->GetAnimationAsset() != AnimationAsset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The connected player did not accept this animation"));
		}
	}
	else if (bSpawnPlayer)
	{
		UEdGraph* StateGraph = State->GetBoundGraph();
		if (!StateGraph)
		{
			return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("The state has no graph"));
		}
		UAnimGraphNode_SequencePlayer* Player = _AnimBlueprintHandler::PlaceNode<UAnimGraphNode_SequencePlayer>(StateGraph, -300, 0);
		if (!Player)
		{
			return FUnrealMCPResult::Error(TEXT("AddNodeFailed"), TEXT("Failed to create the sequence player"));
		}
		Player->SetAnimationAsset(AnimationAsset);
		if (Player->GetAnimationAsset() != AnimationAsset)
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Player, true);
			return FUnrealMCPResult::Error(TEXT("AssetNotSupported"), TEXT("The sequence player did not accept this animation"));
		}
		UEdGraphPin* PosePin = nullptr;
		for (UEdGraphPin* Pin : Player->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output && Pin->GetName().Equals(TEXT("Pose"), ESearchCase::IgnoreCase))
			{
				PosePin = Pin;
				break;
			}
		}
		const UEdGraphSchema* Schema = StateGraph ? StateGraph->GetSchema() : nullptr;
		if (!PosePin || !Schema || !Schema->TryCreateConnection(PosePin, Sink))
		{
			FBlueprintEditorUtils::RemoveNode(AnimBP, Player, true);
			return FUnrealMCPResult::Error(TEXT("ConnectionFailed"), TEXT("Failed to connect the sequence player to the state result"));
		}
		LinkedPlayer = Player;
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBP);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), State->NodeGuid.ToString());
	Payload->SetStringField(TEXT("name"), State->GetStateName());
	Payload->SetStringField(TEXT("type"), State->StateType == AST_BlendGraph ? TEXT("blend_graph") : TEXT("single_animation"));
	Payload->SetStringField(TEXT("animation"), FUnrealMCPUtils::AssetPathOrEmpty(LinkedPlayer ? LinkedPlayer->GetAnimationAsset() : nullptr));
	Payload->SetStringField(TEXT("entered"), State->StateEntered.NotifyName.ToString());
	Payload->SetStringField(TEXT("left"), State->StateLeft.NotifyName.ToString());
	Payload->SetStringField(TEXT("fully_blended"), State->StateFullyBlended.NotifyName.ToString());
	Payload->SetBoolField(TEXT("always_reset"), State->bAlwaysResetOnEntry);
	return _AnimBlueprintHandler::Finish(AnimBP, Params, Payload, false, true);
}
