// Methods split out of UnrealMCPPieHandler.cpp as an independent translation unit.
#include "Handlers/Levels/UnrealMCPPieHandler.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/ActorComponent.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/ExpandableArea.h"
#include "Components/Image.h"
#include "Components/InputKeySelector.h"
#include "Components/InvalidationBox.h"
#include "Components/ListView.h"
#include "Components/RetainerBox.h"
#include "Components/MenuAnchor.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/ScaleBox.h"
#include "Components/SafeZone.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/TreeView.h"
#include "Components/MeshComponent.h"
#include "Components/PanelWidget.h"
#include "Components/PrimitiveComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WindowTitleBarArea.h"
#include "Materials/MaterialInterface.h"
#include "Framework/Text/TextLayout.h"
#include "Types/SlateEnums.h"
#include "Engine/Selection.h"
#include "Engine/DataTable.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorBuildUtils.h"
#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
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
#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

FUnrealMCPResult FUnrealMCPPieHandler::HandleSetCamera(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Mode = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("actor")).ToLower();
	if (Mode != TEXT("actor") && Mode != TEXT("pawn") && Mode != TEXT("restore"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("mode must be actor, pawn, or restore"),
			[&]()
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("mode"));
				Details->SetArrayField(
					TEXT("allowed"),
					{MakeShared<FJsonValueString>(TEXT("actor")),
					 MakeShared<FJsonValueString>(TEXT("pawn")),
					 MakeShared<FJsonValueString>(TEXT("restore"))});
				return Details;
			}());
	}

	int32 PlayerIndex = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("player_index"), 0, 0, MAX_int32, PlayerIndex, ParamReadError0))
	{
		return ParamReadError0;
	}
	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, PlayerIndex);
	if (!Controller)
	{
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			FString::Printf(TEXT("Player %d was not found"), PlayerIndex));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("player_index"), PlayerIndex);
	Payload->SetStringField(TEXT("mode"), Mode);

	const float FovBefore = Controller->PlayerCameraManager
		? Controller->PlayerCameraManager->GetFOVAngle()
		: 0.0f;
	Payload->SetNumberField(TEXT("fov_before"), FovBefore);
	Payload->SetObjectField(TEXT("camera"), _PieHandler::CameraToJson(Controller));

	if (Mode == TEXT("restore"))
	{
		_PieHandler::FPieCameraSnapshot Snapshot;
		bool bFound = false;
		if (const _PieHandler::FPieCameraSnapshot* Existing = _PieHandler::CameraSnapshots.Find(Instance))
		{
			Snapshot = *Existing;
			bFound = true;
		}
		if (bFound && Snapshot.World.IsValid() && Snapshot.World.Get() != World)
		{
			bFound = false;
		}
		if (bFound)
		{
			AActor* Previous = Snapshot.ViewTarget.Get();
			if (Previous && IsValid(Previous))
			{
				Controller->SetViewTargetWithBlend(Previous, 0.0f);
			}
			else if (APawn* Pawn = Controller->GetPawn())
			{
				Controller->SetViewTargetWithBlend(Pawn, 0.0f);
			}
			if (Controller->PlayerCameraManager && Snapshot.Fov > 0.0f)
			{
				Controller->PlayerCameraManager->SetFOV(Snapshot.Fov);
			}
		}
		_PieHandler::CameraSnapshots.Remove(Instance);
		Payload->SetBoolField(TEXT("restored"), bFound);
		Payload->SetNumberField(
			TEXT("fov_after"),
			Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetFOVAngle() : 0.0f);
		Payload->SetObjectField(TEXT("view_target"), _PieHandler::ObjectSummary(Controller->GetViewTarget()));
		Payload->SetObjectField(TEXT("camera"), _PieHandler::CameraToJson(Controller));
		return FUnrealMCPResult::Ok(Payload);
	}

	AActor* Target = nullptr;
	FString Code;
	FString Error;
	if (Mode == TEXT("pawn"))
	{
		Target = Controller->GetPawn();
		if (!Target)
		{
			return FUnrealMCPResult::Error(TEXT("PawnNotFound"), TEXT("The player has no pawn"));
		}
	}
	else
	{
		const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target is required for mode=actor"));
		}
		Target = FUnrealMCPUtils::FindActorByIdentity(World, Name, FString(), Code, Error);
		if (!Target)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}

	double Blend = 0.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("blend"), 0.0, 0.0, 10.0, Blend, ParamReadError1))
	{
		return ParamReadError1;
	}
	const FString BlendFunction = FUnrealMCPUtils::GetStringParam(Params, TEXT("blend_function"), TEXT("linear")).ToLower();
	EViewTargetBlendFunction BlendMode = VTBlend_Linear;
	if (BlendFunction == TEXT("cubic"))
	{
		BlendMode = VTBlend_Cubic;
	}
	else if (BlendFunction == TEXT("ease_in"))
	{
		BlendMode = VTBlend_EaseIn;
	}
	else if (BlendFunction == TEXT("ease_out"))
	{
		BlendMode = VTBlend_EaseOut;
	}
	else if (BlendFunction == TEXT("ease_in_out"))
	{
		BlendMode = VTBlend_EaseInOut;
	}
	else if (BlendFunction != TEXT("linear"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("blend_function must be linear, cubic, ease_in, ease_out, or ease_in_out"));
	}

	if (!_PieHandler::CameraSnapshots.Contains(Instance))
	{
		_PieHandler::FPieCameraSnapshot Snapshot;
		Snapshot.ViewTarget = Controller->GetViewTarget();
		Snapshot.World = World;
		Snapshot.Fov = FovBefore;
		_PieHandler::CameraSnapshots.Add(Instance, Snapshot);
	}

	AActor* Previous = Controller->GetViewTarget();
	Controller->SetViewTargetWithBlend(Target, static_cast<float>(Blend), BlendMode, 0.0f, false);

	const bool bHasFov = Params.IsValid() && Params->HasField(TEXT("fov"));
	if (bHasFov)
	{
		const double Fov = FUnrealMCPUtils::GetNumberParam(Params, TEXT("fov"), 90.0);
		if (Fov < 5.0 || Fov > 170.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fov must be from 5 to 170"));
		}
		if (Controller->PlayerCameraManager)
		{
			Controller->PlayerCameraManager->SetFOV(static_cast<float>(Fov));
		}
	}

	Payload->SetObjectField(TEXT("view_target"), _PieHandler::ObjectSummary(Target));
	Payload->SetObjectField(TEXT("previous_view_target"), _PieHandler::ObjectSummary(Previous));
	Payload->SetBoolField(TEXT("restored"), false);
	Payload->SetNumberField(TEXT("blend"), Blend);
	Payload->SetStringField(TEXT("blend_function"), BlendFunction);
	Payload->SetNumberField(
		TEXT("fov_after"),
		Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetFOVAngle() : 0.0f);
	Payload->SetObjectField(TEXT("camera"), _PieHandler::CameraToJson(Controller));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetWorldState(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);

	TSharedPtr<FJsonObject> WorldJson = MakeShared<FJsonObject>();
	WorldJson->SetStringField(TEXT("name"), World->GetName());
	if (World->PersistentLevel && World->PersistentLevel->GetOutermost())
	{
		WorldJson->SetStringField(TEXT("map"), World->PersistentLevel->GetOutermost()->GetName());
	}
	WorldJson->SetStringField(TEXT("net_mode"), _PieHandler::NetModeName(World->GetNetMode()));
	WorldJson->SetNumberField(TEXT("time_seconds"), World->GetTimeSeconds());
	WorldJson->SetBoolField(TEXT("begun_play"), World->HasBegunPlay());
	WorldJson->SetBoolField(TEXT("game_paused"), World->IsPaused());
	if (const AWorldSettings* Settings = World->GetWorldSettings())
	{
		WorldJson->SetNumberField(TEXT("time_dilation"), Settings->TimeDilation);
	}
	Payload->SetObjectField(TEXT("world"), WorldJson);

	Payload->SetObjectField(TEXT("game_mode"), _PieHandler::ObjectSummary(World->GetAuthGameMode()));
	Payload->SetObjectField(TEXT("game_state"), _PieHandler::ObjectSummary(World->GetGameState()));
	Payload->SetObjectField(TEXT("game_instance"), _PieHandler::ObjectSummary(World->GetGameInstance()));

	TArray<TSharedPtr<FJsonValue>> Players;
	int32 PlayerTotal = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		++PlayerTotal;
		if (Players.Num() >= 16)
		{
			continue;
		}
		APlayerController* Controller = It->Get();
		if (!Controller)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Players.Num());
		Row->SetObjectField(TEXT("controller"), _PieHandler::ObjectSummary(Controller));
		Row->SetObjectField(TEXT("pawn"), _PieHandler::ObjectSummary(Controller->GetPawn()));
		if (const APlayerState* PlayerState = Controller->PlayerState)
		{
			TSharedPtr<FJsonObject> StateJson = MakeShared<FJsonObject>();
			StateJson->SetStringField(TEXT("name"), PlayerState->GetName());
			StateJson->SetStringField(
				TEXT("class"),
				PlayerState->GetClass() ? PlayerState->GetClass()->GetPathName() : FString());
			StateJson->SetStringField(TEXT("player_name"), PlayerState->GetPlayerName());
			StateJson->SetNumberField(TEXT("score"), PlayerState->GetScore());
			StateJson->SetNumberField(TEXT("player_number"), PlayerState->GetPlayerId());
			const FUniqueNetIdRepl& UniqueId = PlayerState->GetUniqueId();
			StateJson->SetStringField(
				TEXT("player_id"),
				UniqueId.IsValid() && UniqueId.GetUniqueNetId().IsValid()
					? UniqueId.GetUniqueNetId()->ToString()
					: FString());
			Row->SetObjectField(TEXT("player_state"), StateJson);
		}
		Players.Add(MakeShared<FJsonValueObject>(Row));
	}
	Payload->SetArrayField(TEXT("players"), Players);
	Payload->SetNumberField(TEXT("player_count"), PlayerTotal);
	Payload->SetBoolField(TEXT("players_truncated"), PlayerTotal > Players.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleSpawnActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	if (Params.IsValid() && (Params->HasField(TEXT("level")) || Params->HasField(TEXT("label"))))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Play worlds do not accept level or label; spawn and rename the actor instead"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name"));
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class_name is required"));
	}
	FString Error;
	UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!Class)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, Error);
	}
	if (Class->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidClass"),
			FString::Printf(TEXT("'%s' is abstract and cannot be spawned"), *Class->GetName()));
	}

	FVector Location = FVector::ZeroVector;
	FVector Scale = FVector::OneVector;
	FRotator Rotation = FRotator::ZeroRotator;
	bool bPresent = false;
	if (!_PieHandler::TryReadVector(Params, TEXT("location"), FVector::ZeroVector, Location, bPresent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("location must be an object with x, y, and z"));
	}
	if (!_PieHandler::TryReadVector(Params, TEXT("scale"), FVector::OneVector, Scale, bPresent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("scale must be an object with x, y, and z"));
	}
	if (!_PieHandler::TryReadRotator(Params, Rotation, bPresent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rotation must be an object with pitch, yaw, and roll"));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(Class, Location, Rotation, SpawnParams);
	if (!Actor)
	{
		return FUnrealMCPResult::Error(
			TEXT("SpawnFailed"),
			FString::Printf(TEXT("Failed to spawn '%s' in the play world"), *ClassName));
	}
	Actor->SetActorScale3D(Scale);

	TArray<FString> Applied;
	const TSharedPtr<FJsonObject> Properties = FUnrealMCPUtils::GetObjectParam(Params, TEXT("properties"));
	if (Properties.IsValid())
	{
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Actor, Properties, Error, &Applied))
		{
			Actor->Destroy();
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	Payload->SetBoolField(TEXT("spawned"), true);
	TArray<TSharedPtr<FJsonValue>> AppliedJson;
	for (const FString& Name : Applied)
	{
		AppliedJson.Add(MakeShared<FJsonValueString>(Name));
	}
	Payload->SetArrayField(TEXT("properties_applied"), AppliedJson);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleDestroyActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Name, FString(), Code, Error);
	if (!Actor)
	{
		if (Code == TEXT("ActorNotFound") && FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false))
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("name"), Name);
			Payload->SetBoolField(TEXT("destroyed"), false);
			Payload->SetBoolField(TEXT("missing"), true);
			_PieHandler::SetInstance(Payload, Instance);
			return FUnrealMCPResult::Ok(Payload);
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bDestroyed = Actor->Destroy();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("destroyed"), bDestroyed || !IsValid(Actor));
	Payload->SetBoolField(TEXT("missing"), false);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleDestroyActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const TArray<TSharedPtr<FJsonValue>>* ActorsJson = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("actors"), ActorsJson) || !ActorsJson)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must be an array of {name}"));
	}
	if (ActorsJson->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must not be empty"));
	}
	if (ActorsJson->Num() > 100)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("actors has %d entries; the limit is 100"), ActorsJson->Num()));
	}

	const bool bIgnoreMissing = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false);
	TArray<TSharedPtr<FJsonValue>> Items;
	int32 Destroyed = 0;
	int32 Missing = 0;
	int32 Failed = 0;
	for (int32 Index = 0; Index < ActorsJson->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Item =
			(*ActorsJson)[Index].IsValid() && (*ActorsJson)[Index]->Type == EJson::Object
				? (*ActorsJson)[Index]->AsObject()
				: nullptr;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetField(TEXT("input"), (*ActorsJson)[Index]);
		if (!Item.IsValid())
		{
			Row->SetBoolField(TEXT("ok"), false);
			Row->SetObjectField(
				TEXT("error"),
				[&]()
				{
					TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
					ErrorJson->SetStringField(TEXT("code"), TEXT("InvalidRequest"));
					ErrorJson->SetStringField(TEXT("message"), TEXT("actor entries must be objects with name"));
					return ErrorJson;
				}());
			++Failed;
			Items.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		const FString Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name"));
		const FString ItemLevel = FUnrealMCPUtils::GetStringParam(Item, TEXT("level"));
		FString Code;
		FString Error;
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Name, ItemLevel, Code, Error);
		if (!Actor)
		{
			if (bIgnoreMissing && Code == TEXT("ActorNotFound"))
			{
				Row->SetBoolField(TEXT("ok"), true);
				Row->SetBoolField(TEXT("missing"), true);
				++Missing;
			}
			else
			{
				Row->SetBoolField(TEXT("ok"), false);
				TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
				ErrorJson->SetStringField(TEXT("code"), Code);
				ErrorJson->SetStringField(TEXT("message"), Error);
				Row->SetObjectField(TEXT("error"), ErrorJson);
				++Failed;
			}
			Items.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		const bool bDestroyed = Actor->Destroy();
		Row->SetBoolField(TEXT("ok"), true);
		Row->SetBoolField(TEXT("destroyed"), bDestroyed || !IsValid(Actor));
		Row->SetStringField(TEXT("name"), Name);
		++Destroyed;
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0);
	Payload->SetNumberField(TEXT("total"), ActorsJson->Num());
	Payload->SetNumberField(TEXT("count"), ActorsJson->Num());
	Payload->SetNumberField(TEXT("destroyed_count"), Destroyed);
	Payload->SetNumberField(TEXT("missing_count"), Missing);
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetBoolField(TEXT("partial"), Failed > 0 && Destroyed > 0);
	Payload->SetArrayField(TEXT("items"), Items);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetObject(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Target = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
	if (Target.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target is required"));
	}

	UObject* Root = nullptr;
	FString TargetKind;
	FString Code;
	FString Error;
	if (Target.StartsWith(TEXT("/")))
	{
		Root = FindObject<UObject>(nullptr, *Target);
		if (!Root)
		{
			return FUnrealMCPResult::Error(
				TEXT("ObjectNotFound"), FString::Printf(TEXT("No object at '%s'"), *Target));
		}
		UWorld* ObjectWorld = nullptr;
		for (UObject* Outer = Root->GetOuter(); Outer; Outer = Outer->GetOuter())
		{
			if (UWorld* Candidate = Cast<UWorld>(Outer))
			{
				ObjectWorld = Candidate;
				break;
			}
		}
		if (ObjectWorld && ObjectWorld != World)
		{
			return FUnrealMCPResult::Error(
				TEXT("ObjectNotFound"),
				FString::Printf(TEXT("'%s' does not belong to the selected play world"), *Target));
		}
		TargetKind = TEXT("object_path");
	}
	else
	{
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World, Target, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
		if (!Actor)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Root = Actor;
		TargetKind = TEXT("actor");
	}

	const FString PropertyPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("property_path"));
	TArray<FString> Segments;
	if (!PropertyPath.IsEmpty())
	{
		PropertyPath.ParseIntoArray(Segments, TEXT("."), true);
	}
	int32 MaxDepth = 4;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 4, 1, 8, MaxDepth, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxProperties = 100;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_properties"), 100, 1, 500, MaxProperties, ParamReadError1))
	{
		return ParamReadError1;
	}
	const TArray<TSharedPtr<FJsonValue>>* PropertyFields = nullptr;
	int32 PropertyOffset = 0;
	int32 PropertyLimit = -1;
	FString PageCode;
	FString PageError;
	TSharedPtr<FJsonObject> PageDetails;
	if (!FUnrealMCPUtils::ReadPropertyPageParams(
			Params, PropertyFields, PropertyOffset, PropertyLimit, PageCode, PageError, PageDetails))
	{
		return FUnrealMCPResult::Error(PageCode, PageError, PageDetails);
	}
	FUnrealMCPResult Result = FUnrealMCPUtils::DescribeObjectPath(
		Root,
		Segments,
		MaxDepth,
		TargetKind,
		PropertyPath,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("object")).ToLower(),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("property")),
		MaxProperties,
		PropertyFields,
		PropertyOffset,
		PropertyLimit);
	if (Result.bOk)
	{
		_PieHandler::SetInstance(Result.Payload, Instance);
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleWidgetAnimation(const TSharedPtr<FJsonObject>& Params) const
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
	UUserWidget* Widget = nullptr;
	FUnrealMCPResult FindError;
	if (!_PieHandler::FindPlayWidget(World, Name, Widget, FindError))
	{
		return FindError;
	}

	const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	if (AnimationName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("animation is required"));
	}
	const UWidgetBlueprintGeneratedClass* GeneratedClass =
		Cast<UWidgetBlueprintGeneratedClass>(Widget->GetClass());
	UWidgetAnimation* Animation = nullptr;
	TArray<FString> Candidates;
	if (GeneratedClass)
	{
		for (UWidgetAnimation* Candidate : GeneratedClass->Animations)
		{
			if (!Candidate)
			{
				continue;
			}
			Candidates.Add(Candidate->GetName());
			const FString CandidateName = Candidate->GetName();
			if (CandidateName.Equals(AnimationName, ESearchCase::IgnoreCase)
				|| CandidateName.Equals(AnimationName + TEXT("_INST"), ESearchCase::IgnoreCase))
			{
				Animation = Candidate;
				break;
			}
		}
	}
	if (!Animation)
	{
		TArray<FString> Suggested = FUnrealMCPUtils::SuggestNameMatches(Candidates, AnimationName, 5);
		return FUnrealMCPResult::Error(
			TEXT("AnimationNotFound"),
			FString::Printf(TEXT("No widget animation named '%s'"), *AnimationName),
			FUnrealMCPUtils::NotFoundDetails(TEXT("animation"), AnimationName, Suggested));
	}

	FString Action = FUnrealMCPUtils::GetStringParam(Params, TEXT("action"), TEXT("play")).ToLower();
	static const TArray<FString> AllowedActions = {
		TEXT("play"), TEXT("stop"), TEXT("pause"), TEXT("resume"), TEXT("reverse"), TEXT("seek")};
	if (!AllowedActions.Contains(Action))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("action must be play, stop, pause, resume, reverse, or seek"));
	}
	const double RawStart = FUnrealMCPUtils::GetNumberParam(Params, TEXT("start_at_time"), 0.0);
	if (RawStart < 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start_at_time must be >= 0"));
	}
	const int32 Loops = FUnrealMCPUtils::GetIntParam(Params, TEXT("loops"), 1);
	if (Loops < 0 || Loops > 10000)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("loops must be from 0 to 10000"));
	}
	const FString PlayMode = FUnrealMCPUtils::GetStringParam(Params, TEXT("play_mode"), TEXT("forward")).ToLower();
	if (PlayMode != TEXT("forward") && PlayMode != TEXT("reverse"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("play_mode must be forward or reverse"));
	}
	const double Speed = FUnrealMCPUtils::GetNumberParam(Params, TEXT("speed"), 1.0);
	if (Speed < 0.01 || Speed > 100.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("speed must be from 0.01 to 100"));
	}
	const bool bRestoreState = FUnrealMCPUtils::GetBoolParam(Params, TEXT("restore_state"), false);
	const bool bHasEnd = Params.IsValid() && Params->HasField(TEXT("end_at_time"));
	const double RawEnd = FUnrealMCPUtils::GetNumberParam(Params, TEXT("end_at_time"), 0.0);
	if (bHasEnd)
	{
		if (Action != TEXT("play") && Action != TEXT("resume"))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("end_at_time is only supported by play and resume"));
		}
		if (RawEnd <= RawStart)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("end_at_time must be greater than start_at_time"));
		}
	}

	const bool bPlayingBefore = Widget->IsAnimationPlaying(Animation);
	const float TimeBefore = Widget->GetAnimationCurrentTime(Animation);
	const EUMGSequencePlayMode::Type Mode = PlayMode == TEXT("reverse")
		? EUMGSequencePlayMode::Reverse
		: EUMGSequencePlayMode::Forward;
	if (Action == TEXT("play"))
	{
		if (bHasEnd)
		{
			Widget->PlayAnimationTimeRange(
				Animation,
				static_cast<float>(RawStart),
				static_cast<float>(RawEnd),
				Loops,
				Mode,
				static_cast<float>(Speed),
				bRestoreState);
		}
		else
		{
			Widget->PlayAnimation(
				Animation,
				static_cast<float>(RawStart),
				Loops,
				Mode,
				static_cast<float>(Speed),
				bRestoreState);
		}
	}
	else if (Action == TEXT("resume"))
	{
		if (bHasEnd)
		{
			Widget->PlayAnimationTimeRange(
				Animation,
				TimeBefore,
				static_cast<float>(RawEnd),
				Loops,
				Mode,
				static_cast<float>(Speed),
				bRestoreState);
		}
		else
		{
			Widget->PlayAnimation(
				Animation,
				TimeBefore,
				Loops,
				Mode,
				static_cast<float>(Speed),
				bRestoreState);
		}
	}
	else if (Action == TEXT("seek"))
	{
		Widget->SetAnimationCurrentTime(Animation, static_cast<float>(RawStart));
	}
	else if (Action == TEXT("reverse"))
	{
		Widget->PlayAnimationReverse(Animation, static_cast<float>(Speed), bRestoreState);
	}
	else if (Action == TEXT("pause"))
	{
		Widget->PauseAnimation(Animation);
	}
	else
	{
		Widget->StopAnimation(Animation);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> WidgetJson = MakeShared<FJsonObject>();
	WidgetJson->SetStringField(TEXT("name"), Widget->GetName());
	WidgetJson->SetStringField(TEXT("path"), _PieHandler::WidgetPath(Widget));
	WidgetJson->SetStringField(
		TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
	Payload->SetObjectField(TEXT("widget"), WidgetJson);
	Payload->SetStringField(TEXT("animation"), Animation->GetName());
	Payload->SetStringField(TEXT("action"), Action);
	Payload->SetBoolField(TEXT("is_playing_before"), bPlayingBefore);
	Payload->SetBoolField(TEXT("is_playing_after"), Widget->IsAnimationPlaying(Animation));
	Payload->SetNumberField(TEXT("current_time_before"), TimeBefore);
	Payload->SetNumberField(TEXT("current_time_after"), Widget->GetAnimationCurrentTime(Animation));
	Payload->SetNumberField(TEXT("start_at_time"), RawStart);
	if (bHasEnd)
	{
		Payload->SetNumberField(TEXT("end_at_time"), RawEnd);
	}
	Payload->SetNumberField(TEXT("loops"), Loops);
	Payload->SetStringField(TEXT("play_mode"), PlayMode);
	Payload->SetNumberField(TEXT("speed"), Speed);
	Payload->SetBoolField(TEXT("restore_state"), bRestoreState);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

#include "Handlers/Levels/UnrealMCPPieHandlerRuntime.inl"
