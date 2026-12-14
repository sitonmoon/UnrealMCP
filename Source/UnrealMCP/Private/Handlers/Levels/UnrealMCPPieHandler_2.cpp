#include "Handlers/Levels/UnrealMCPPieHandler.h"
#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/ActorComponent.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ListView.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/MeshComponent.h"
#include "Components/PanelWidget.h"
#include "Components/PrimitiveComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Engine/Selection.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorBuildUtils.h"
#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "HAL/IConsoleManager.h"
#include "IAssetViewport.h"
#include "Kismet/GameplayStatics.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Slate/SceneViewport.h"
#include "InputCoreTypes.h"
#include "Widgets/SViewport.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPPieHandler::HandleSetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("value")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _PieHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonValue> ReadBack;
	if (FUnrealMCPUtils::HasPropertyPathSyntax(PropertyName))
	{
		FString PathCode;
		FString PathError;
		TSharedPtr<FJsonObject> PathDetails;
		if (!FUnrealMCPUtils::WritePropertyPathValue(
				Target,
				PropertyName,
				Params->TryGetField(TEXT("value")),
				8,
				PathCode,
				PathError,
				&PathDetails))
		{
			return FUnrealMCPResult::Error(PathCode, PathError, PathDetails);
		}
		if (!FUnrealMCPUtils::ReadPropertyPathValue(
				Target, PropertyName, 8, ReadBack, PathCode, PathError, &PathDetails))
		{
			ReadBack.Reset();
		}
	}
	else
	{
		TSharedPtr<FJsonObject> Values = MakeShared<FJsonObject>();
		Values->SetField(PropertyName, Params->TryGetField(TEXT("value")));
		if (!FUnrealMCPUtils::SetObjectPropertiesFromJson(Target, Values, Error))
		{
			return FUnrealMCPResult::Error(Error.Contains(TEXT("not editable")) ? TEXT("PropertyNotEditable") : TEXT("InvalidRequest"), Error);
		}

		FUnrealMCPUtils::GetObjectPropertyJson(Target, PropertyName, ReadBack, Error);
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("property"), PropertyName);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	if (ReadBack.IsValid())
	{
		Payload->SetField(TEXT("value"), ReadBack);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListBones(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _PieHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Target);
	if (!Mesh)
	{
		Mesh = FUnrealMCPUtils::FindSkeletalMeshComponent(Actor, FString(), Error);
	}
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(TEXT("SkeletalMeshNotFound"), TEXT("Actor has no SkeletalMeshComponent"));
	}

	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 200, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 NumBones = Mesh->GetNumBones();
	const int32 Start = FMath::Clamp(Offset, 0, NumBones);
	const int32 End = Limit > 0 ? FMath::Min(NumBones, Start + Limit) : NumBones;
	TArray<TSharedPtr<FJsonValue>> Bones;
	Bones.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FName BoneName = Mesh->GetBoneName(Index);
		const FTransform Delta = Mesh->GetDeltaTransformFromRefPose(BoneName, NAME_None);
		TSharedPtr<FJsonObject> BoneJson = MakeShared<FJsonObject>();
		BoneJson->SetNumberField(TEXT("index"), Index);
		BoneJson->SetStringField(TEXT("name"), BoneName.ToString());
		BoneJson->SetStringField(TEXT("parent"), Mesh->GetParentBone(BoneName).ToString());
		BoneJson->SetObjectField(TEXT("delta_from_ref_rotation"), FUnrealMCPUtils::RotatorToJson(Delta.Rotator()));
		Bones.Add(MakeShareable(new FJsonValueObject(BoneJson)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("component"), Mesh->GetName());
	Payload->SetNumberField(TEXT("bone_count"), NumBones);
	Payload->SetArrayField(TEXT("bones"), Bones);
	Payload->SetNumberField(TEXT("total"), NumBones);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Bones.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Bones.Num() < NumBones);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetBoneTransform(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
	if (BoneName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bone is required"));
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _PieHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Target);
	if (!Mesh)
	{
		Mesh = FUnrealMCPUtils::FindSkeletalMeshComponent(Actor, FString(), Error);
	}
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(TEXT("SkeletalMeshNotFound"), TEXT("Actor has no SkeletalMeshComponent"));
	}
	if (Mesh->GetBoneIndex(FName(*BoneName)) == INDEX_NONE)
	{
		TArray<FString> Candidates;
		if (const USkeletalMesh* SkeletalMesh = Mesh->SkeletalMesh)
		{
			const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
			Candidates.Reserve(RefSkeleton.GetNum());
			for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
			{
				Candidates.Add(RefSkeleton.GetBoneName(Index).ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("BoneNotFound"),
			FString::Printf(TEXT("Bone '%s' was not found"), *BoneName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("bone"),
				BoneName,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, BoneName, 5)));
	}

	FString Space = FUnrealMCPUtils::GetStringParam(Params, TEXT("space"), TEXT("world")).ToLower();
	ERelativeTransformSpace TransformSpace = RTS_World;
	if (Space == TEXT("component"))
	{
		TransformSpace = RTS_Component;
	}
	else if (Space == TEXT("local") || Space == TEXT("parent"))
	{
		TransformSpace = RTS_ParentBoneSpace;
	}
	else if (Space != TEXT("world"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("space must be world, component, or local"));
	}

	const FTransform Transform = Mesh->GetSocketTransform(FName(*BoneName), TransformSpace);
	const FTransform Delta = Mesh->GetDeltaTransformFromRefPose(FName(*BoneName), NAME_None);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("component"), Mesh->GetName());
	Payload->SetStringField(TEXT("bone"), BoneName);
	Payload->SetStringField(TEXT("space"), Space);
	Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Transform.GetLocation()));
	Payload->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Transform.Rotator()));
	Payload->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(Transform.GetScale3D()));
	Payload->SetObjectField(TEXT("delta_from_ref_rotation"), FUnrealMCPUtils::RotatorToJson(Delta.Rotator()));
	Payload->SetObjectField(TEXT("delta_from_ref_location"), FUnrealMCPUtils::VectorToJson(Delta.GetLocation()));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleFocusActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	APlayerController* PlayerController = UGameplayStatics::GetPlayerController(World, 0);
	if (!PlayerController)
	{
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			TEXT("No player controller is available"),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("player"),
				TEXT("0"),
				TArray<FString>()));
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("restore"), false))
	{
		AActor* Previous = _PieHandler::PreviousViewTarget.Get();
		ACameraActor* Camera = _PieHandler::FocusCamera.Get();
		if (Previous && IsValid(Previous))
		{
			PlayerController->SetViewTargetWithBlend(Previous, 0.0f);
		}
		else if (APawn* Pawn = PlayerController->GetPawn())
		{
			PlayerController->SetViewTargetWithBlend(Pawn, 0.0f);
		}
		if (Camera && IsValid(Camera))
		{
			Camera->Destroy();
		}
		_PieHandler::FocusCamera.Reset();
		_PieHandler::PreviousViewTarget.Reset();

		TSharedPtr<FJsonObject> RestorePayload = MakeShared<FJsonObject>();
		_PieHandler::SetInstance(RestorePayload, Instance);
		RestorePayload->SetBoolField(TEXT("restored"), true);
		RestorePayload->SetStringField(
			TEXT("previous_view_target"),
			Previous && IsValid(Previous) ? Previous->GetName() : FString());
		RestorePayload->SetStringField(TEXT("camera"), FString());
		return FUnrealMCPResult::Ok(RestorePayload);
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

	FVector Origin = Actor->GetActorLocation();
	FVector Extent = FVector(50.0f);
	if (const USkeletalMeshComponent* Mesh = Actor->FindComponentByClass<USkeletalMeshComponent>())
	{
		const FBoxSphereBounds Bounds = Mesh->Bounds;
		Origin = Bounds.Origin;
		Extent = Bounds.BoxExtent;
	}
	else
	{
		Actor->GetActorBounds(false, Origin, Extent);
	}
	const float Yaw = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("yaw"), 225.0));
	const float Pitch = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("pitch"), -25.0));
	double FovValue = 60.0;
	FUnrealMCPResult FovError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("fov"), 60.0, 5.0, 170.0, FovValue, FovError))
	{
		return FovError;
	}
	const float Fov = static_cast<float>(FovValue);
	const float Radius = FMath::Max(10.0f, Extent.Size());
	const float DefaultDistance = Radius / FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f)) * 1.15f;
	double DistanceValue = static_cast<double>(DefaultDistance);
	FUnrealMCPResult DistanceError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("distance"), static_cast<double>(DefaultDistance), 10.0, 50000.0, DistanceValue, DistanceError))
	{
		return DistanceError;
	}
	const float Distance = static_cast<float>(DistanceValue);
	const FRotator ViewRotation(FMath::Clamp(Pitch, -89.0f, 89.0f), Yaw, 0.0f);
	const FVector CameraLocation = Origin - ViewRotation.Vector() * Distance;

	if (ACameraActor* Previous = _PieHandler::FocusCamera.Get())
	{
		if (IsValid(Previous))
		{
			Previous->Destroy();
		}
		_PieHandler::FocusCamera.Reset();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.ObjectFlags |= RF_Transient;
	ACameraActor* CameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform(ViewRotation, CameraLocation), SpawnParams);
	if (!CameraActor)
	{
		return FUnrealMCPResult::Error(TEXT("CameraSpawnFailed"), TEXT("Failed to spawn the focus camera"));
	}
	CameraActor->SetFlags(RF_Transient);
	if (UCameraComponent* CameraComponent = CameraActor->GetCameraComponent())
	{
		CameraComponent->SetFieldOfView(FMath::Clamp(Fov, 5.0f, 170.0f));
	}
	AActor* CurrentViewTarget = PlayerController->GetViewTarget();
	if (!_PieHandler::FocusCamera.IsValid() || CurrentViewTarget != _PieHandler::FocusCamera.Get())
	{
		_PieHandler::PreviousViewTarget = CurrentViewTarget;
	}
	PlayerController->SetViewTargetWithBlend(CameraActor, 0.0f);
	_PieHandler::FocusCamera = CameraActor;

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetObjectField(TEXT("target"), _PieHandler::ActorToJson(Actor));
	Payload->SetStringField(TEXT("camera"), CameraActor->GetName());
	Payload->SetStringField(
		TEXT("previous_view_target"),
		_PieHandler::PreviousViewTarget.IsValid() ? _PieHandler::PreviousViewTarget->GetName() : FString());
	Payload->SetObjectField(TEXT("camera_location"), FUnrealMCPUtils::VectorToJson(CameraLocation));
	Payload->SetObjectField(TEXT("camera_rotation"), FUnrealMCPUtils::RotatorToJson(ViewRotation));
	Payload->SetNumberField(TEXT("fov"), Fov);
	Payload->SetNumberField(TEXT("distance"), Distance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetEntityInfo(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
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

	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::EntityInfoToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListWidgets(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const TArray<FString> AllowedFields = {
		TEXT("name"),
		TEXT("class"),
		TEXT("class_path"),
		TEXT("path"),
		TEXT("root_widget"),
		TEXT("owner"),
		TEXT("visibility"),
		TEXT("is_enabled"),
		TEXT("render_opacity"),
		TEXT("in_viewport"),
		TEXT("widget_count"),
		TEXT("widget_component"),
		TEXT("geometry"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	bool bIncludeGeometry = false;
	FUnrealMCPResult GeometryParamError;
	if (!FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("include_geometry"), false, bIncludeGeometry, GeometryParamError))
	{
		return GeometryParamError;
	}
	const bool bFieldsRequested = Params.IsValid() && Params->HasField(TEXT("fields"));
	const bool bWantGeometry =
		bIncludeGeometry || (bFieldsRequested && Fields.Matches(TEXT("geometry")));

	int32 MaxWidgets = 500;
	FUnrealMCPResult WidgetsError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_widgets"), 500, 1, 2000, MaxWidgets, WidgetsError))
	{
		return WidgetsError;
	}
	TArray<UUserWidget*> Widgets;
	bool bScanTruncated = false;
	_PieHandler::CollectPlayWidgets(World, MaxWidgets, Widgets, bScanTruncated);

	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	if (!NameFilter.IsEmpty() || !ClassFilter.IsEmpty())
	{
		TArray<UUserWidget*> Matched;
		Matched.Reserve(Widgets.Num());
		for (UUserWidget* Candidate : Widgets)
		{
			if (!Candidate)
			{
				continue;
			}
			if (!NameFilter.IsEmpty() &&
				!Candidate->GetName().Contains(NameFilter, ESearchCase::IgnoreCase) &&
				!Candidate->GetPathName().Contains(NameFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (!ClassFilter.IsEmpty())
			{
				const UClass* CandidateClass = Candidate->GetClass();
				const FString ClassName = CandidateClass ? CandidateClass->GetName() : FString();
				const FString ClassPath = CandidateClass ? CandidateClass->GetPathName() : FString();
				if (!ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase) &&
					!ClassPath.Contains(ClassFilter, ESearchCase::IgnoreCase))
				{
					continue;
				}
			}
			Matched.Add(Candidate);
		}
		Widgets = MoveTemp(Matched);
	}

	const int32 Total = Widgets.Num();
	bool bOffsetPresent = false;
	int32 Offset = 0;
	int32 RawLimit = 50;
	FUnrealMCPResult PageError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 50, 0, 500, RawLimit, PageError))
	{
		return PageError;
	}
	const int32 Limit = RawLimit == 0 ? Total : RawLimit;
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);

	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		UUserWidget* Widget = Widgets[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("name")))
		{
			Row->SetStringField(TEXT("name"), Widget->GetName());
		}
		if (Fields.Matches(TEXT("class")))
		{
			Row->SetStringField(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		}
		if (Fields.Matches(TEXT("class_path")))
		{
			Row->SetStringField(TEXT("class_path"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
		}
		if (Fields.Matches(TEXT("path")))
		{
			Row->SetStringField(TEXT("path"), Widget->GetPathName());
		}
		if (Fields.Matches(TEXT("root_widget")))
		{
			const UWidget* Root = Widget->WidgetTree ? Widget->WidgetTree->RootWidget : nullptr;
			Row->SetStringField(TEXT("root_widget"), Root ? Root->GetName() : FString());
		}
		if (Fields.Matches(TEXT("owner")))
		{
			const APlayerController* Owner = Widget->GetOwningPlayer();
			Row->SetStringField(TEXT("owner"), Owner ? Owner->GetName() : FString());
		}
		if (Fields.Matches(TEXT("visibility")))
		{
			Row->SetStringField(TEXT("visibility"), _PieHandler::WidgetVisibilityName(Widget->GetVisibility()));
		}
		if (Fields.Matches(TEXT("is_enabled")))
		{
			Row->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
		}
		if (Fields.Matches(TEXT("render_opacity")))
		{
			Row->SetNumberField(TEXT("render_opacity"), Widget->GetRenderOpacity());
		}
		if (Fields.Matches(TEXT("in_viewport")))
		{
			Row->SetBoolField(TEXT("in_viewport"), Widget->IsInViewport());
		}
		if (Fields.Matches(TEXT("widget_count")))
		{
			Row->SetNumberField(TEXT("widget_count"), _PieHandler::CountWidgets(Widget));
		}
		if (Fields.Matches(TEXT("widget_component")))
		{
			const TSharedPtr<FJsonObject> ComponentJson =
				_PieHandler::WidgetComponentToJson(Widget);
			if (ComponentJson.IsValid())
			{
				Row->SetObjectField(TEXT("widget_component"), ComponentJson);
			}
		}
		if (bWantGeometry)
		{
			const TSharedPtr<FJsonObject> Geometry =
				_PieHandler::WidgetGeometryToJson(World, Widget);
			if (Geometry.IsValid())
			{
				Row->SetObjectField(TEXT("geometry"), Geometry);
			}
		}
		Values.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("world"), TEXT("pie"));
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetArrayField(TEXT("widgets"), Values);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Values.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total || bScanTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetWidget(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	TArray<UUserWidget*> Widgets;
	bool bScanTruncated = false;
	_PieHandler::CollectPlayWidgets(World, 2000, Widgets, bScanTruncated);

	UUserWidget* Widget = nullptr;
	for (UUserWidget* Candidate : Widgets)
	{
		if (Candidate->GetName() == Name)
		{
			Widget = Candidate;
			break;
		}
	}
	if (!Widget)
	{
		for (UUserWidget* Candidate : Widgets)
		{
			if (Candidate->GetPathName() == Name)
			{
				Widget = Candidate;
				break;
			}
		}
	}
	if (!Widget)
	{
		TArray<FString> Candidates;
		for (const UUserWidget* Candidate : Widgets)
		{
			Candidates.Add(Candidate->GetName());
		}
		const TArray<FString> Suggested = FUnrealMCPUtils::SuggestNameMatches(Candidates, Name, 5);
		return FUnrealMCPResult::Error(
			TEXT("WidgetNotFound"),
			FString::Printf(TEXT("No play-world widget named '%s'"), *Name),
			FUnrealMCPUtils::NotFoundDetails(TEXT("widget"), Name, Suggested));
	}

	const FString RequestedWidget = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	UWidget* PropertyTarget = Widget;
	if (!RequestedWidget.IsEmpty())
	{
		FUnrealMCPResult FindError;
		PropertyTarget = _PieHandler::FindDescendantWidget(Widget, RequestedWidget, FindError);
		if (!PropertyTarget)
		{
			return FindError;
		}
	}

	static const TArray<FString> ScopeValues = {TEXT("root"), TEXT("target")};
	FString Scope;
	FUnrealMCPResult ScopeError;
	if (!FUnrealMCPUtils::ReadEnumParam(
			Params, TEXT("scope"), ScopeValues, TEXT("root"), Scope, ScopeError))
	{
		return ScopeError;
	}
	int32 MaxDepth = 16;
	FUnrealMCPResult MaxDepthError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 16, 1, 64, MaxDepth, MaxDepthError))
	{
		return MaxDepthError;
	}
	const bool bIncludeCommonUi =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_common_ui"), false);
	const bool bIncludeMaterialParameters =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_material_parameters"), false);
	int32 MaxMaterialParameters = 100;
	FUnrealMCPResult MaterialParameterError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params,
			TEXT("max_material_parameters"),
			100,
			1,
			500,
			MaxMaterialParameters,
			MaterialParameterError))
	{
		return MaterialParameterError;
	}
	const bool bTargetScope = Scope == TEXT("target") && !RequestedWidget.IsEmpty();
	UWidget* RootWidget = Widget->WidgetTree ? Widget->WidgetTree->RootWidget : nullptr;
	UWidget* ScopeWidget = bTargetScope
		? PropertyTarget
		: (RootWidget ? RootWidget : Widget);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Widget->GetName());
	Payload->SetStringField(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
	Payload->SetStringField(TEXT("class_path"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
	Payload->SetStringField(TEXT("path"), Widget->GetPathName());
	Payload->SetStringField(TEXT("visibility"), _PieHandler::WidgetVisibilityName(Widget->GetVisibility()));
	Payload->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
	Payload->SetNumberField(TEXT("render_opacity"), Widget->GetRenderOpacity());
	{
		TSharedPtr<FJsonObject> RenderScale = MakeShared<FJsonObject>();
		RenderScale->SetNumberField(TEXT("x"), Widget->RenderTransform.Scale.X);
		RenderScale->SetNumberField(TEXT("y"), Widget->RenderTransform.Scale.Y);
		Payload->SetObjectField(TEXT("render_scale"), RenderScale);
		TSharedPtr<FJsonObject> RenderPivot = MakeShared<FJsonObject>();
		RenderPivot->SetNumberField(TEXT("x"), Widget->RenderTransformPivot.X);
		RenderPivot->SetNumberField(TEXT("y"), Widget->RenderTransformPivot.Y);
		Payload->SetObjectField(TEXT("render_pivot"), RenderPivot);
		Payload->SetNumberField(TEXT("render_angle"), Widget->GetRenderTransformAngle());
	}
	Payload->SetBoolField(TEXT("in_viewport"), Widget->IsInViewport());
	const APlayerController* Owner = Widget->GetOwningPlayer();
	Payload->SetStringField(TEXT("owner"), Owner ? Owner->GetName() : FString());
	Payload->SetNumberField(TEXT("widget_count"), _PieHandler::CountWidgets(Widget));
	const TSharedPtr<FJsonObject> ComponentJson = _PieHandler::WidgetComponentToJson(Widget);
	if (ComponentJson.IsValid())
	{
		Payload->SetObjectField(TEXT("widget_component"), ComponentJson);
	}
	_PieHandler::SetInstance(Payload, Instance);

	if (bIncludeCommonUi)
	{
		_PieHandler::AppendCommonUiControlJson(PropertyTarget, Payload);
	}
	if (bIncludeMaterialParameters)
	{
		const TSharedPtr<FJsonObject> MaterialParameters =
			_PieHandler::RuntimeMaterialParametersToJson(PropertyTarget, MaxMaterialParameters);
		if (MaterialParameters.IsValid())
		{
			Payload->SetObjectField(TEXT("material_parameters"), MaterialParameters);
		}
	}

	const bool bIncludeGeometry =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_geometry"), false);
	if (bIncludeGeometry)
	{
		const TSharedPtr<FJsonObject> Geometry =
			_PieHandler::WidgetGeometryToJson(World, PropertyTarget);
		if (Geometry.IsValid())
		{
			Payload->SetObjectField(TEXT("geometry"), Geometry);
		}
		if (PropertyTarget != Widget)
		{
			const TSharedPtr<FJsonObject> RootGeometry =
				_PieHandler::WidgetGeometryToJson(World, Widget);
			if (RootGeometry.IsValid())
			{
				Payload->SetObjectField(TEXT("root_geometry"), RootGeometry);
			}
		}
		TSharedPtr<FJsonObject> GeometryTarget = MakeShared<FJsonObject>();
		GeometryTarget->SetStringField(TEXT("name"), PropertyTarget->GetName());
		GeometryTarget->SetStringField(
			TEXT("path"), _PieHandler::WidgetPath(PropertyTarget));
		Payload->SetObjectField(TEXT("geometry_target"), GeometryTarget);
	}
	{
		TSharedPtr<FJsonObject> ScopeJson = MakeShared<FJsonObject>();
		ScopeJson->SetStringField(
			TEXT("kind"), bTargetScope ? TEXT("target") : TEXT("root"));
		ScopeJson->SetStringField(TEXT("widget"), bTargetScope ? RequestedWidget : FString());
		ScopeJson->SetStringField(TEXT("path"), _PieHandler::WidgetPath(ScopeWidget));
		ScopeJson->SetNumberField(TEXT("max_depth"), MaxDepth);
		Payload->SetObjectField(TEXT("scope"), ScopeJson);
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_focus"), false))
	{
		const TSharedPtr<FJsonObject> Focus = _PieHandler::WidgetFocusToJson(World, PropertyTarget);
		if (Focus.IsValid())
		{
			Payload->SetObjectField(TEXT("focus"), Focus);
		}
	}
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_navigation"), false))
	{
		const TSharedPtr<FJsonObject> Navigation =
			_PieHandler::WidgetNavigationToJson(PropertyTarget);
		if (Navigation.IsValid())
		{
			Payload->SetObjectField(TEXT("navigation"), Navigation);
		}
	}
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_entries"), false))
	{
		bool bOffsetPresent = false;
		int32 EntryOffset = 0;
		int32 EntryLimit = 100;
		int32 MaxEntries = 200;
		FUnrealMCPResult EntryError;
		if (!FUnrealMCPUtils::ReadOptionalInt(
				Params, TEXT("entry_offset"), 0, MAX_int32, bOffsetPresent, EntryOffset, EntryError)
			|| !FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("entry_limit"), 100, 0, 500, EntryLimit, EntryError)
			|| !FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_entries"), 200, 1, 1000, MaxEntries, EntryError))
		{
			return EntryError;
		}
		bool bEntriesTruncated = false;
		const TSharedPtr<FJsonObject> ListView = _PieHandler::ListViewToJson(
			World,
			PropertyTarget,
			EntryOffset,
			EntryLimit,
			MaxEntries,
			bIncludeGeometry,
			bEntriesTruncated);
		if (ListView.IsValid())
		{
			Payload->SetObjectField(TEXT("list_view"), ListView);
		}
	}

	int32 MaxTexts = 200;
	FUnrealMCPResult TextsError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_texts"), 200, 1, 1000, MaxTexts, TextsError))
	{
		return TextsError;
	}
	TArray<TSharedPtr<FJsonValue>> Texts;
	int32 TextTotal = 0;
	bool bTextsTruncated = false;
	bool bTextsDepthTruncated = false;
	if (ScopeWidget)
	{
		_PieHandler::CollectTexts(
			ScopeWidget,
			Texts,
			TextTotal,
			MaxTexts,
			bTextsTruncated,
			MaxDepth,
			bTextsDepthTruncated);
	}
	Payload->SetArrayField(TEXT("texts"), Texts);
	Payload->SetNumberField(TEXT("texts_total"), TextTotal);
	Payload->SetBoolField(TEXT("texts_truncated"), bTextsTruncated);
	Payload->SetBoolField(TEXT("texts_depth_truncated"), bTextsDepthTruncated);

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_tree"), false))
	{
		int32 MaxWidgets = 300;
		FUnrealMCPResult WidgetsError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_widgets"), 300, 1, 1000, MaxWidgets, WidgetsError))
		{
			return WidgetsError;
		}
		TArray<TSharedPtr<FJsonValue>> Tree;
		bool bTreeTruncated = false;
		bool bTreeDepthTruncated = false;
		if (ScopeWidget)
		{
			_PieHandler::CollectWidgetTree(
				ScopeWidget,
				FString(),
				0,
				MaxWidgets,
				Tree,
				bTreeTruncated,
				bIncludeGeometry ? World : nullptr,
				MaxDepth,
				bTreeDepthTruncated);
		}
		Payload->SetArrayField(TEXT("tree"), Tree);
		Payload->SetBoolField(TEXT("tree_truncated"), bTreeTruncated);
		Payload->SetBoolField(TEXT("tree_depth_truncated"), bTreeDepthTruncated);
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_controls"), false))
	{
		int32 MaxControls = 200;
		FUnrealMCPResult ControlsError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_controls"), 200, 1, 500, MaxControls, ControlsError))
		{
			return ControlsError;
		}
		TArray<TSharedPtr<FJsonValue>> Controls;
		int32 ControlTotal = 0;
		bool bControlsTruncated = false;
		if (ScopeWidget)
		{
			TArray<UWidget*> ControlWidgets;
			bool bControlsScanTruncated = false;
			bool bDepthTruncated = false;
			_PieHandler::CollectControlWidgets(
				ScopeWidget,
				MaxControls,
				ControlWidgets,
				MaxDepth,
				bControlsScanTruncated,
				bDepthTruncated);
			ControlTotal = ControlWidgets.Num();
			bControlsTruncated = bControlsScanTruncated || bDepthTruncated;
			for (int32 Index = 0; Index < ControlWidgets.Num(); ++Index)
			{
				Controls.Add(MakeShared<FJsonValueObject>(
					_PieHandler::ControlToJson(ControlWidgets[Index], Index)));
			}
		}
		Payload->SetArrayField(TEXT("controls"), Controls);
		Payload->SetNumberField(TEXT("controls_total"), ControlTotal);
		Payload->SetBoolField(TEXT("controls_truncated"), bControlsTruncated);

		TArray<TSharedPtr<FJsonValue>> Animations;
		int32 AnimationTotal = 0;
		bool bAnimationsTruncated = false;
		if (const UWidgetBlueprintGeneratedClass* GeneratedClass =
				Cast<UWidgetBlueprintGeneratedClass>(Widget->GetClass()))
		{
			for (UWidgetAnimation* Animation : GeneratedClass->Animations)
			{
				if (!Animation)
				{
					continue;
				}
				++AnimationTotal;
				if (Animations.Num() >= 100)
				{
					bAnimationsTruncated = true;
					continue;
				}
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("name"), Animation->GetName());
				Row->SetNumberField(TEXT("start_time"), Animation->GetStartTime());
				Row->SetNumberField(TEXT("end_time"), Animation->GetEndTime());
				Row->SetBoolField(TEXT("is_playing"), Widget->IsAnimationPlaying(Animation));
				Animations.Add(MakeShared<FJsonValueObject>(Row));
			}
		}
		Payload->SetArrayField(TEXT("animations"), Animations);
		Payload->SetNumberField(TEXT("animations_total"), AnimationTotal);
		Payload->SetBoolField(TEXT("animations_truncated"), bAnimationsTruncated);
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false))
	{
		int32 MaxProperties = 100;
		FUnrealMCPResult PropertiesError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_properties"), 100, 1, 500, MaxProperties, PropertiesError))
		{
			return PropertiesError;
		}
		TSharedPtr<FJsonObject> AllProperties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(PropertyTarget, AllProperties, PropertyError))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyReadFailed"), PropertyError);
		}
		TSharedPtr<FJsonObject> PropertyTargetJson = MakeShared<FJsonObject>();
		PropertyTargetJson->SetStringField(TEXT("name"), PropertyTarget->GetName());
		PropertyTargetJson->SetStringField(
			TEXT("class"), PropertyTarget->GetClass() ? PropertyTarget->GetClass()->GetName() : FString());
		PropertyTargetJson->SetStringField(TEXT("path"), _PieHandler::WidgetPath(PropertyTarget));
		Payload->SetObjectField(TEXT("property_target"), PropertyTargetJson);
		TArray<FString> Keys;
		AllProperties->Values.GetKeys(Keys);
		Keys.Sort();
		if (Params.IsValid() && Params->HasField(TEXT("property_fields")))
		{
			const TArray<TSharedPtr<FJsonValue>>* FieldValues = nullptr;
			if (!Params->TryGetArrayField(TEXT("property_fields"), FieldValues)
				|| !FieldValues
				|| FieldValues->Num() == 0)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("property_fields must be a non-empty array"));
			}
			bool bAll = false;
			TSet<FString> Wanted;
			for (const TSharedPtr<FJsonValue>& Value : *FieldValues)
			{
				FString Field;
				if (!Value.IsValid() || !Value->TryGetString(Field) || Field.IsEmpty())
				{
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("property_fields entries must be strings"));
				}
				if (Field == TEXT("*"))
				{
					bAll = true;
					continue;
				}
				Wanted.Add(Field);
			}
			if (!bAll)
			{
				TArray<FString> Unknown;
				for (const FString& Field : Wanted)
				{
					if (!AllProperties->Values.Contains(Field))
					{
						Unknown.Add(Field);
					}
				}
				if (Unknown.Num() > 0)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("property_fields"));
					Details->SetStringField(TEXT("unknown"), FString::Join(Unknown, TEXT(", ")));
					TArray<TSharedPtr<FJsonValue>> Allowed;
					for (int32 AllowedIndex = 0;
						AllowedIndex < FMath::Min(20, Keys.Num());
						++AllowedIndex)
					{
						Allowed.Add(MakeShared<FJsonValueString>(Keys[AllowedIndex]));
					}
					Details->SetArrayField(TEXT("allowed"), Allowed);
					return FUnrealMCPResult::Error(
						TEXT("UnknownParameter"),
						FString::Printf(TEXT("Unknown property field '%s'"), *FString::Join(Unknown, TEXT(", "))),
						Details);
				}
				Keys.RemoveAll(
					[&Wanted](const FString& Field)
					{
						return !Wanted.Contains(Field);
					});
			}
		}
		bool bPropertyOffsetPresent = false;
		int32 PropertyOffset = 0;
		FUnrealMCPResult OffsetError;
		if (!FUnrealMCPUtils::ReadOptionalInt(
				Params,
				TEXT("property_offset"),
				0,
				MAX_int32,
				bPropertyOffsetPresent,
				PropertyOffset,
				OffsetError))
		{
			return OffsetError;
		}
		const int32 Total = Keys.Num();
		const int32 Start = FMath::Clamp(PropertyOffset, 0, Total);
		const int32 Count = FMath::Min(MaxProperties, Total - Start);
		TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
		for (int32 Index = Start; Index < Start + Count; ++Index)
		{
			Properties->SetField(Keys[Index], AllProperties->Values[Keys[Index]]);
		}
		Payload->SetObjectField(TEXT("properties"), Properties);
		Payload->SetNumberField(TEXT("properties_count"), Count);
		Payload->SetNumberField(TEXT("properties_total"), Total);
		Payload->SetNumberField(TEXT("property_offset"), Start);
		Payload->SetNumberField(TEXT("property_limit"), MaxProperties);
		Payload->SetBoolField(TEXT("properties_truncated"), Start + Count < Total);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleTrace(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	bool bHasStart = false;
	bool bHasEnd = false;
	FString Error;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("start"), Start, bHasStart, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("end"), End, bHasEnd, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasStart || !bHasEnd)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and end are required"));
	}
	if (Start.Equals(End))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and end must be different"));
	}

	ECollisionChannel Channel = ECC_Visibility;
	if (!FUnrealMCPUtils::ParseTraceChannel(FUnrealMCPUtils::GetStringParam(Params, TEXT("channel")), Channel))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("channel must be visibility, camera, world_static, or world_dynamic"));
	}
	const bool bComplex = FUnrealMCPUtils::GetBoolParam(Params, TEXT("complex"), false);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(PieTrace), bComplex);
	FHitResult Hit;
	World->LineTraceSingleByChannel(Hit, Start, End, Channel, QueryParams);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("hit"), Hit.bBlockingHit);
	if (Hit.bBlockingHit)
	{
		const AActor* HitActor = Hit.GetActor();
		const UPrimitiveComponent* HitComponent = Hit.GetComponent();
		const ULevel* Level = HitActor ? HitActor->GetLevel() : nullptr;
		const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
		const UPhysicalMaterial* PhysicalMaterial = Hit.PhysMaterial.Get();
		Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Hit.Location));
		Payload->SetObjectField(TEXT("normal"), FUnrealMCPUtils::VectorToJson(Hit.Normal));
		Payload->SetNumberField(TEXT("distance"), FVector::Distance(Start, Hit.Location));
		Payload->SetStringField(TEXT("actor"), HitActor ? HitActor->GetName() : FString());
		Payload->SetStringField(TEXT("level"), Package ? Package->GetName() : FString());
		Payload->SetStringField(TEXT("component"), HitComponent ? HitComponent->GetName() : FString());
		Payload->SetStringField(TEXT("bone"), Hit.BoneName.ToString());
		Payload->SetStringField(
			TEXT("physical_material"),
			PhysicalMaterial ? PhysicalMaterial->GetPathName() : FString());
	}
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetMovement(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _PieHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UCharacterMovementComponent* Movement = Cast<UCharacterMovementComponent>(Target);
	if (!Movement && Target == Actor)
	{
		Movement = Actor->FindComponentByClass<UCharacterMovementComponent>();
	}
	if (!Movement)
	{
		TArray<UActorComponent*> Components;
		_PieHandler::SortedComponents(Actor, Components);
		TArray<FString> Candidates;
		for (const UActorComponent* Component : Components)
		{
			Candidates.Add(Component->GetName());
		}
		const FString Requested = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
		const TArray<FString> Suggested = FUnrealMCPUtils::SuggestNameMatches(Candidates, Requested, 5);
		return FUnrealMCPResult::Error(
			TEXT("MovementNotFound"),
			FString::Printf(TEXT("'%s' has no CharacterMovementComponent"), *Actor->GetName()),
			FUnrealMCPUtils::NotFoundDetails(TEXT("movement component"), Requested, Suggested));
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("movement_component"), Movement->GetName());
	const UEnum* ModeEnum = StaticEnum<EMovementMode>();
	Payload->SetStringField(
		TEXT("movement_mode"),
		ModeEnum ? ModeEnum->GetNameStringByValue(static_cast<int64>(Movement->MovementMode)) : FString());
	Payload->SetNumberField(TEXT("custom_mode"), static_cast<double>(Movement->CustomMovementMode));
	Payload->SetBoolField(TEXT("is_falling"), Movement->IsFalling());
	Payload->SetBoolField(TEXT("is_crouching"), Movement->IsCrouching());
	Payload->SetBoolField(TEXT("is_swimming"), Movement->IsSwimming());
	Payload->SetBoolField(TEXT("is_flying"), Movement->IsFlying());
	Payload->SetBoolField(TEXT("is_moving_on_ground"), Movement->IsMovingOnGround());
	Payload->SetObjectField(TEXT("velocity"), FUnrealMCPUtils::VectorToJson(Movement->Velocity));
	Payload->SetNumberField(TEXT("speed"), Movement->Velocity.Size());
	Payload->SetNumberField(TEXT("speed_2d"), Movement->Velocity.Size2D());
	Payload->SetObjectField(
		TEXT("acceleration"), FUnrealMCPUtils::VectorToJson(Movement->GetCurrentAcceleration()));
	Payload->SetNumberField(TEXT("max_walk_speed"), Movement->MaxWalkSpeed);
	Payload->SetNumberField(TEXT("max_fly_speed"), Movement->MaxFlySpeed);
	Payload->SetNumberField(TEXT("max_swim_speed"), Movement->MaxSwimSpeed);
	Payload->SetNumberField(TEXT("gravity_scale"), Movement->GravityScale);
	Payload->SetNumberField(TEXT("ground_friction"), Movement->GroundFriction);
	Payload->SetNumberField(
		TEXT("braking_deceleration_walking"), Movement->BrakingDecelerationWalking);
	Payload->SetNumberField(TEXT("jump_z_velocity"), Movement->JumpZVelocity);
	Payload->SetNumberField(TEXT("air_control"), Movement->AirControl);

	if (Movement->CurrentFloor.bBlockingHit)
	{
		const FHitResult& FloorHit = Movement->CurrentFloor.HitResult;
		const AActor* FloorActor = FloorHit.GetActor();
		const UPrimitiveComponent* FloorComponent = FloorHit.GetComponent();
		TSharedPtr<FJsonObject> Floor = MakeShared<FJsonObject>();
		Floor->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(FloorHit.Location));
		Floor->SetObjectField(TEXT("normal"), FUnrealMCPUtils::VectorToJson(FloorHit.Normal));
		Floor->SetStringField(TEXT("actor"), FloorActor ? FloorActor->GetName() : FString());
		Floor->SetStringField(TEXT("component"), FloorComponent ? FloorComponent->GetName() : FString());
		Floor->SetStringField(TEXT("bone"), FloorHit.BoneName.ToString());
		Payload->SetObjectField(TEXT("floor"), Floor);
	}
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetCollision(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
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
	UPrimitiveComponent* Primitive = _PieHandler::FindPrimitive(
		Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Error);
	if (!Primitive)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
	}
	const ECollisionChannel Channels[] = {
		ECC_Visibility, ECC_Camera, ECC_WorldStatic, ECC_WorldDynamic,
		ECC_Pawn, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible
	};
	const TCHAR* Names[] = {
		TEXT("visibility"), TEXT("camera"), TEXT("world_static"), TEXT("world_dynamic"),
		TEXT("pawn"), TEXT("physics_body"), TEXT("vehicle"), TEXT("destructible")
	};
	TSharedPtr<FJsonObject> Responses = MakeShared<FJsonObject>();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Channels); ++Index)
	{
		Responses->SetStringField(
			Names[Index],
			FUnrealMCPUtils::CollisionResponseToString(
				Primitive->GetCollisionResponseToChannel(Channels[Index])));
	}
	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Primitive->GetName());
	Payload->SetStringField(TEXT("profile"), Primitive->GetCollisionProfileName().ToString());
	Payload->SetStringField(
		TEXT("collision_enabled"),
		FUnrealMCPUtils::CollisionEnabledToString(Primitive->GetCollisionEnabled()));
	Payload->SetObjectField(TEXT("responses"), Responses);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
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
	UActorComponent* OnlyComponent = _PieHandler::ResolveComponentFilter(Actor, ComponentFilter, Code, Error);
	if (!ComponentFilter.IsEmpty() && !OnlyComponent)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<UActorComponent*> Components;
	_PieHandler::SortedComponents(Actor, Components);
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

	const int32 Total = AllRows.Num();
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 100;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, 1000, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0 ? 1000 : RawLimit;
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Values;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FSocketRow& Row = AllRows[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("component"), Row.Component);
		Json->SetStringField(TEXT("component_class"), Row.ComponentClass);
		Json->SetStringField(TEXT("socket"), Row.Socket);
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
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListMaterials(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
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
	UActorComponent* OnlyComponent = _PieHandler::ResolveComponentFilter(Actor, ComponentFilter, Code, Error);
	if (!ComponentFilter.IsEmpty() && !OnlyComponent)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<UActorComponent*> Components;
	_PieHandler::SortedComponents(Actor, Components);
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

	const int32 Total = AllRows.Num();
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 100;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, 1000, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0 ? 1000 : RawLimit;
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Values;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FMaterialRow& Row = AllRows[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("component"), Row.Component);
		Json->SetStringField(TEXT("component_class"), Row.ComponentClass);
		Json->SetNumberField(TEXT("index"), Row.Index);
		Json->SetStringField(TEXT("slot"), Row.Slot);
		Json->SetStringField(TEXT("material"), Row.Material);
		Json->SetStringField(TEXT("material_name"), Row.MaterialName);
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
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}
