// Methods split out of UnrealMCPLevelHandler.cpp as an independent translation unit.
#include "Handlers/Levels/UnrealMCPLevelHandler.h"

#include "Builders/CubeBuilder.h"
#include "Components/DecalComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/BlockingVolume.h"
#include "Engine/HLODProxy.h"
#include "Engine/LODActor.h"
#include "Engine/LevelBounds.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/TriggerVolume.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CameraBlockingVolume.h"
#include "HierarchicalLODUtilitiesModule.h"
#include "IHierarchicalLODUtilities.h"
#include "Landscape.h"
#include "LandscapeEdit.h"
#include "LandscapeGrassType.h"
#include "LandscapeInfo.h"
#include "LandscapeProxy.h"
#include "LandscapeSplineControlPoint.h"
#include "LandscapeSplineSegment.h"
#include "LandscapeSplinesComponent.h"
#include "Engine/BookMark.h"
#include "Engine/LevelStreamingVolume.h"
#include "Engine/MeshMerging.h"
#include "MeshMergeModule.h"
#include "Lightmass/LightmassImportanceVolume.h"
#include "Materials/MaterialExpressionLandscapeGrassOutput.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "FoliageType.h"
#include "InstancedFoliage.h"
#include "InstancedFoliageActor.h"
#include "Layers/Layer.h"
#include "Layers/LayersSubsystem.h"
#include "LightingBuildOptions.h"
#include "UnrealEdGlobals.h"
#include "Components/SceneComponent.h"
#include "ActorEditorUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/UnrealEdTypes.h"
#include "Editor/UnrealEdEngine.h"
#include "EditorBuildUtils.h"
#include "EditorLevelUtils.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Engine/LevelStreamingAlwaysLoaded.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "Engine/WorldComposition.h"
#include "ActorGroupingUtils.h"
#include "CollisionQueryParams.h"
#include "Engine/Blueprint.h"
#include "Editor/GroupActor.h"
#include "FileHelpers.h"
#include "NavigationData.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet2/ComponentEditorUtils.h"
#include "LevelEditorViewport.h"
#include "LevelUtils.h"
#include "ScopedTransaction.h"
#include "UnrealEdGlobals.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Levels/UnrealMCPLevelHandlerShared.h"

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetSelection(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const TArray<AActor*> Selected = _LevelHandler::SelectedActors();
	const bool bPieSelection = Selected.Num() > 0 && Selected[0] && Selected[0]->GetWorld() && Selected[0]->GetWorld()->IsPlayInEditor();
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 0, _LevelHandler::GMaxSelectActors, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _LevelHandler::ActorFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<AActor*> Ordered = Selected;
	Ordered.Sort([](const AActor& Left, const AActor& Right)
	{
		return Left.GetName().Compare(Right.GetName()) < 0;
	});
	const int32 Start = FMath::Min(Offset, Ordered.Num());
	const int32 End = Limit > 0 ? FMath::Min(Ordered.Num(), Start + Limit) : Ordered.Num();
	TArray<TSharedPtr<FJsonValue>> Actors;
	Actors.Reserve(End - Start);
	for (int32 Index = Start; Index < End; ++Index)
	{
		Actors.Add(MakeShareable(new FJsonValueObject(_LevelHandler::ActorToJson(Ordered[Index], &Fields))));
	}

	const bool bIncludeComponents =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_components"), false);
	TArray<TSharedPtr<FJsonValue>> ComponentRows;
	int32 ComponentTotal = 0;
	int32 ComponentStart = 0;
	int32 ComponentLimit = 0;
	int32 ComponentEnd = 0;
	if (bIncludeComponents)
	{
		int32 ComponentOffset = 0;
		const FUnrealMCPResult ComponentPage = _LevelHandler::ReadPage(
			Params,
			0,
			_LevelHandler::GMaxSelectActors,
			TEXT("component_offset"),
			TEXT("component_limit"),
			ComponentOffset,
			ComponentLimit);
		if (!ComponentPage.bOk)
		{
			return ComponentPage;
		}
		TArray<UActorComponent*> SelectedComponents;
		if (USelection* Selection = GEditor->GetSelectedComponents())
		{
			TArray<UObject*> Objects;
			Selection->GetSelectedObjects(UActorComponent::StaticClass(), Objects);
			for (UObject* Object : Objects)
			{
				if (UActorComponent* Component = Cast<UActorComponent>(Object))
				{
					if (IsValid(Component))
					{
						SelectedComponents.Add(Component);
					}
				}
			}
		}
		SelectedComponents.Sort([](const UActorComponent& Left, const UActorComponent& Right)
		{
			const AActor* LeftActor = Left.GetOwner();
			const AActor* RightActor = Right.GetOwner();
			const FString LeftActorName = LeftActor ? LeftActor->GetName() : FString();
			const FString RightActorName = RightActor ? RightActor->GetName() : FString();
			if (LeftActorName != RightActorName)
			{
				return LeftActorName < RightActorName;
			}
			return Left.GetName() < Right.GetName();
		});
		FUnrealMCPJsonFieldSet ComponentFields;
		FString ComponentFieldsError;
		static const TArray<FString> AllowedComponentFields = {
			TEXT("name"),
			TEXT("class"),
			TEXT("parent"),
			TEXT("is_root"),
			TEXT("is_scene"),
			TEXT("creation"),
			TEXT("actor"),
			TEXT("level")};
		if (!FUnrealMCPUtils::ParseJsonFieldSet(
			Params,
			TEXT("component_fields"),
			AllowedComponentFields,
			ComponentFields,
			ComponentFieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ComponentFieldsError);
		}
		ComponentTotal = SelectedComponents.Num();
		ComponentStart = FMath::Min(ComponentOffset, ComponentTotal);
		ComponentEnd = FMath::Min(ComponentTotal, ComponentStart + ComponentLimit);
		for (int32 Index = ComponentStart; Index < ComponentEnd; ++Index)
		{
			UActorComponent* Component = SelectedComponents[Index];
			AActor* Owner = Component ? Component->GetOwner() : nullptr;
			TSharedPtr<FJsonObject> Row =
				FUnrealMCPUtils::ActorComponentToJson(Owner, Component);
			Row->SetStringField(TEXT("actor"), Owner ? Owner->GetName() : FString());
			Row->SetStringField(
				TEXT("level"),
				Owner && Owner->GetLevel() && Owner->GetLevel()->GetOutermost()
					? Owner->GetLevel()->GetOutermost()->GetName()
					: FString());
			ComponentRows.Add(MakeShareable(new FJsonValueObject(
				ComponentFields.bAll
					? Row
					: FUnrealMCPUtils::ProjectObject(Row, ComponentFields))));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("world"), bPieSelection ? TEXT("pie") : TEXT("editor"));
	Payload->SetArrayField(TEXT("actors"), Actors);
	Payload->SetNumberField(TEXT("total"), Ordered.Num());
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Ordered.Num());
	if (bIncludeComponents)
	{
		Payload->SetArrayField(TEXT("components"), ComponentRows);
		Payload->SetNumberField(TEXT("components_total"), ComponentTotal);
		Payload->SetNumberField(TEXT("components_offset"), ComponentStart);
		Payload->SetNumberField(TEXT("components_limit"), ComponentLimit);
		Payload->SetNumberField(TEXT("components_count"), ComponentRows.Num());
		Payload->SetBoolField(
			TEXT("components_truncated"), ComponentEnd < ComponentTotal);
	}
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSelect(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	bool bClearPresent = false;
	bool bClear = false;
	bool bReplacePresent = false;
	bool bReplace = true;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("clear"), bClearPresent, bClear, BoolError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("replace"), bReplacePresent, bReplace, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (!bClearPresent)
	{
		bClear = false;
	}
	if (!bReplacePresent)
	{
		bReplace = true;
	}

	const bool bHasActors = Params.IsValid() && Params->HasField(TEXT("actors"));
	TArray<TSharedPtr<FJsonObject>> Objects;
	if (bHasActors)
	{
		FString Code;
		FString Error;
		if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxSelectActors, true, Objects, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	else if (!bClear)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors is required"));
	}

	const bool bReset = bClear || bReplace;
	if (Objects.Num() == 0 && !bReset)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must not be empty"));
	}

	FString Code;
	FString Error;
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<AActor*> Previous = _LevelHandler::SelectedActors();
	if (bReset)
	{
		GEditor->SelectNone(false, true, false);
	}
	for (AActor* Actor : Actors)
	{
		GEditor->SelectActor(Actor, true, false, true);
	}
	GEditor->NoteSelectionChange();
	_LevelHandler::RedrawEditorViewports();

	const TArray<AActor*> Selected = _LevelHandler::SelectedActors();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Selected));
	Payload->SetNumberField(TEXT("count"), Selected.Num());
	Payload->SetArrayField(TEXT("previous_actors"), _LevelHandler::ActorsToJson(Previous));
	Payload->SetNumberField(TEXT("previous_count"), Previous.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleDuplicateActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!GUnrealEd)
	{
		return FUnrealMCPResult::Error(TEXT("DuplicateFailed"), TEXT("Unreal editor is not available"));
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}
	if (_LevelHandler::IsEditorOnlyActor(Actor))
	{
		return FUnrealMCPResult::Error(TEXT("ActorNotDuplicable"), TEXT("World Settings and brush actors cannot be duplicated"));
	}

	ULevel* Level = Actor->GetLevel();
	if (FLevelUtils::IsLevelLocked(Level))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
	}
	if (!FLevelUtils::IsLevelVisible(Level))
	{
		return FUnrealMCPResult::Error(TEXT("LevelHidden"), TEXT("The actor's level is hidden"));
	}

	bool bCountPresent = false;
	int32 Count = 1;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("count"), bCountPresent, Count, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bCountPresent)
	{
		Count = 1;
	}
	if (Count < 1 || Count > _LevelHandler::GMaxDuplicateCount)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("count must be from 1 to %d"), _LevelHandler::GMaxDuplicateCount));
	}

	FVector Offset = FVector::ZeroVector;
	bool bOffset = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("offset"), Offset, bOffset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const FVector Origin = Actor->GetActorLocation();
	TArray<AActor*> Created;
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "DuplicateActor", "Duplicate Actor"));
	FUnrealMCPDirtyGuard Guard(World);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		_LevelHandler::ClearComponentSelection();
		GEditor->SelectNone(false, true, false);
		GEditor->SelectActor(Actor, true, false, true);
		GUnrealEd->edactDuplicateSelected(Level, false);

		const TArray<AActor*> Selected = _LevelHandler::SelectedActors();
		const TArray<AActor*> Roots = _LevelHandler::DuplicateRoots(Selected, Actor);
		if (Roots.Num() != 1)
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("DuplicateFailed"), FString::Printf(TEXT("Failed to duplicate '%s'"), *Actor->GetName()));
		}
		if (bOffset)
		{
			Roots[0]->Modify();
			Roots[0]->SetActorLocation(Origin + Offset * static_cast<float>(Index + 1));
			Roots[0]->PostEditMove(true);
		}
		for (AActor* NewActor : Selected)
		{
			if (NewActor && NewActor != Actor)
			{
				Created.Add(NewActor);
			}
		}
	}

	GEditor->SelectNone(false, true, false);
	for (AActor* NewActor : Created)
	{
		GEditor->SelectActor(NewActor, true, false, true);
	}
	GEditor->NoteSelectionChange();
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Created));
	Payload->SetNumberField(TEXT("count"), Count);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAttachActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	bool bPie = false;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult =
		_LevelHandler::ResolveActorWriteWorld(Params, World, bPie, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Child = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Child)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	AActor* Parent = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("parent")), FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_level")), Code, Error);
	if (!Parent)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		UActorComponent* FoundComponent = FUnrealMCPUtils::FindActorComponent(Child, ComponentName, Error);
		if (!FoundComponent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
		}
		USceneComponent* SceneComponent = Cast<USceneComponent>(FoundComponent);
		if (!SceneComponent)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotScene"),
				FString::Printf(TEXT("'%s' is not a scene component"), *ComponentName));
		}
		if (SceneComponent->CreationMethod != EComponentCreationMethod::Instance)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotInstance"),
				FString::Printf(TEXT("'%s' is not an instance component"), *ComponentName));
		}
		if (Child->GetRootComponent() == SceneComponent)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentIsRoot"),
				FString::Printf(TEXT("'%s' is the root component"), *ComponentName));
		}
		const FString ParentComponentName =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_component"));
		USceneComponent* AttachParent = Parent->GetRootComponent();
		if (!ParentComponentName.IsEmpty())
		{
			UActorComponent* FoundParent =
				FUnrealMCPUtils::FindActorComponent(Parent, ParentComponentName, Error);
			if (!FoundParent)
			{
				return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
			}
			AttachParent = Cast<USceneComponent>(FoundParent);
			if (!AttachParent)
			{
				return FUnrealMCPResult::Error(
					TEXT("ComponentNotScene"),
					FString::Printf(TEXT("'%s' is not a scene component"), *ParentComponentName));
			}
		}
		if (!AttachParent)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("parent actor has no root component"));
		}
		const FString ComponentSocket = FUnrealMCPUtils::GetStringParam(Params, TEXT("socket"));
		if (!ComponentSocket.IsEmpty() && !AttachParent->DoesSocketExist(*ComponentSocket))
		{
			return FUnrealMCPResult::Error(
				TEXT("SocketNotFound"),
				FString::Printf(
					TEXT("Socket '%s' was not found on '%s'"),
					*ComponentSocket,
					*AttachParent->GetName()));
		}
		for (const USceneComponent* Walk = AttachParent; Walk; Walk = Walk->GetAttachParent())
		{
			if (Walk == SceneComponent)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					TEXT("A component cannot attach to itself or one of its children"));
			}
		}
		bool bComponentKeepWorldPresent = false;
		bool bComponentKeepWorld = true;
		if (!FUnrealMCPUtils::TryReadPresentBool(
				Params, TEXT("keep_world"), bComponentKeepWorldPresent, bComponentKeepWorld, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (!bComponentKeepWorldPresent)
		{
			bComponentKeepWorld = true;
		}
		const FAttachmentTransformRules ComponentRules = bComponentKeepWorld
			? FAttachmentTransformRules::KeepWorldTransform
			: FAttachmentTransformRules::KeepRelativeTransform;
		TUniquePtr<FScopedTransaction> ComponentTransaction;
		TUniquePtr<FUnrealMCPDirtyGuard> ComponentGuard;
		if (!bPie)
		{
			ComponentTransaction = MakeUnique<FScopedTransaction>(
				NSLOCTEXT("UnrealMCP", "AttachComponent", "Attach Component"));
			ComponentGuard = MakeUnique<FUnrealMCPDirtyGuard>(World);
			SceneComponent->Modify();
			AttachParent->Modify();
		}
		SceneComponent->AttachToComponent(
			AttachParent,
			ComponentRules,
			ComponentSocket.IsEmpty() ? NAME_None : FName(*ComponentSocket));
		if (SceneComponent->GetAttachParent() != AttachParent)
		{
			if (ComponentTransaction)
			{
				ComponentTransaction->Cancel();
			}
			if (ComponentGuard)
			{
				ComponentGuard->Restore();
			}
			return FUnrealMCPResult::Error(
				TEXT("AttachFailed"),
				FString::Printf(
					TEXT("Failed to attach '%s' to '%s'"),
					*SceneComponent->GetName(),
					*AttachParent->GetName()));
		}
		if (!bPie)
		{
			Child->PostEditMove(true);
			_LevelHandler::RedrawEditorViewports();
		}
		TSharedPtr<FJsonObject> ComponentPayload = _LevelHandler::ActorToJson(Child);
		ComponentPayload->SetObjectField(
			TEXT("component"), FUnrealMCPUtils::ActorComponentToJson(Child, SceneComponent));
		ComponentPayload->SetBoolField(TEXT("runtime"), bPie);
		return FUnrealMCPResult::Ok(ComponentPayload);
	}

	if (_LevelHandler::ActorAttachesTo(Child, Parent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("An actor cannot attach to itself or one of its children"));
	}

	bool bKeepWorldPresent = false;
	bool bKeepWorld = true;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("keep_world"), bKeepWorldPresent, bKeepWorld, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bKeepWorldPresent)
	{
		bKeepWorld = true;
	}

	const FString Socket = FUnrealMCPUtils::GetStringParam(Params, TEXT("socket"));
	if (!Socket.IsEmpty())
	{
		const USceneComponent* Root = Parent->GetRootComponent();
		if (!Root || !Root->DoesSocketExist(*Socket))
		{
			return FUnrealMCPResult::Error(TEXT("SocketNotFound"), FString::Printf(TEXT("Socket '%s' was not found on '%s'"), *Socket, *Parent->GetName()));
		}
	}

	const FAttachmentTransformRules Rules = bKeepWorld ? FAttachmentTransformRules::KeepWorldTransform : FAttachmentTransformRules::KeepRelativeTransform;
	TUniquePtr<FScopedTransaction> Transaction;
	TUniquePtr<FUnrealMCPDirtyGuard> Guard;
	if (!bPie)
	{
		Transaction = MakeUnique<FScopedTransaction>(
			NSLOCTEXT("UnrealMCP", "AttachActor", "Attach Actor"));
		Guard = MakeUnique<FUnrealMCPDirtyGuard>(World);
		Child->Modify();
		Parent->Modify();
	}
	Child->AttachToActor(Parent, Rules, Socket.IsEmpty() ? NAME_None : FName(*Socket));
	if (Child->GetAttachParentActor() != Parent)
	{
		if (Transaction)
		{
			Transaction->Cancel();
		}
		if (Guard)
		{
			Guard->Restore();
		}
		return FUnrealMCPResult::Error(TEXT("AttachFailed"), FString::Printf(TEXT("Failed to attach '%s' to '%s'"), *Child->GetName(), *Parent->GetName()));
	}
	if (!bPie)
	{
		Child->PostEditMove(true);
		_LevelHandler::RedrawEditorViewports();
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Child);
	Payload->SetBoolField(TEXT("runtime"), bPie);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleDetachActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	bool bPie = false;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult =
		_LevelHandler::ResolveActorWriteWorld(Params, World, bPie, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		UActorComponent* FoundComponent = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error);
		if (!FoundComponent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
		}
		USceneComponent* SceneComponent = Cast<USceneComponent>(FoundComponent);
		if (!SceneComponent)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotScene"),
				FString::Printf(TEXT("'%s' is not a scene component"), *ComponentName));
		}
		if (Actor->GetRootComponent() == SceneComponent)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentIsRoot"),
				FString::Printf(TEXT("'%s' is the root component"), *ComponentName));
		}
		if (!SceneComponent->GetAttachParent())
		{
			return FUnrealMCPResult::Error(
				TEXT("NotAttached"),
				FString::Printf(TEXT("'%s' is not attached to a component"), *ComponentName));
		}
		TUniquePtr<FScopedTransaction> ComponentTransaction;
		TUniquePtr<FUnrealMCPDirtyGuard> ComponentGuard;
		if (!bPie)
		{
			ComponentTransaction = MakeUnique<FScopedTransaction>(
				NSLOCTEXT("UnrealMCP", "DetachComponent", "Detach Component"));
			ComponentGuard = MakeUnique<FUnrealMCPDirtyGuard>(World);
			SceneComponent->Modify();
		}
		SceneComponent->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		if (!bPie)
		{
			Actor->PostEditMove(true);
			_LevelHandler::RedrawEditorViewports();
		}
		TSharedPtr<FJsonObject> ComponentPayload = _LevelHandler::ActorToJson(Actor);
		ComponentPayload->SetStringField(TEXT("component"), SceneComponent->GetName());
		ComponentPayload->SetBoolField(TEXT("detached"), true);
		ComponentPayload->SetBoolField(TEXT("runtime"), bPie);
		return FUnrealMCPResult::Ok(ComponentPayload);
	}

	if (!Actor->GetAttachParentActor())
	{
		return FUnrealMCPResult::Error(TEXT("NotAttached"), FString::Printf(TEXT("'%s' is not attached to an actor"), *Actor->GetName()));
	}

	TUniquePtr<FScopedTransaction> Transaction;
	TUniquePtr<FUnrealMCPDirtyGuard> Guard;
	if (!bPie)
	{
		Transaction = MakeUnique<FScopedTransaction>(
			NSLOCTEXT("UnrealMCP", "DetachActor", "Detach Actor"));
		Guard = MakeUnique<FUnrealMCPDirtyGuard>(World);
		Actor->Modify();
	}
	Actor->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	if (!bPie)
	{
		Actor->PostEditMove(true);
		_LevelHandler::RedrawEditorViewports();
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetBoolField(TEXT("runtime"), bPie);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListComponents(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	TInlineComponentArray<UActorComponent*> Components;
	Actor->GetComponents(Components);
	TArray<UActorComponent*> ValidComponents;
	ValidComponents.Reserve(Components.Num());
	for (UActorComponent* Component : Components)
	{
		if (IsValid(Component))
		{
			ValidComponents.Add(Component);
		}
	}
	ValidComponents.Sort([](const UActorComponent& Left, const UActorComponent& Right)
	{
		return Left.GetFName().LexicalLess(Right.GetFName());
	});

	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 50, 500, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const FString ComponentClassFilter =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("component_class"));
	const FString ComponentNameFilter =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("component_name"));
	UClass* FilterClass = nullptr;
	if (!ComponentClassFilter.IsEmpty())
	{
		FString ClassError;
		FilterClass = FUnrealMCPUtils::ResolveClass(ComponentClassFilter, ClassError);
		if (!FilterClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(ComponentClassFilter, ClassError);
		}
	}
	if (FilterClass || !ComponentNameFilter.IsEmpty())
	{
		ValidComponents.RemoveAll([FilterClass, &ComponentNameFilter](const UActorComponent* Component)
		{
			if (!Component || (FilterClass && !Component->IsA(FilterClass)))
			{
				return true;
			}
			return !ComponentNameFilter.IsEmpty()
				&& !Component->GetName().Equals(ComponentNameFilter, ESearchCase::IgnoreCase);
		});
	}

	const int32 Total = ValidComponents.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	const bool bIncludeProperties = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false);
	const bool bIncludeTransform = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_transform"), false);

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	const TArray<FString> AllowedFields = {
		TEXT("name"),
		TEXT("class"),
		TEXT("parent"),
		TEXT("is_root"),
		TEXT("is_scene"),
		TEXT("creation"),
		TEXT("relative"),
		TEXT("world")};
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	ComponentValues.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		UActorComponent* Component = ValidComponents[Index];
		TSharedPtr<FJsonObject> ComponentJson = FUnrealMCPUtils::ActorComponentToJson(Actor, Component);
		if (bIncludeTransform)
		{
			if (const USceneComponent* SceneComponent = Cast<USceneComponent>(Component))
			{
				const FTransform Relative = SceneComponent->GetRelativeTransform();
				const FTransform WorldTransform = SceneComponent->GetComponentTransform();
				ComponentJson->SetObjectField(
					TEXT("relative"),
					FUnrealMCPUtils::NamedTransformToJson(
						Component->GetName(),
						Relative.GetLocation(),
						Relative.Rotator(),
						Relative.GetScale3D()));
				ComponentJson->SetObjectField(
					TEXT("world"),
					FUnrealMCPUtils::NamedTransformToJson(
						Component->GetName(),
						WorldTransform.GetLocation(),
						WorldTransform.Rotator(),
						WorldTransform.GetScale3D()));
			}
		}
		for (const FString& Field : AllowedFields)
		{
			if (!Fields.Matches(*Field))
			{
				ComponentJson->RemoveField(Field);
			}
		}
		if (bIncludeProperties)
		{
			TSharedPtr<FJsonObject> Properties;
			FString PropertyError;
			if (!FUnrealMCPUtils::EditableObjectToJson(Component, Properties, PropertyError))
			{
				return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(PropertyError, TEXT("InvalidRequest")), PropertyError);
			}
			ComponentJson->SetObjectField(TEXT("properties"), Properties);
		}
		ComponentValues.Add(MakeShareable(new FJsonValueObject(ComponentJson)));
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetArrayField(TEXT("components"), ComponentValues);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), ComponentValues.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + ComponentValues.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAddComponent(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	bool bPie = false;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult =
		_LevelHandler::ResolveActorWriteWorld(Params, World, bPie, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	FString ClassError;
	UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
	if (!Class)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
	}
	if (!Class->IsChildOf(UActorComponent::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidClass"), FString::Printf(TEXT("'%s' is not an instantiable actor component"), *ClassName));
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ParentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	USceneComponent* AttachParent = nullptr;
	if (!ParentName.IsEmpty())
	{
		FString ComponentError;
		UActorComponent* ParentComponent = FUnrealMCPUtils::FindActorComponent(Actor, ParentName, ComponentError);
		if (!ParentComponent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), ComponentError);
		}
		AttachParent = Cast<USceneComponent>(ParentComponent);
		if (!AttachParent)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent must be a scene component"));
		}
	}

	if (AttachParent && !Class->IsChildOf(USceneComponent::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent is only valid for a scene component"));
	}

	const FString Socket = FUnrealMCPUtils::GetStringParam(Params, TEXT("socket"));
	if (!Socket.IsEmpty())
	{
		if (!AttachParent)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("socket requires parent"));
		}
		if (!AttachParent->DoesSocketExist(*Socket))
		{
			return FUnrealMCPResult::Error(
				TEXT("SocketNotFound"),
				FString::Printf(
					TEXT("Socket '%s' was not found on '%s'"), *Socket, *AttachParent->GetName()));
		}
	}

	const FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	FName NewName = NAME_None;
	if (RequestedName.IsEmpty())
	{
		NewName = *FComponentEditorUtils::GenerateValidVariableName(Class, Actor);
	}
	else
	{
		if (RequestedName.Equals(USceneComponent::GetDefaultSceneRootVariableName().ToString())
			|| !FName::IsValidXName(RequestedName, INVALID_OBJECTNAME_CHARACTERS))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Component name '%s' is not valid"), *RequestedName));
		}
		if (!FComponentEditorUtils::IsComponentNameAvailable(RequestedName, Actor))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentExists"), FString::Printf(TEXT("Component '%s' already exists"), *RequestedName));
		}
		NewName = *RequestedName;
	}

	TUniquePtr<FScopedTransaction> Transaction;
	TUniquePtr<FUnrealMCPDirtyGuard> Guard;
	if (!bPie)
	{
		Transaction = MakeUnique<FScopedTransaction>(
			NSLOCTEXT("UnrealMCP", "AddComponent", "Add Component"));
		Guard = MakeUnique<FUnrealMCPDirtyGuard>(World);
		Actor->Modify();
	}

	TInlineComponentArray<UActorComponent*> PreInstanceComponents;
	Actor->GetComponents(PreInstanceComponents);

	UActorComponent* NewComponent = NewObject<UActorComponent>(Actor, Class, NewName, RF_Transactional);
	if (!NewComponent)
	{
		if (Transaction)
		{
			Transaction->Cancel();
		}
		if (Guard)
		{
			Guard->Restore();
		}
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to create '%s'"), *ClassName));
	}

	if (USceneComponent* NewScene = Cast<USceneComponent>(NewComponent))
	{
		USceneComponent* AttachTo = AttachParent;
		if (!AttachTo)
		{
			if (!Actor->GetRootComponent())
			{
				Actor->SetRootComponent(NewScene);
			}
			else
			{
				AttachTo = Actor->GetRootComponent();
			}
		}
		if (AttachTo)
		{
			if (AttachTo->Mobility == EComponentMobility::Movable)
			{
				NewScene->Mobility = EComponentMobility::Movable;
			}
			else if (AttachTo->Mobility == EComponentMobility::Stationary && NewScene->Mobility == EComponentMobility::Static)
			{
				NewScene->Mobility = EComponentMobility::Stationary;
			}
			NewScene->AttachToComponent(
				AttachTo,
				FAttachmentTransformRules::SnapToTargetNotIncludingScale,
				Socket.IsEmpty() ? NAME_None : FName(*Socket));
		}
	}

	Actor->AddInstanceComponent(NewComponent);
	NewComponent->OnComponentCreated();
	NewComponent->RegisterComponent();

	TInlineComponentArray<UActorComponent*> PostInstanceComponents;
	Actor->GetComponents(PostInstanceComponents);
	for (UActorComponent* ExtraComponent : PostInstanceComponents)
	{
		if (ExtraComponent && !ExtraComponent->IsRegistered() && ExtraComponent->bAutoRegister && !ExtraComponent->IsPendingKill() && !PreInstanceComponents.Contains(ExtraComponent))
		{
			ExtraComponent->RegisterComponent();
		}
	}

	if (!bPie)
	{
		Actor->RerunConstructionScripts();
	}
	if (!IsValid(NewComponent))
	{
		if (Transaction)
		{
			Transaction->Cancel();
		}
		if (Guard)
		{
			Guard->Restore();
		}
		return FUnrealMCPResult::Error(TEXT("ComponentNotCreated"), TEXT("The construction script destroyed the new component"));
	}

	if (!bPie)
	{
		_LevelHandler::RedrawEditorViewports();
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetObjectField(TEXT("component"), FUnrealMCPUtils::ActorComponentToJson(Actor, NewComponent));
	Payload->SetBoolField(TEXT("runtime"), bPie);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRemoveComponent(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	bool bPie = false;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult =
		_LevelHandler::ResolveActorWriteWorld(Params, World, bPie, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (ComponentName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error);
	if (!Component)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
	}

	TSharedPtr<FJsonObject> ComponentJson = FUnrealMCPUtils::ActorComponentToJson(Actor, Component);
	if (bPie)
	{
		if (Component->CreationMethod != EComponentCreationMethod::Instance)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotRemovable"),
				FString::Printf(
					TEXT("Component '%s' is not an instance component"), *Component->GetName()));
		}
		if (Actor->GetRootComponent() == Component)
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotRemovable"),
				FString::Printf(
					TEXT("Component '%s' is the root component"), *Component->GetName()));
		}
		Component->DestroyComponent();
		if (IsValid(Component) && !Component->IsPendingKill())
		{
			return FUnrealMCPResult::Error(
				TEXT("ComponentNotRemovable"),
				FString::Printf(
					TEXT("Component '%s' could not be destroyed"), *ComponentName));
		}
		TSharedPtr<FJsonObject> RuntimePayload = _LevelHandler::ActorToJson(Actor);
		RuntimePayload->SetObjectField(TEXT("component"), ComponentJson);
		RuntimePayload->SetBoolField(TEXT("removed"), true);
		RuntimePayload->SetBoolField(TEXT("runtime"), true);
		return FUnrealMCPResult::Ok(RuntimePayload);
	}

	TArray<UActorComponent*> ToDelete;
	ToDelete.Add(Component);
	if (!FComponentEditorUtils::CanDeleteComponents(ToDelete))
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotRemovable"), FString::Printf(TEXT("Component '%s' cannot be removed"), *Component->GetName()));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RemoveComponent", "Remove Component"));
	FUnrealMCPDirtyGuard Guard(World);
	Actor->Modify();
	UActorComponent* ComponentToSelect = nullptr;
	if (FComponentEditorUtils::DeleteComponents(ToDelete, ComponentToSelect) <= 0)
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("ComponentNotRemovable"), FString::Printf(TEXT("Component '%s' cannot be removed"), *ComponentName));
	}

	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetObjectField(TEXT("component"), ComponentJson);
	Payload->SetBoolField(TEXT("removed"), true);
	Payload->SetBoolField(TEXT("runtime"), false);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListFolders(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* FilterLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (bLevelSpecified && !FilterLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, _LevelHandler::GDefaultActorLimit, _LevelHandler::GMaxActorLimit,
		TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 15.0;
	int32 MaxActors = 200000;
	FUnrealMCPResult RangeError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 15.0, 0.1, 120.0, MaxSeconds, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_actors"), 200000, 1, 1000000, MaxActors, RangeError))
	{
		return RangeError;
	}
	const double Deadline = Started + MaxSeconds;

	struct FFolderCount
	{
		FString Folder;
		FString Level;
		int32 Count = 0;
	};
	TMap<FString, FFolderCount> Counts;
	int32 Scanned = 0;
	FString Stopped;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (FilterLevel && Level != FilterLevel))
		{
			continue;
		}
		const UPackage* Package = Level->GetOutermost();
		const FString LevelPackage = Package ? Package->GetName() : FString();
		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			if (Scanned >= MaxActors)
			{
				Stopped = TEXT("actors");
				break;
			}
			++Scanned;
			if ((Scanned & 0xFF) == 0 && FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			const FString Folder = Actor->GetFolderPath().ToString();
			const FString Key = LevelPackage + TEXT("\n") + Folder;
			FFolderCount& Entry = Counts.FindOrAdd(Key);
			Entry.Folder = Folder;
			Entry.Level = LevelPackage;
			++Entry.Count;
		}
		if (!Stopped.IsEmpty())
		{
			break;
		}
	}

	TArray<FFolderCount> Folders;
	Counts.GenerateValueArray(Folders);
	Folders.Sort([](const FFolderCount& A, const FFolderCount& B)
	{
		if (A.Level == B.Level)
		{
			return A.Folder < B.Folder;
		}
		return A.Level < B.Level;
	});

	TArray<TSharedPtr<FJsonValue>> Items;
	const int32 End = FMath::Min(Folders.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("folder"), Folders[Index].Folder);
		Item->SetStringField(TEXT("level"), Folders[Index].Level);
		Item->SetNumberField(TEXT("actor_count"), Folders[Index].Count);
		Items.Add(MakeShareable(new FJsonValueObject(Item)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Folders.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetBoolField(TEXT("truncated"), Folders.Num() > End);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetNumberField(TEXT("scanned_actors"), Scanned);
	Payload->SetNumberField(TEXT("max_actors"), MaxActors);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	Payload->SetArrayField(TEXT("folders"), Items);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSelectFolder(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("folder")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("folder is required"));
	}
	FString Folder;
	if (!Params->TryGetStringField(TEXT("folder"), Folder))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("folder must be a string"));
	}

	bool bRecursivePresent = false;
	bool bRecursive = true;
	bool bReplacePresent = false;
	bool bReplace = true;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("recursive"), bRecursivePresent, bRecursive, BoolError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("replace"), bReplacePresent, bReplace, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (!bRecursivePresent)
	{
		bRecursive = true;
	}
	if (!bReplacePresent)
	{
		bReplace = true;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* FilterLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (bLevelSpecified && !FilterLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
	}

	TArray<AActor*> Actors;
	TArray<FString> FolderCandidates;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (FilterLevel && Level != FilterLevel))
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			const FString ActorFolder = Actor->GetFolderPath().ToString();
			if (!ActorFolder.IsEmpty())
			{
				FolderCandidates.AddUnique(ActorFolder);
			}
			if (_LevelHandler::FolderMatches(ActorFolder, Folder, bRecursive))
			{
				Actors.Add(Actor);
			}
		}
	}
	if (Actors.Num() == 0)
	{
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("folder"),
			Folder,
			FUnrealMCPUtils::SuggestNameMatches(FolderCandidates, Folder, 5));
		Details->SetBoolField(TEXT("exists"), FolderCandidates.Contains(Folder));
		Details->SetNumberField(TEXT("candidates_total"), FolderCandidates.Num());
		Details->SetBoolField(TEXT("candidates_truncated"), FolderCandidates.Num() > 5);
		return FUnrealMCPResult::Error(
			TEXT("FolderNotFound"),
			FString::Printf(TEXT("Folder '%s' has no actors"), *Folder),
			Details);
	}
	if (Actors.Num() > _LevelHandler::GMaxSelectActors)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyActors"), FString::Printf(TEXT("actors is limited to %d entries"), _LevelHandler::GMaxSelectActors));
	}

	const TArray<AActor*> Previous = _LevelHandler::SelectedActors();
	if (bReplace)
	{
		GEditor->SelectNone(false, true, false);
	}
	for (AActor* Actor : Actors)
	{
		GEditor->SelectActor(Actor, true, false, true);
	}
	GEditor->NoteSelectionChange();
	_LevelHandler::RedrawEditorViewports();

	const TArray<AActor*> Selected = _LevelHandler::SelectedActors();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Selected));
	Payload->SetNumberField(TEXT("count"), Selected.Num());
	Payload->SetArrayField(TEXT("previous_actors"), _LevelHandler::ActorsToJson(Previous));
	Payload->SetNumberField(TEXT("previous_count"), Previous.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGroupActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!UActorGroupingUtils::IsGroupingActive())
	{
		return FUnrealMCPResult::Error(TEXT("GroupingInactive"), TEXT("Actor grouping is turned off in the editor"));
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<AActor*> ToGroup;
	ULevel* GroupLevel = nullptr;
	for (AActor* Actor : Actors)
	{
		if (!_LevelHandler::RejectImmovableActor(Actor, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (Actor->IsA(AGroupActor::StaticClass()))
		{
			continue;
		}
		if (!GroupLevel)
		{
			GroupLevel = Actor->GetLevel();
		}
		else if (Actor->GetLevel() != GroupLevel)
		{
			return FUnrealMCPResult::Error(TEXT("ActorsNotInSameLevel"), TEXT("Actors must be in the same level"));
		}
		ToGroup.Add(Actor);
	}
	if (ToGroup.Num() < 2)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least two actors are required"));
	}

	UActorGroupingUtils::Get()->GroupActors(ToGroup);
	AGroupActor* GroupActor = Cast<AGroupActor>(ToGroup[0]->GroupActor);
	if (!GroupActor)
	{
		return FUnrealMCPResult::Error(TEXT("GroupFailed"), TEXT("The actors were not grouped"));
	}
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::ActorToJson(GroupActor));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleUngroupActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bInGroup = false;
	for (AActor* Actor : Actors)
	{
		if (!_LevelHandler::RejectImmovableActor(Actor, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (Actor->IsA(AGroupActor::StaticClass()) || Actor->GroupActor)
		{
			bInGroup = true;
		}
	}
	if (!bInGroup)
	{
		return FUnrealMCPResult::Error(TEXT("NotInGroup"), TEXT("None of the actors belong to a group"));
	}

	UActorGroupingUtils::Get()->UngroupActors(Actors);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSnapActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Mode = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"));
	const bool bGrid = Mode.Equals(TEXT("grid"), ESearchCase::IgnoreCase);
	const bool bFloor = Mode.Equals(TEXT("floor"), ESearchCase::IgnoreCase);
	if (!bGrid && !bFloor)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode must be grid or floor"));
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	for (AActor* Actor : Actors)
	{
		if (!_LevelHandler::RejectImmovableActor(Actor, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	float GridSize = 0.0f;
	if (bGrid)
	{
		const ULevelEditorViewportSettings* Settings = GetDefault<ULevelEditorViewportSettings>();
		const TArray<float>& Sizes = (Settings && Settings->bUsePowerOf2SnapSize) ? Settings->Pow2GridSizes : (Settings ? Settings->DecimalGridSizes : TArray<float>());
		if (!Settings || !Settings->GridEnabled || !Sizes.IsValidIndex(Settings->CurrentPosGridSize) || Sizes[Settings->CurrentPosGridSize] <= 0.0f)
		{
			return FUnrealMCPResult::Error(TEXT("GridDisabled"), TEXT("The editor translation grid is disabled"));
		}
		GridSize = Sizes[Settings->CurrentPosGridSize];
	}

	TArray<FVector> NewLocations;
	NewLocations.Reserve(Actors.Num());
	for (AActor* Actor : Actors)
	{
		FVector Location = Actor->GetActorLocation();
		if (bGrid)
		{
			Location.X = FMath::GridSnap(Location.X, GridSize);
			Location.Y = FMath::GridSnap(Location.Y, GridSize);
			Location.Z = FMath::GridSnap(Location.Z, GridSize);
		}
		else
		{
			FVector Origin = Location;
			FVector Extent = FVector::ZeroVector;
			Actor->GetActorBounds(false, Origin, Extent);
			const FVector Start = Origin;
			const FVector End = Start - FVector(0.0f, 0.0f, 1000000.0f);
			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(LevelSnapFloor), false, Actor);
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, QueryParams))
			{
				return FUnrealMCPResult::Error(TEXT("NoSurface"), FString::Printf(TEXT("'%s' did not hit a surface"), *Actor->GetName()));
			}
			Location.Z += Hit.Location.Z - (Origin.Z - Extent.Z);
		}
		NewLocations.Add(Location);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SnapActors", "Snap Actors"));
	for (int32 Index = 0; Index < Actors.Num(); ++Index)
	{
		Actors[Index]->Modify();
		Actors[Index]->SetActorLocation(NewLocations[Index]);
		Actors[Index]->PostEditMove(true);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAlignActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString AxisName = FUnrealMCPUtils::GetStringParam(Params, TEXT("axis"));
	const FString ModeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"));
	int32 Axis = INDEX_NONE;
	if (AxisName.Equals(TEXT("x"), ESearchCase::IgnoreCase))
	{
		Axis = 0;
	}
	else if (AxisName.Equals(TEXT("y"), ESearchCase::IgnoreCase))
	{
		Axis = 1;
	}
	else if (AxisName.Equals(TEXT("z"), ESearchCase::IgnoreCase))
	{
		Axis = 2;
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("axis must be x, y, or z"));
	}
	int32 Mode = INDEX_NONE;
	if (ModeName.Equals(TEXT("min"), ESearchCase::IgnoreCase))
	{
		Mode = 0;
	}
	else if (ModeName.Equals(TEXT("center"), ESearchCase::IgnoreCase))
	{
		Mode = 1;
	}
	else if (ModeName.Equals(TEXT("max"), ESearchCase::IgnoreCase))
	{
		Mode = 2;
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode must be min, center, or max"));
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	AActor* Target = Actors[0];
	const TSharedPtr<FJsonObject> TargetObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("target"));
	if (TargetObject.IsValid())
	{
		Target = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(TargetObject, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(TargetObject, TEXT("level")),
			Code,
			Error);
		if (!Target)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	else if (Actors.Num() < 2)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least two actors are required"));
	}

	TArray<AActor*> ToMove;
	for (AActor* Actor : Actors)
	{
		if (Actor == Target)
		{
			continue;
		}
		if (!_LevelHandler::RejectImmovableActor(Actor, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		ToMove.Add(Actor);
	}
	if (ToMove.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one actor to align is required"));
	}

	auto BoundValue = [Axis, Mode](const AActor* Actor) -> float
	{
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		Actor->GetActorBounds(false, Origin, Extent);
		const float Center = _LevelHandler::AxisValue(Origin, Axis);
		const float Half = _LevelHandler::AxisValue(Extent, Axis);
		if (Mode == 0)
		{
			return Center - Half;
		}
		if (Mode == 2)
		{
			return Center + Half;
		}
		return Center;
	};
	const float TargetValue = BoundValue(Target);

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "AlignActors", "Align Actors"));
	for (AActor* Actor : ToMove)
	{
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		Actor->GetActorBounds(false, Origin, Extent);
		const float Current = BoundValue(Actor);
		FVector Location = Actor->GetActorLocation();
		_LevelHandler::SetAxisValue(Location, Axis, _LevelHandler::AxisValue(Location, Axis) + (TargetValue - Current));
		Actor->Modify();
		Actor->SetActorLocation(Location);
		Actor->PostEditMove(true);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(ToMove));
	Payload->SetNumberField(TEXT("count"), ToMove.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleReplaceActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	FString ClassError;
	UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
	if (!Class)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
	}
	if (!Class->IsChildOf(AActor::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is not a spawnable Actor class"), *ClassName));
	}
	UActorFactory* Factory = GEditor->FindActorFactoryForActorClass(Class);
	if (!Factory)
	{
		return FUnrealMCPResult::Error(TEXT("ActorFactoryNotFound"), FString::Printf(TEXT("No actor factory for '%s'"), *ClassName));
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Actors;
	if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	struct FActorIdentity
	{
		FString Name;
		FString Level;
	};
	TArray<FActorIdentity> Identities;
	Identities.Reserve(Actors.Num());
	for (AActor* Actor : Actors)
	{
		if (_LevelHandler::IsEditorOnlyActor(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("ActorNotReplaceable"), TEXT("World Settings and brush actors cannot be replaced"));
		}
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
		}
		const UPackage* Package = Actor->GetLevel() ? Actor->GetLevel()->GetOutermost() : nullptr;
		FActorIdentity Identity;
		Identity.Name = Actor->GetName();
		Identity.Level = Package ? Package->GetName() : FString();
		Identities.Add(Identity);
	}

	FAssetData AssetData;
	if (UBlueprint* Blueprint = Cast<UBlueprint>(Class->ClassGeneratedBy))
	{
		AssetData = FAssetData(Blueprint);
	}
	GEditor->ReplaceActors(Factory, AssetData, Actors);

	TArray<AActor*> Replaced;
	for (const FActorIdentity& Identity : Identities)
	{
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Identity.Name, Identity.Level, Code, Error);
		if (!Actor || !Actor->IsA(Class))
		{
			return FUnrealMCPResult::Error(TEXT("ReplaceFailed"), FString::Printf(TEXT("Failed to replace '%s'"), *Identity.Name));
		}
		Replaced.Add(Actor);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Replaced));
	Payload->SetNumberField(TEXT("count"), Replaced.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetTags(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("tags")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags is required"));
	}
	const TArray<TSharedPtr<FJsonValue>>* TagValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("tags"), TagValues) || !TagValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags must be an array of strings"));
	}
	TArray<FName> Tags;
	for (const TSharedPtr<FJsonValue>& Value : *TagValues)
	{
		FString Tag;
		if (!Value.IsValid() || !Value->TryGetString(Tag) || Tag.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags must be an array of non-empty strings"));
		}
		Tags.AddUnique(FName(*Tag));
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}
	if (FLevelUtils::IsLevelLocked(Actor))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorTags", "Set Actor Tags"));
	Actor->Modify();
	Actor->Tags = Tags;
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	TArray<TSharedPtr<FJsonValue>> TagJson;
	for (const FName& Tag : Actor->Tags)
	{
		TagJson.Add(MakeShareable(new FJsonValueString(Tag.ToString())));
	}
	Payload->SetArrayField(TEXT("tags"), TagJson);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSelectTag(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString Tag = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	if (Tag.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tag is required"));
	}
	bool bReplacePresent = false;
	bool bReplace = true;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("replace"), bReplacePresent, bReplace, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (!bReplacePresent)
	{
		bReplace = true;
	}
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* FilterLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (bLevelSpecified && !FilterLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
	}

	const FName TagName(*Tag);
	TArray<AActor*> Actors;
	TArray<FString> TagCandidates;
	bool bTagCandidatesTruncated = false;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (FilterLevel && Level != FilterLevel))
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			for (const FName& ActorTag : Actor->Tags)
			{
				if (TagCandidates.Num() >= 200)
				{
					bTagCandidatesTruncated = true;
					break;
				}
				TagCandidates.AddUnique(ActorTag.ToString());
			}
			if (Actor->Tags.Contains(TagName))
			{
				Actors.Add(Actor);
			}
		}
	}
	if (Actors.Num() == 0)
	{
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("tag"),
			Tag,
			FUnrealMCPUtils::SuggestNameMatches(TagCandidates, Tag, 5));
		Details->SetBoolField(TEXT("exists"), TagCandidates.Contains(Tag));
		Details->SetNumberField(TEXT("candidates_total"), TagCandidates.Num());
		Details->SetBoolField(TEXT("candidates_truncated"), bTagCandidatesTruncated);
		return FUnrealMCPResult::Error(
			TEXT("TagNotFound"),
			FString::Printf(TEXT("No actor has tag '%s'"), *Tag),
			Details);
	}
	if (Actors.Num() > _LevelHandler::GMaxSelectActors)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyActors"), FString::Printf(TEXT("actors is limited to %d entries"), _LevelHandler::GMaxSelectActors));
	}
	const TArray<AActor*> Previous = _LevelHandler::SelectedActors();
	if (bReplace)
	{
		GEditor->SelectNone(false, true, false);
	}
	for (AActor* Actor : Actors)
	{
		GEditor->SelectActor(Actor, true, false, true);
	}
	GEditor->NoteSelectionChange();
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetArrayField(TEXT("previous_actors"), _LevelHandler::ActorsToJson(Previous));
	Payload->SetNumberField(TEXT("previous_count"), Previous.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleDestroyActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const bool bIgnoreMissing = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false);
	TArray<AActor*> Actors;
	TArray<TSharedPtr<FJsonValue>> Missing;
	for (const TSharedPtr<FJsonObject>& Object : Objects)
	{
		FString ItemCode;
		FString ItemError;
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Object, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Object, TEXT("level")),
			ItemCode,
			ItemError);
		if (!Actor)
		{
			if (bIgnoreMissing && ItemCode == TEXT("ActorNotFound"))
			{
				TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("name"), FUnrealMCPUtils::GetStringParam(Object, TEXT("name")));
				Item->SetStringField(TEXT("level"), FUnrealMCPUtils::GetStringParam(Object, TEXT("level")));
				Item->SetBoolField(TEXT("destroyed"), false);
				Item->SetBoolField(TEXT("missing"), true);
				Missing.Add(MakeShareable(new FJsonValueObject(Item)));
				continue;
			}
			return FUnrealMCPResult::Error(ItemCode, ItemError);
		}
		Actors.Add(Actor);
	}
	if (Actors.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("actors"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		Payload->SetArrayField(TEXT("missing"), Missing);
		Payload->SetNumberField(TEXT("missing_count"), Missing.Num());
		Payload->SetBoolField(TEXT("ok"), Missing.Num() == 0);
		Payload->SetNumberField(TEXT("total"), Objects.Num());
		Payload->SetNumberField(TEXT("succeeded"), 0);
		Payload->SetNumberField(TEXT("failed_count"), 0);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(Payload, World);
		return FUnrealMCPResult::Ok(Payload);
	}

	TArray<TSharedPtr<FJsonValue>> Destroyed;
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "DestroyActors", "Destroy Actors"));
	FUnrealMCPDirtyGuard Guard(World);
	for (AActor* Actor : Actors)
	{
		TSharedPtr<FJsonObject> Item = _LevelHandler::ActorToJson(Actor);
		if (ULevel* Level = Actor->GetLevel())
		{
			Level->Modify();
		}
		const FString ActorName = Actor->GetName();
		if (!World->EditorDestroyActor(Actor, true))
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("DestroyFailed"), FString::Printf(TEXT("Failed to destroy '%s'"), *ActorName));
		}
		Item->SetBoolField(TEXT("destroyed"), true);
		Destroyed.Add(MakeShareable(new FJsonValueObject(Item)));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), Destroyed);
	Payload->SetNumberField(TEXT("count"), Destroyed.Num());
	Payload->SetArrayField(TEXT("missing"), Missing);
	Payload->SetNumberField(TEXT("missing_count"), Missing.Num());
	Payload->SetBoolField(TEXT("ok"), Missing.Num() == 0 && Destroyed.Num() == Objects.Num());
	Payload->SetNumberField(TEXT("total"), Objects.Num());
	Payload->SetNumberField(TEXT("succeeded"), Destroyed.Num());
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), Missing.Num() > 0 && Destroyed.Num() > 0);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetUndo(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UTransactor* Transactor = GEditor ? GEditor->Trans : nullptr;
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	const bool bCanUndo = Transactor && Transactor->CanUndo();
	const bool bCanRedo = Transactor && Transactor->CanRedo();
	Payload->SetBoolField(TEXT("can_undo"), bCanUndo);
	Payload->SetStringField(TEXT("undo"), bCanUndo ? Transactor->GetUndoContext().Title.ToString() : FString());
	Payload->SetBoolField(TEXT("can_redo"), bCanRedo);
	Payload->SetStringField(TEXT("redo"), bCanRedo ? Transactor->GetRedoContext().Title.ToString() : FString());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleUndo(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UTransactor* Transactor = GEditor ? GEditor->Trans : nullptr;
	if (!Transactor || !Transactor->CanUndo())
	{
		return FUnrealMCPResult::Error(TEXT("NothingToUndo"), TEXT("There is nothing to undo"));
	}
	const FString Title = Transactor->GetUndoContext().Title.ToString();
	if (!Transactor->Undo())
	{
		return FUnrealMCPResult::Error(TEXT("NothingToUndo"), TEXT("Undo failed"));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("undone"), Title);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRedo(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UTransactor* Transactor = GEditor ? GEditor->Trans : nullptr;
	if (!Transactor || !Transactor->CanRedo())
	{
		return FUnrealMCPResult::Error(TEXT("NothingToRedo"), TEXT("There is nothing to redo"));
	}
	const FString Title = Transactor->GetRedoContext().Title.ToString();
	if (!Transactor->Redo())
	{
		return FUnrealMCPResult::Error(TEXT("NothingToRedo"), TEXT("Redo failed"));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("redone"), Title);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListBookmarks(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 0, 10, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	static const TArray<FString> BookmarkFields = {
		TEXT("index"),
		TEXT("location"),
		TEXT("rotation"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), BookmarkFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<TPair<int32, const UBookMark*>> Occupied;
	if (AWorldSettings* Settings = World->GetWorldSettings())
	{
		const TArray<UBookmarkBase*>& Stored = Settings->GetBookmarks();
		for (int32 Index = 0; Index < Stored.Num() && Index < 10; ++Index)
		{
			if (const UBookMark* Bookmark = Cast<UBookMark>(Stored[Index]))
			{
				Occupied.Add(TPair<int32, const UBookMark*>(Index, Bookmark));
			}
		}
	}
	const int32 Total = Occupied.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Bookmarks;
	Bookmarks.Reserve(FMath::Max(0, End - Start));
	for (int32 RowIndex = Start; RowIndex < End; ++RowIndex)
	{
		const int32 Index = Occupied[RowIndex].Key;
		const UBookMark* Bookmark = Occupied[RowIndex].Value;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("index")))
		{
			Json->SetNumberField(TEXT("index"), Index);
		}
		if (Fields.Matches(TEXT("location")))
		{
			Json->SetObjectField(
				TEXT("location"),
				FUnrealMCPUtils::VectorToJson(Bookmark ? Bookmark->Location : FVector::ZeroVector));
		}
		if (Fields.Matches(TEXT("rotation")))
		{
			Json->SetObjectField(
				TEXT("rotation"),
				FUnrealMCPUtils::RotatorToJson(Bookmark ? Bookmark->Rotation : FRotator::ZeroRotator));
		}
		Bookmarks.Add(MakeShareable(new FJsonValueObject(Json)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("bookmarks"), Bookmarks);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Bookmarks.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGotoBookmark(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Error;
	int32 Index = 0;
	if (!_LevelHandler::ReadBookmarkIndex(Params, Index, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}
	AWorldSettings* Settings = World->GetWorldSettings();
	const UBookMark* Bookmark = nullptr;
	TArray<FString> OccupiedSlots;
	int32 SlotCount = 0;
	if (Settings)
	{
		const TArray<UBookmarkBase*>& Stored = Settings->GetBookmarks();
		SlotCount = Stored.Num();
		for (int32 Slot = 0; Slot < Stored.Num(); ++Slot)
		{
			if (Cast<UBookMark>(Stored[Slot]))
			{
				OccupiedSlots.Add(FString::FromInt(Slot));
			}
		}
		if (Stored.IsValidIndex(Index))
		{
			Bookmark = Cast<UBookMark>(Stored[Index]);
		}
	}
	if (!Bookmark)
	{
		const int32 BookmarkCount = OccupiedSlots.Num();
		if (OccupiedSlots.Num() > 5)
		{
			OccupiedSlots.SetNum(5);
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("bookmark"), FString::FromInt(Index), OccupiedSlots);
		Details->SetNumberField(TEXT("requested_index"), Index);
		Details->SetNumberField(TEXT("slot_count"), SlotCount);
		Details->SetNumberField(TEXT("bookmark_count"), BookmarkCount);
		return FUnrealMCPResult::Error(
			TEXT("BookmarkNotFound"),
			FString::Printf(TEXT("Bookmark %d is empty"), Index),
			Details);
	}
	Client->SetViewLocation(Bookmark->Location);
	Client->SetViewRotation(Bookmark->Rotation);
	Client->Invalidate();
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ViewportToJson(Client);
	Payload->SetNumberField(TEXT("index"), Index);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSaveBookmark(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Error;
	int32 Index = 0;
	if (!_LevelHandler::ReadBookmarkIndex(Params, Index, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}
	AWorldSettings* Settings = World->GetWorldSettings();
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("BookmarkUnavailable"), TEXT("The world has no world settings"));
	}
	if (World->PersistentLevel && FLevelUtils::IsLevelLocked(World->PersistentLevel))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The persistent level is locked"));
	}
	if (Index >= Settings->GetMaxNumberOfBookmarks())
	{
		return FUnrealMCPResult::Error(TEXT("BookmarkUnavailable"), TEXT("The bookmark slot is outside the world's bookmark list"));
	}
	const TArray<UBookmarkBase*>& Stored = Settings->GetBookmarks();
	if (Stored.IsValidIndex(Index) && Stored[Index] && !Stored[Index]->IsA(UBookMark::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("BookmarkUnavailable"), TEXT("The bookmark slot is not a camera bookmark"));
	}
	const UBookMark* Existing =
		Stored.IsValidIndex(Index) ? Cast<UBookMark>(Stored[Index]) : nullptr;
	TSharedPtr<FJsonObject> PreviousBookmark;
	if (Existing)
	{
		PreviousBookmark = MakeShared<FJsonObject>();
		PreviousBookmark->SetObjectField(
			TEXT("location"), FUnrealMCPUtils::VectorToJson(Existing->Location));
		PreviousBookmark->SetObjectField(
			TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Existing->Rotation));
	}
	const bool bOverwrite = FUnrealMCPUtils::GetBoolParam(Params, TEXT("overwrite"), false);
	if (Existing && !bOverwrite)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("index"), Index);
		Details->SetObjectField(TEXT("previous"), PreviousBookmark);
		return FUnrealMCPResult::Error(
			TEXT("BookmarkExists"),
			FString::Printf(
				TEXT("Bookmark %d is already set; pass overwrite=true to replace it"),
				Index),
			Details);
	}
	const bool bNeedsCreate = !Stored.IsValidIndex(Index) || !Stored[Index];
	if (bNeedsCreate && (!Settings->GetDefaultBookmarkClass() || !Settings->GetDefaultBookmarkClass()->IsChildOf(UBookMark::StaticClass())))
	{
		return FUnrealMCPResult::Error(TEXT("BookmarkUnavailable"), TEXT("The default bookmark class is not a camera bookmark"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SaveBookmark", "Save Bookmark"));
	FUnrealMCPDirtyGuard Guard(World);
	Settings->Modify();
	UBookMark* Bookmark = Cast<UBookMark>(Settings->GetOrAddBookmark(static_cast<uint32>(Index), false));
	if (!Bookmark)
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("BookmarkUnavailable"), TEXT("The bookmark slot could not be saved"));
	}
	Bookmark->Modify();
	Bookmark->Location = Client->GetViewLocation();
	Bookmark->Rotation = Client->GetViewRotation();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::BookmarkToJson(Index, Bookmark);
	Payload->SetBoolField(TEXT("overwrote"), Existing != nullptr);
	if (PreviousBookmark.IsValid())
	{
		Payload->SetObjectField(TEXT("previous"), PreviousBookmark);
	}
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetFolder(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	bool bFolder = false;
	FString Folder;
	FString Error;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("folder"), bFolder, Folder, Error) || !bFolder)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("folder is required") : Error);
	}
	Folder.TrimStartAndEndInline();
	Folder.ReplaceInline(TEXT("\\"), TEXT("/"));
	while (Folder.StartsWith(TEXT("/")))
	{
		Folder.RemoveAt(0, 1, false);
	}
	while (Folder.EndsWith(TEXT("/")))
	{
		Folder.LeftChopInline(1, false);
	}
	const bool bRecursive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("recursive"), false);
	FString Code;
	TArray<TSharedPtr<FJsonObject>> ActorObjects;
	TArray<AActor*> Actors;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, ActorObjects, Code, Error)
		|| !_LevelHandler::ResolveActors(World, ActorObjects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<AActor*> Affected;
	for (AActor* Actor : Actors)
	{
		if (bRecursive)
		{
			_LevelHandler::CollectAttachedActors(Actor, Affected);
		}
		else if (!Affected.Contains(Actor))
		{
			Affected.Add(Actor);
		}
	}
	for (AActor* Actor : Affected)
	{
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("The level containing '%s' is locked"), *Actor->GetName()));
		}
	}

	const FName FolderPath = Folder.IsEmpty() ? NAME_None : FName(*Folder);
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorFolder", "Set Actor Folder"));
	for (AActor* Actor : Actors)
	{
		if (bRecursive)
		{
			Actor->SetFolderPath_Recursively(FolderPath);
		}
		else
		{
			Actor->SetFolderPath(FolderPath);
		}
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("folder"), Folder);
	Payload->SetBoolField(TEXT("recursive"), bRecursive);
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
		World,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
		Code,
		Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ComponentFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	UActorComponent* OnlyComponent = _LevelHandler::ResolveComponentFilter(Actor, ComponentFilter, Code, Error);
	if (!ComponentFilter.IsEmpty() && !OnlyComponent)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<UActorComponent*> Components;
	FUnrealMCPUtils::CollectSortedComponents(Actor, Components);

	struct FSocketRow
	{
		FString Component;
		FString ComponentClass;
		FString Socket;
	};
	TArray<FSocketRow> AllRows;
	for (UActorComponent* Component : Components)
	{
		if (OnlyComponent && Component != OnlyComponent)
		{
			continue;
		}
		const USceneComponent* SceneComponent = Cast<USceneComponent>(Component);
		if (!SceneComponent)
		{
			continue;
		}
		TArray<FName> SocketNames = SceneComponent->GetAllSocketNames();
		SocketNames.Sort(FNameLexicalLess());
		for (const FName& SocketName : SocketNames)
		{
			FSocketRow Row;
			Row.Component = Component->GetName();
			Row.ComponentClass = Component->GetClass() ? Component->GetClass()->GetPathName() : FString();
			Row.Socket = SocketName.ToString();
			AllRows.Add(Row);
		}
	}

	static const TArray<FString> SocketFields = {
		TEXT("component"),
		TEXT("component_class"),
		TEXT("socket"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), SocketFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 Total = AllRows.Num();
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 100, 1000, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);

	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FSocketRow& Row = AllRows[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("component")))
		{
			Json->SetStringField(TEXT("component"), Row.Component);
		}
		if (Fields.Matches(TEXT("component_class")))
		{
			Json->SetStringField(TEXT("component_class"), Row.ComponentClass);
		}
		if (Fields.Matches(TEXT("socket")))
		{
			Json->SetStringField(TEXT("socket"), Row.Socket);
		}
		Values.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Actor->GetName());
	Payload->SetArrayField(TEXT("sockets"), Values);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Values.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleListMaterials(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
		World,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
		Code,
		Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ComponentFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	UActorComponent* OnlyComponent = _LevelHandler::ResolveComponentFilter(Actor, ComponentFilter, Code, Error);
	if (!ComponentFilter.IsEmpty() && !OnlyComponent)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<UActorComponent*> Components;
	FUnrealMCPUtils::CollectSortedComponents(Actor, Components);

	struct FMaterialRow
	{
		FString Component;
		FString ComponentClass;
		int32 Index = 0;
		FString Slot;
		FString Material;
		FString MaterialName;
	};
	TArray<FMaterialRow> AllRows;
	for (UActorComponent* Component : Components)
	{
		if (OnlyComponent && Component != OnlyComponent)
		{
			continue;
		}
		const UMeshComponent* MeshComponent = Cast<UMeshComponent>(Component);
		if (!MeshComponent)
		{
			continue;
		}
		const TArray<FName> SlotNames = MeshComponent->GetMaterialSlotNames();
		const int32 MaterialCount = MeshComponent->GetNumMaterials();
		for (int32 MaterialIndex = 0; MaterialIndex < MaterialCount; ++MaterialIndex)
		{
			const UMaterialInterface* Material = MeshComponent->GetMaterial(MaterialIndex);
			FMaterialRow Row;
			Row.Component = Component->GetName();
			Row.ComponentClass = Component->GetClass() ? Component->GetClass()->GetPathName() : FString();
			Row.Index = MaterialIndex;
			Row.Slot = SlotNames.IsValidIndex(MaterialIndex) ? SlotNames[MaterialIndex].ToString() : FString();
			Row.Material = Material ? Material->GetPathName() : FString();
			Row.MaterialName = Material ? Material->GetName() : FString();
			AllRows.Add(Row);
		}
	}

	static const TArray<FString> MaterialFields = {
		TEXT("component"),
		TEXT("component_class"),
		TEXT("index"),
		TEXT("slot"),
		TEXT("material"),
		TEXT("material_name"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), MaterialFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 Total = AllRows.Num();
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 100, 1000, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);

	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(FMath::Max(0, End - Start));
	for (int32 RowIndex = Start; RowIndex < End; ++RowIndex)
	{
		const FMaterialRow& Row = AllRows[RowIndex];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("component")))
		{
			Json->SetStringField(TEXT("component"), Row.Component);
		}
		if (Fields.Matches(TEXT("component_class")))
		{
			Json->SetStringField(TEXT("component_class"), Row.ComponentClass);
		}
		if (Fields.Matches(TEXT("index")))
		{
			Json->SetNumberField(TEXT("index"), Row.Index);
		}
		if (Fields.Matches(TEXT("slot")))
		{
			Json->SetStringField(TEXT("slot"), Row.Slot);
		}
		if (Fields.Matches(TEXT("material")))
		{
			Json->SetStringField(TEXT("material"), Row.Material);
		}
		if (Fields.Matches(TEXT("material_name")))
		{
			Json->SetStringField(TEXT("material_name"), Row.MaterialName);
		}
		Values.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Actor->GetName());
	Payload->SetArrayField(TEXT("materials"), Values);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Values.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	return FUnrealMCPResult::Ok(Payload);
}
