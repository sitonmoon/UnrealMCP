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

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetCurrent(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult LevelsPage = _LevelHandler::ReadPage(
		Params, 50, 2000, TEXT("levels_offset"), TEXT("levels_limit"), Offset, Limit);
	if (!LevelsPage.bOk)
	{
		return LevelsPage;
	}
	const FUnrealMCPResult StreamingPage = _LevelHandler::ReadPage(
		Params, 50, 2000, TEXT("streaming_offset"), TEXT("streaming_limit"), Offset, Limit);
	if (!StreamingPage.bOk)
	{
		return StreamingPage;
	}
	return FUnrealMCPResult::Ok(_LevelHandler::BuildCurrentPayload(World, Params));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleListActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString LabelFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("label"));
	const FString TagFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, _LevelHandler::GDefaultActorLimit, _LevelHandler::GMaxActorLimit,
		TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const TArray<FString>& ActorFields = _LevelHandler::ActorFieldNames();
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), ActorFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	UClass* FilterClass = nullptr;
	if (!ClassName.IsEmpty())
	{
		FString ClassError;
		FilterClass = FUnrealMCPUtils::ResolveClass(ClassName, ClassError);
		if (!FilterClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(ClassName, ClassError);
		}
	}

	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* RequestedLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (bLevelSpecified && !RequestedLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
	}

	TArray<AActor*> Matched;
	int32 Scanned = 0;
	FString Stopped;
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 15.0;
	int32 MaxActors = 200000;
	FUnrealMCPResult RangeError;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 15.0, 0.1, 120.0, MaxSeconds, RangeError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_actors"), 200000, 1, 200000, MaxActors, RangeError))
	{
		return RangeError;
	}
	FUnrealMCPUtils::CollectActors(
		World,
		RequestedLevel,
		FilterClass,
		NameFilter,
		LabelFilter,
		TagFilter,
		MaxActors,
		Started + MaxSeconds,
		Matched,
		Scanned,
		Stopped);

	TArray<TSharedPtr<FJsonValue>> Actors;
	const int32 End = FMath::Min(Matched.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Actors.Add(MakeShareable(new FJsonValueObject(_LevelHandler::ActorToJson(Matched[Index], &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetBoolField(TEXT("truncated"), Matched.Num() > End);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetNumberField(TEXT("scanned_actors"), Scanned);
	Payload->SetNumberField(TEXT("max_actors"), MaxActors);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	Payload->SetArrayField(TEXT("actors"), Actors);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSearchActorsByProperty(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	return FUnrealMCPUtils::SearchActorsByProperty(World, Params);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetObject(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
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
				FString::Printf(TEXT("'%s' does not belong to the open editor world"), *Target));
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
	return FUnrealMCPUtils::DescribeObjectPath(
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
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetActor(const TSharedPtr<FJsonObject>& Params) const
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

	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (bHasFields
		&& !FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("fields"), _LevelHandler::ActorFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor, bHasFields ? &Fields : nullptr);
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false))
	{
		TSharedPtr<FJsonObject> Properties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(Actor, Properties, PropertyError))
		{
			return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(PropertyError, TEXT("InvalidRequest")), PropertyError);
		}
		FString PageCode;
		FString PageError;
		TSharedPtr<FJsonObject> PageDetails;
		if (!FUnrealMCPUtils::WritePropertyPage(Properties, Params, Payload, PageCode, PageError, PageDetails))
		{
			return FUnrealMCPResult::Error(PageCode, PageError, PageDetails);
		}
	}
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_components"), false))
	{
		int32 ComponentOffset = 0;
		FUnrealMCPResult ParamReadError0;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("component_offset"), 0, 0, MAX_int32, ComponentOffset, ParamReadError0))
		{
			return ParamReadError0;
		}
		// component_limit 0 keeps the previous behavior: every component up to the 100 cap.
		int32 ComponentLimit = 0;
		FUnrealMCPResult ParamReadError1;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("component_limit"), 0, 0, 100, ComponentLimit, ParamReadError1))
		{
			return ParamReadError1;
		}
		const TArray<FString> ComponentFieldNames = {
			TEXT("name"), TEXT("class"), TEXT("parent"), TEXT("is_root"), TEXT("is_scene"), TEXT("creation")};
		FUnrealMCPJsonFieldSet ComponentFields;
		FString ComponentFieldsError;
		if (!FUnrealMCPUtils::ParseJsonFieldSet(
				Params, TEXT("component_fields"), ComponentFieldNames, ComponentFields, ComponentFieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ComponentFieldsError);
		}
		FUnrealMCPUtils::WriteComponentPage(Actor, Params, ComponentOffset, ComponentLimit, ComponentFields, Payload);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _LevelHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}

	TSharedPtr<FJsonValue> Value;
	if (FUnrealMCPUtils::HasPropertyPathSyntax(PropertyName))
	{
		FString PathCode;
		FString PathError;
		TSharedPtr<FJsonObject> PathDetails;
		if (!FUnrealMCPUtils::ReadPropertyPathValue(
				Target, PropertyName, 8, Value, PathCode, PathError, &PathDetails))
		{
			return FUnrealMCPResult::Error(
				PathCode.IsEmpty()
					? _LevelHandler::PropertyCode(PathError, TEXT("PropertyNotFound"))
					: PathCode,
				PathError,
				PathDetails);
		}
	}
	else if (!FUnrealMCPUtils::EditablePropertyToJson(Target, PropertyName, Value, Error))
	{
		return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(Error, TEXT("PropertyNotFound")), Error);
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("property"), PropertyName);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	Payload->SetField(TEXT("value"), Value);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (!Values.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("values object is required"));
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _LevelHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorProperties", "Set Actor Properties"));
	FUnrealMCPDirtyGuard Guard(World);
	FString PathCode;
	FString PathError;
	TSharedPtr<FJsonObject> PathDetails;
	if (!FUnrealMCPUtils::ApplyObjectPropertiesWithPaths(
			Target, Values, PathCode, PathError, &PathDetails))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(
			PathCode.IsEmpty()
				? _LevelHandler::PropertyCode(PathError, TEXT("SetPropertyFailed"))
				: PathCode,
			PathError,
			PathDetails);
	}
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetTransform(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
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

	FVector Location = Actor->GetActorLocation();
	FRotator Rotation = Actor->GetActorRotation();
	FVector Scale = Actor->GetActorScale3D();
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bLocation && !bRotation && !bScale)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("location, rotation, or scale is required"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorTransform", "Set Actor Transform"));
	Actor->Modify();
	if (bLocation)
	{
		Actor->SetActorLocation(Location);
	}
	if (bRotation)
	{
		Actor->SetActorRotation(Rotation);
	}
	if (bScale)
	{
		Actor->SetActorScale3D(Scale);
	}
	Actor->PostEditMove(true);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSpawnActor(const TSharedPtr<FJsonObject>& Params) const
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
	if (!Class->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is not an Actor class"), *ClassName));
	}
	if (Class->HasAnyClassFlags(CLASS_Abstract))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is abstract"), *ClassName));
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* Level = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (bLevelSpecified && !Level)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
	}
	if (!Level)
	{
		Level = World->GetCurrentLevel() ? World->GetCurrentLevel() : World->PersistentLevel;
	}
	if (!Level)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("The editor world has no current level"));
	}

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	FString TransformError;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, TransformError)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, TransformError)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, TransformError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TransformError);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SpawnActor", "Spawn Actor"));
	FUnrealMCPDirtyGuard Guard(World);
	Level->Modify();

	FActorSpawnParameters SpawnParams;
	SpawnParams.OverrideLevel = Level;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.ObjectFlags = RF_Transactional;
	SpawnParams.bNoFail = true;
	const FTransform Transform(Rotation, Location, Scale);
	AActor* Actor = World->SpawnActor(Class, &Transform, SpawnParams);
	if (!IsValid(Actor))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("SpawnFailed"), FString::Printf(TEXT("Failed to spawn '%s'"), *ClassName));
	}

	const FString Label = FUnrealMCPUtils::GetStringParam(Params, TEXT("label"));
	if (!Label.IsEmpty())
	{
		FActorLabelUtilities::SetActorLabelUnique(Actor, Label);
	}

	FString PropertyError;
	if (!_LevelHandler::ApplyProperties(Actor, FUnrealMCPUtils::GetObjectParam(Params, TEXT("properties")), PropertyError))
	{
		Transaction.Cancel();
		Guard.Restore();
		if (IsValid(Actor))
		{
			World->EditorDestroyActor(Actor, false);
		}
		return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(PropertyError, TEXT("SetPropertyFailed")), PropertyError);
	}

	const TSharedPtr<FJsonObject> Components = FUnrealMCPUtils::GetObjectParam(Params, TEXT("components"));
	if (Components.IsValid())
	{
		for (const auto& Pair : Components->Values)
		{
			FString ComponentError;
			UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, Pair.Key, ComponentError);
			if (!Component)
			{
				Transaction.Cancel();
				Guard.Restore();
				if (IsValid(Actor))
				{
					World->EditorDestroyActor(Actor, false);
				}
				return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), ComponentError);
			}
			const TSharedPtr<FJsonObject>* ComponentValues = nullptr;
			if (!Pair.Value.IsValid() || !Pair.Value->TryGetObject(ComponentValues) || !ComponentValues)
			{
				Transaction.Cancel();
				Guard.Restore();
				if (IsValid(Actor))
				{
					World->EditorDestroyActor(Actor, false);
				}
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("components.%s must be an object"), *Pair.Key));
			}
			if (!_LevelHandler::ApplyProperties(Component, *ComponentValues, PropertyError))
			{
				Transaction.Cancel();
				Guard.Restore();
				if (IsValid(Actor))
				{
					World->EditorDestroyActor(Actor, false);
				}
				return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(PropertyError, TEXT("SetPropertyFailed")), PropertyError);
			}
		}
	}

	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::ActorToJson(Actor));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleDestroyActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	const FString ActorName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, ActorName, LevelPath, Code, Error);
	if (!Actor)
	{
		if (Code == TEXT("ActorNotFound")
			&& FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false))
		{
			TSharedPtr<FJsonObject> MissingPayload = MakeShared<FJsonObject>();
			MissingPayload->SetStringField(TEXT("name"), ActorName);
			MissingPayload->SetStringField(TEXT("level"), LevelPath);
			MissingPayload->SetBoolField(TEXT("destroyed"), false);
			MissingPayload->SetBoolField(TEXT("missing"), true);
			return FUnrealMCPResult::Ok(MissingPayload);
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "DestroyActor", "Destroy Actor"));
	FUnrealMCPDirtyGuard Guard(World);
	if (ULevel* Level = Actor->GetLevel())
	{
		Level->Modify();
	}
	if (!World->EditorDestroyActor(Actor, true))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("DestroyFailed"), FString::Printf(TEXT("Failed to destroy '%s'"), *Payload->GetStringField(TEXT("name"))));
	}
	_LevelHandler::RedrawEditorViewports();
	Payload->SetBoolField(TEXT("destroyed"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleListFunctions(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _LevelHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 Offset = 0;
	int32 Limit = 50;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 50, 1000, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	static const TArray<FString> FunctionFields = {
		TEXT("name"),
		TEXT("pure"),
		TEXT("const"),
		TEXT("call_in_editor"),
		TEXT("parameters"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), FunctionFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	const TArray<TSharedPtr<FJsonValue>> AllFunctions = FUnrealMCPUtils::ListCallableFunctions(Target, &Fields);
	TArray<TSharedPtr<FJsonValue>> Functions;
	const int32 End = FMath::Min(AllFunctions.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Functions.Add(AllFunctions[Index]);
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	Payload->SetArrayField(TEXT("functions"), Functions);
	Payload->SetNumberField(TEXT("functions_total"), AllFunctions.Num());
	Payload->SetNumberField(TEXT("total"), AllFunctions.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Functions.Num());
	Payload->SetBoolField(TEXT("truncated"), AllFunctions.Num() > Offset + Limit);
	Payload->SetBoolField(TEXT("total_exact"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCallFunction(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString FunctionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function"));
	if (FunctionName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("function is required"));
	}

	FString Code;
	FString Error;
	AActor* Actor = nullptr;
	UObject* Target = _LevelHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "CallActorFunction", "Call Actor Function"));
	FUnrealMCPDirtyGuard Guard(World);
	Target->Modify();

	const bool bSuppressDialogs = FUnrealMCPUtils::GetBoolParam(Params, TEXT("suppress_dialogs"), false);
	TArray<_LevelHandler::ModalMessage> Dialogs;
	_LevelHandler::FScopedModalSuppressor Suppressor(Dialogs, bSuppressDialogs);

	FString ResolvedName;
	TSharedPtr<FJsonValue> ReturnValue;
	TSharedPtr<FJsonObject> Outputs;
	TArray<FString> Candidates;
	TSharedPtr<FJsonObject> CallDetails;
	if (!FUnrealMCPUtils::InvokeObjectFunction(
		Target,
		FunctionName,
		FUnrealMCPUtils::GetObjectParam(Params, TEXT("args")),
		ReturnValue,
		Outputs,
		Code,
		Error,
		&ResolvedName,
		&Candidates,
		&CallDetails))
	{
		Transaction.Cancel();
		Guard.Restore();
		if (Code == TEXT("FunctionNotFound"))
		{
			return FUnrealMCPResult::Error(
				Code,
				Error,
				FUnrealMCPUtils::FunctionNotFoundDetails(FunctionName, Target->GetClass()->GetName(), Candidates));
		}
		return FUnrealMCPResult::Error(Code, Error, CallDetails);
	}

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("function"), ResolvedName);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	if (ReturnValue.IsValid())
	{
		Payload->SetField(TEXT("return"), ReturnValue);
	}
	Payload->SetObjectField(TEXT("outputs"), Outputs);
	Payload->SetBoolField(TEXT("suppressed"), bSuppressDialogs);
	Payload->SetArrayField(TEXT("dialogs"), _LevelHandler::ModalMessagesToJson(Dialogs));
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCallFunctionMany(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString FunctionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function"));
	if (FunctionName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("function is required"));
	}

	TArray<TSharedPtr<FJsonObject>> Objects;
	FString Code;
	FString Error;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Objects.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must not be empty"));
	}

	const bool bSuppressDialogs = FUnrealMCPUtils::GetBoolParam(Params, TEXT("suppress_dialogs"), true);
	const bool bContinueOnError = FUnrealMCPUtils::GetBoolParam(Params, TEXT("continue_on_error"), true);
	const TSharedPtr<FJsonObject> SharedArgs = FUnrealMCPUtils::GetObjectParam(Params, TEXT("args"));

	TArray<_LevelHandler::ModalMessage> Dialogs;
	_LevelHandler::FScopedModalSuppressor Suppressor(Dialogs, bSuppressDialogs);

	auto MakeResultError = [](const FString& InCode, const FString& InMessage, const TSharedPtr<FJsonObject>& InDetails = nullptr)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("code"), InCode);
		Json->SetStringField(TEXT("message"), InMessage);
		if (InDetails.IsValid())
		{
			Json->SetObjectField(TEXT("details"), InDetails);
		}
		return Json;
	};

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Failed = 0;
	int32 Skipped = 0;
	bool bStopped = false;
	for (int32 ItemIndex = 0; ItemIndex < Objects.Num(); ++ItemIndex)
	{
		const TSharedPtr<FJsonObject>& Item = Objects[ItemIndex];
		TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
		const FString Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name"));
		Result->SetNumberField(TEXT("index"), ItemIndex);
		Result->SetObjectField(TEXT("input"), Item);
		Result->SetStringField(TEXT("name"), Name);
		Result->SetStringField(TEXT("level"), FUnrealMCPUtils::GetStringParam(Item, TEXT("level")));

		if (bStopped)
		{
			++Skipped;
			Result->SetBoolField(TEXT("ok"), false);
			Result->SetBoolField(TEXT("skipped"), true);
			Results.Add(MakeShareable(new FJsonValueObject(Result)));
			continue;
		}

		AActor* Actor = nullptr;
		FString ResolveCode;
		FString ResolveError;
		UObject* Target = _LevelHandler::ResolveTarget(World, Item, Actor, ResolveCode, ResolveError);
		if (!Target)
		{
			++Failed;
			Result->SetBoolField(TEXT("ok"), false);
			Result->SetObjectField(TEXT("error"), MakeResultError(ResolveCode, ResolveError));
			Results.Add(MakeShareable(new FJsonValueObject(Result)));
			if (!bContinueOnError)
			{
				bStopped = true;
			}
			continue;
		}

		TSharedPtr<FJsonObject> ItemArgs = FUnrealMCPUtils::GetObjectParam(Item, TEXT("args"));
		if (!ItemArgs.IsValid())
		{
			ItemArgs = SharedArgs;
		}

		FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "CallActorFunctionMany", "Call Actor Function"));
		FUnrealMCPDirtyGuard Guard(World);
		Target->Modify();

		FString ResolvedName;
		TSharedPtr<FJsonValue> ReturnValue;
		TSharedPtr<FJsonObject> Outputs;
		FString CallCode;
		FString CallError;
		TArray<FString> CallCandidates;
		TSharedPtr<FJsonObject> CallDetails;
		if (!FUnrealMCPUtils::InvokeObjectFunction(
			Target,
			FunctionName,
			ItemArgs,
			ReturnValue,
			Outputs,
			CallCode,
			CallError,
			&ResolvedName,
			&CallCandidates,
			&CallDetails))
		{
			Transaction.Cancel();
			Guard.Restore();
			++Failed;
			TSharedPtr<FJsonObject> Details = CallDetails;
			if (CallCode == TEXT("FunctionNotFound"))
			{
				Details = FUnrealMCPUtils::FunctionNotFoundDetails(
					FunctionName, Target->GetClass()->GetName(), CallCandidates);
			}
			Result->SetBoolField(TEXT("ok"), false);
			Result->SetObjectField(TEXT("error"), MakeResultError(CallCode, CallError, Details));
			Results.Add(MakeShareable(new FJsonValueObject(Result)));
			if (!bContinueOnError)
			{
				bStopped = true;
			}
			continue;
		}

		Result->SetBoolField(TEXT("ok"), true);
		Result->SetStringField(TEXT("function"), ResolvedName);
		if (ReturnValue.IsValid())
		{
			Result->SetField(TEXT("return"), ReturnValue);
		}
		Result->SetObjectField(TEXT("outputs"), Outputs);
		Results.Add(MakeShareable(new FJsonValueObject(Result)));
	}

	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0 && !bStopped);
	Payload->SetStringField(TEXT("function"), FunctionName);
	Payload->SetNumberField(TEXT("total"), Objects.Num());
	Payload->SetNumberField(TEXT("count"), Objects.Num());
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetBoolField(TEXT("suppressed"), bSuppressDialogs);
	Payload->SetArrayField(TEXT("dialogs"), _LevelHandler::ModalMessagesToJson(Dialogs));
	Payload->SetArrayField(TEXT("results"), Results);
	Payload->SetArrayField(TEXT("items"), Results);
	Payload->SetNumberField(TEXT("skipped"), Skipped);
	Payload->SetNumberField(TEXT("succeeded"), FMath::Max(0, Objects.Num() - Failed - Skipped));
	Payload->SetBoolField(
		TEXT("partial"), Failed + Skipped > 0 && Objects.Num() > Failed + Skipped);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSave(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	TArray<ULevel*> LevelsToSave;
	if (!LevelPath.IsEmpty())
	{
		bool bLevelSpecified = false;
		FString LevelError;
		ULevel* Level = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
		if (!Level)
		{
			return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
		}
		LevelsToSave.Add(Level);
	}
	else
	{
		for (ULevel* Level : World->GetLevels())
		{
			if (Level && Level->GetOutermost() && Level->GetOutermost()->IsDirty())
			{
				LevelsToSave.Add(Level);
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> Saved;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TSet<FName> SavedPackages;
	TSet<FString> CheckedOutPackages;
	TSet<FString> BuiltDataPackages;
	const bool bCheckoutRelated = FUnrealMCPUtils::GetBoolParam(
		Params, TEXT("checkout_related"), true);
	for (ULevel* Level : LevelsToSave)
	{
		UPackage* Package = Level->GetOutermost();
		if (!Package || SavedPackages.Contains(Package->GetFName()))
		{
			continue;
		}
		FString Code;
		FString Error;
		TArray<FString> CheckedOut;
		TArray<FString> Related;
		if (!_LevelHandler::SaveLoadedLevel(
			Level, Code, Error, bCheckoutRelated, &CheckedOut, &Related))
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("package"), Package->GetName());
			Item->SetStringField(TEXT("code"), Code);
			Item->SetStringField(TEXT("message"), Error);
			Failed.Add(MakeShareable(new FJsonValueObject(Item)));
			continue;
		}
		for (const FString& Name : CheckedOut)
		{
			CheckedOutPackages.Add(Name);
		}
		for (const FString& Name : Related)
		{
			BuiltDataPackages.Add(Name);
		}
		SavedPackages.Add(Package->GetFName());
		Saved.Add(MakeShareable(new FJsonValueString(Package->GetName())));
	}

	TArray<TSharedPtr<FJsonValue>> CheckedOutJson;
	for (const FString& Name : CheckedOutPackages)
	{
		CheckedOutJson.Add(MakeShareable(new FJsonValueString(Name)));
	}
	TArray<TSharedPtr<FJsonValue>> BuiltDataJson;
	for (const FString& Name : BuiltDataPackages)
	{
		BuiltDataJson.Add(MakeShareable(new FJsonValueString(Name)));
	}

	bool bAnyDirty = false;
	for (ULevel* Level : World->GetLevels())
	{
		if (Level && Level->GetOutermost() && Level->GetOutermost()->IsDirty())
		{
			bAnyDirty = true;
			break;
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("saved_packages"), Saved);
	Payload->SetNumberField(TEXT("saved_count"), Saved.Num());
	Payload->SetArrayField(TEXT("checked_out_packages"), CheckedOutJson);
	Payload->SetArrayField(TEXT("built_data_packages"), BuiltDataJson);
	Payload->SetBoolField(TEXT("checkout_related"), bCheckoutRelated);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("saved"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("dirty"), bAnyDirty);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleOpen(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString AssetError;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, AssetError, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			AssetError.IsEmpty() ? TEXT("Map was not found") : AssetError,
			FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}
	if (AssetData.AssetClass != UWorld::StaticClass()->GetFName())
	{
		return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a World"), *Path));
	}

	FString Filename;
	if (!FPackageName::DoesPackageExist(AssetData.PackageName.ToString(), nullptr, &Filename))
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), FString::Printf(TEXT("Map file for '%s' was not found"), *Path));
	}

	const FUnrealMCPResult DirtyResult = _LevelHandler::SaveDirtyWorld(World, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save_dirty"), false));
	if (!DirtyResult.bOk)
	{
		return DirtyResult;
	}

	const bool bReload = FUnrealMCPUtils::GetBoolParam(Params, TEXT("reload"), false);
	if (!bReload && World->GetOutermost() && World->GetOutermost()->GetFName() == AssetData.PackageName)
	{
		TSharedPtr<FJsonObject> Payload = _LevelHandler::BuildCurrentPayload(World);
		Payload->SetBoolField(TEXT("reloaded"), false);
		Payload->SetStringField(
			TEXT("previous_map"), World->GetOutermost() ? World->GetOutermost()->GetName() : FString());
		return FUnrealMCPResult::Ok(Payload);
	}

	FString PreviousFilename;
	_LevelHandler::RememberCurrentMapFile(World, PreviousFilename);
	const FString PreviousMap =
		World->GetOutermost() ? World->GetOutermost()->GetName() : FString();
	if (!UEditorLoadingAndSavingUtils::LoadMap(Filename))
	{
		const bool bRestored = _LevelHandler::RestoreMapFile(PreviousFilename);
		const FString Message = bRestored || PreviousFilename.IsEmpty()
			? FString::Printf(TEXT("Failed to load '%s'"), *Path)
			: FString::Printf(TEXT("Failed to load '%s', and restoring the previous map failed"), *Path);
		return FUnrealMCPResult::Error(TEXT("LoadFailed"), Message);
	}

	FString WorldError;
	UWorld* LoadedWorld = FUnrealMCPUtils::GetEditorWorld(WorldError);
	if (!LoadedWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), WorldError);
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::BuildCurrentPayload(LoadedWorld);
	Payload->SetBoolField(TEXT("reloaded"), true);
	Payload->SetStringField(TEXT("previous_map"), PreviousMap);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString ParseError;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, ParseError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParseError);
	}
	if (!Parsed.PackageName.StartsWith(TEXT("/Game/")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Level path must be under /Game"));
	}
	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
	}
	FString ExistingError;
	const FAssetData Existing = FUnrealMCPUtils::FindAssetData(Path, ExistingError);
	if (Existing.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
	}

	const FString TemplatePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("template"));
	FString TemplatePackage;
	if (!TemplatePath.IsEmpty())
	{
		FString TemplateError;
		TArray<FString> TemplateSuggestions;
		const FAssetData TemplateData =
			FUnrealMCPUtils::FindAssetData(TemplatePath, TemplateError, TemplateSuggestions);
		if (!TemplateData.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("TemplateNotFound"),
				TemplateError.IsEmpty()
					? FString::Printf(TEXT("Template map '%s' was not found"), *TemplatePath)
					: TemplateError,
				FUnrealMCPUtils::AssetNotFoundDetails(TemplatePath, TemplateSuggestions));
		}
		if (TemplateData.AssetClass != UWorld::StaticClass()->GetFName())
		{
			return FUnrealMCPResult::Error(
				TEXT("WrongAssetType"),
				FString::Printf(TEXT("'%s' is not a World"), *TemplatePath));
		}
		TemplatePackage = TemplateData.PackageName.ToString();
		if (TemplatePackage.Equals(Parsed.PackageName, ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("template and path must name different packages"));
		}
	}

	const FUnrealMCPResult DirtyResult = _LevelHandler::SaveDirtyWorld(World, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save_dirty"), false));
	if (!DirtyResult.bOk)
	{
		return DirtyResult;
	}

	const FString PreviousMap = World->GetOutermost() ? World->GetOutermost()->GetName() : FString();
	FString PreviousFilename;
	_LevelHandler::RememberCurrentMapFile(World, PreviousFilename);
	UWorld* NewWorld = TemplatePackage.IsEmpty()
		? UEditorLoadingAndSavingUtils::NewBlankMap(false)
		: UEditorLoadingAndSavingUtils::NewMapFromTemplate(TemplatePackage, false);
	if (!NewWorld)
	{
		const bool bRestored = _LevelHandler::RestoreMapFile(PreviousFilename);
		FString Message = TEXT("Failed to create the map, and restoring the previous map failed");
		if (bRestored || PreviousFilename.IsEmpty())
		{
			Message = TemplatePackage.IsEmpty()
				? FString(TEXT("Failed to create a blank map"))
				: FString::Printf(TEXT("Failed to create a map from template '%s'"), *TemplatePackage);
		}
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Message);
	}

	if (!UEditorLoadingAndSavingUtils::SaveMap(NewWorld, Parsed.PackageName))
	{
		const bool bRestored = _LevelHandler::RestoreMapFile(PreviousFilename);
		const FString Message = bRestored || PreviousFilename.IsEmpty()
			? FString::Printf(TEXT("Failed to save new map '%s'"), *Parsed.PackageName)
			: FString::Printf(TEXT("Failed to save new map '%s', and restoring the previous map failed"), *Parsed.PackageName);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), Message);
	}

	FString CheckoutError;
	TArray<FString> CreatedCheckedOut;
	TArray<FString> CreatedRelated;
	if (!FUnrealMCPUtils::CheckoutLevelPackages(
		NewWorld->PersistentLevel, true, CreatedCheckedOut, CreatedRelated, CheckoutError))
	{
		return FUnrealMCPResult::Error(
			TEXT("CheckoutFailed"),
			FString::Printf(TEXT("Map '%s' was saved but source control add failed: %s"), *Parsed.PackageName, *CheckoutError));
	}

	FString WorldError;
	UWorld* CreatedWorld = FUnrealMCPUtils::GetEditorWorld(WorldError);
	if (!CreatedWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), WorldError);
	}
	FUnrealMCPResult Created = FUnrealMCPResult::Ok(_LevelHandler::BuildCurrentPayload(CreatedWorld));
	Created.Payload->SetStringField(TEXT("previous_map"), PreviousMap);
	Created.Payload->SetStringField(TEXT("template"), TemplatePackage);
	TArray<TSharedPtr<FJsonValue>> CheckedOutJson;
	for (const FString& Name : CreatedCheckedOut)
	{
		CheckedOutJson.Add(MakeShareable(new FJsonValueString(Name)));
	}
	Created.Payload->SetArrayField(TEXT("checked_out_packages"), CheckedOutJson);
	TArray<TSharedPtr<FJsonValue>> BuiltDataJson;
	for (const FString& Name : CreatedRelated)
	{
		BuiltDataJson.Add(MakeShareable(new FJsonValueString(Name)));
	}
	Created.Payload->SetArrayField(TEXT("built_data_packages"), BuiltDataJson);
	return Created;
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const bool bLabel = Params.IsValid() && Params->HasField(TEXT("label"));
	FString Label;
	if (bLabel && !Params->TryGetStringField(TEXT("label"), Label))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("label must be a string"));
	}
	if (bLabel && Label.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("label must not be empty"));
	}

	const bool bFolder = Params.IsValid() && Params->HasField(TEXT("folder"));
	FString Folder;
	if (bFolder && !Params->TryGetStringField(TEXT("folder"), Folder))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("folder must be a string"));
	}

	bool bHiddenPresent = false;
	bool bHidden = false;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("hidden"), bHiddenPresent, bHidden, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (!bLabel && !bFolder && !bHiddenPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("label, folder, or hidden is required"));
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActor", "Set Actor"));
	Actor->Modify();
	if (bLabel)
	{
		FActorLabelUtilities::SetActorLabelUnique(Actor, Label);
	}
	if (bFolder)
	{
		Actor->SetFolderPath(Folder.IsEmpty() ? NAME_None : FName(*Folder));
	}
	if (bHiddenPresent)
	{
		Actor->bHiddenEd = bHidden;
		Actor->SetIsTemporarilyHiddenInEditor(bHidden);
	}
	Actor->PostEditChange();
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleRenameActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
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

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name")).TrimStartAndEnd();
	if (NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must not be empty"));
	}
	FText ValidateError;
	if (!FActorEditorUtils::ValidateActorName(FText::FromString(NewName), ValidateError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidName"), ValidateError.ToString());
	}

	const FString PreviousName = Actor->GetName();
	const FString Label = Actor->GetActorLabel();
	if (PreviousName == NewName)
	{
		TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
		Payload->SetStringField(TEXT("previous_name"), PreviousName);
		Payload->SetBoolField(TEXT("changed"), false);
		FUnrealMCPUtils::AddWriteStateJson(Payload, World);
		return FUnrealMCPResult::Ok(Payload);
	}

	{
		FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RenameActor", "Rename Actor"));
		FUnrealMCPDirtyGuard Guard(World);
		Actor->Modify();
		if (!Actor->Rename(*NewName))
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(
				TEXT("RenameFailed"),
				FString::Printf(TEXT("Could not rename '%s' to '%s'; the name may be in use"), *PreviousName, *NewName));
		}
	}

	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("previous_name"), PreviousName);
	Payload->SetStringField(TEXT("label"), Label);
	Payload->SetBoolField(TEXT("changed"), true);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleMoveActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	FString LevelError;
	ULevel* DestLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, LevelError);
	if (!bLevelSpecified)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("level is required"));
	}
	if (!DestLevel)
	{
		FString Code;
		FString Error;
		ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, LevelPath, Code, Error);
		if (!StreamingLevel)
		{
			if (Code == TEXT("StreamingNotFound"))
			{
				return FUnrealMCPResult::Error(TEXT("LevelNotFound"), LevelError);
			}
			return FUnrealMCPResult::Error(Code, Error);
		}
		DestLevel = StreamingLevel->GetLoadedLevel();
		if (!DestLevel)
		{
			return FUnrealMCPResult::Error(TEXT("LevelNotLoaded"), FString::Printf(TEXT("Streaming level '%s' is not loaded"), *LevelPath));
		}
	}
	if (FLevelUtils::IsLevelLocked(DestLevel))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The destination level is locked"));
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
	TArray<int32> ActorIndices;
	TArray<TSharedPtr<FJsonValue>> Items;
	TArray<FString> Missing;
	Items.Reserve(Objects.Num());
	for (int32 Index = 0; Index < Objects.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>& Object = Objects[Index];
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Object, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Object, TEXT("level")),
			Code,
			Error);
		if (!Actor)
		{
			if (bIgnoreMissing && Code == TEXT("ActorNotFound"))
			{
				Missing.AddUnique(FUnrealMCPUtils::GetStringParam(Object, TEXT("name")));
				Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, Code, Error));
				continue;
			}
			Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, Code, Error));
			return _LevelHandler::BatchItemError(Index, Objects, Items, Code, Error);
		}
		Actors.Add(Actor);
		ActorIndices.Add(Index);
		Items.Add(_LevelHandler::BatchItemJson(Index, Object, true, FString(), FString()));
	}

	TArray<AActor*> AlreadyThere;
	TArray<AActor*> ToMove;
	for (int32 ActorIndex = 0; ActorIndex < Actors.Num(); ++ActorIndex)
	{
		AActor* Actor = Actors[ActorIndex];
		const int32 ItemIndex = ActorIndices[ActorIndex];
		if (_LevelHandler::IsEditorOnlyActor(Actor))
		{
			const FString Message = FString::Printf(TEXT("'%s' cannot be moved to another level"), *Actor->GetName());
			Items[ItemIndex] = _LevelHandler::BatchItemJson(ItemIndex, Objects[ItemIndex], false, TEXT("ActorNotMovable"), Message);
			return _LevelHandler::BatchItemError(ItemIndex, Objects, Items, TEXT("ActorNotMovable"), Message);
		}
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			const FString Message = FString::Printf(TEXT("The level containing '%s' is locked"), *Actor->GetName());
			Items[ItemIndex] = _LevelHandler::BatchItemJson(ItemIndex, Objects[ItemIndex], false, TEXT("LevelLocked"), Message);
			return _LevelHandler::BatchItemError(ItemIndex, Objects, Items, TEXT("LevelLocked"), Message);
		}
		if (Actor->GetLevel() == DestLevel)
		{
			AlreadyThere.Add(Actor);
		}
		else
		{
			ToMove.Add(Actor);
		}
	}

	TSet<AActor*> DestActorsBefore;
	for (AActor* Existing : DestLevel->Actors)
	{
		if (Existing)
		{
			DestActorsBefore.Add(Existing);
		}
	}
	if (ToMove.Num() > 0)
	{
		const int32 Attempted = UEditorLevelUtils::MoveActorsToLevel(ToMove, DestLevel, false, false);
		if (Attempted != ToMove.Num())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("moved"), Attempted);
			Details->SetNumberField(TEXT("expected"), ToMove.Num());
			Details->SetNumberField(TEXT("failed_count"), ToMove.Num() - Attempted);
			Details->SetBoolField(TEXT("partial"), Attempted > 0);
			Details->SetBoolField(TEXT("rolled_back"), false);
			Details->SetNumberField(TEXT("total"), Objects.Num());
			Details->SetArrayField(TEXT("items"), Items);
			return FUnrealMCPResult::Error(
				TEXT("MoveFailed"), TEXT("Not every actor was moved"), Details);
		}
	}

	// The engine's cut/paste re-hides the destination level, which clears the selection, so
	// verify by diffing the destination actor list instead of reading the selection.
	TArray<AActor*> MovedActors;
	for (AActor* Existing : DestLevel->Actors)
	{
		if (Existing && !DestActorsBefore.Contains(Existing))
		{
			MovedActors.Add(Existing);
		}
	}
	if (MovedActors.Num() != ToMove.Num())
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> MissingJson;
		for (const FString& MissingName : Missing)
		{
			MissingJson.Add(MakeShared<FJsonValueString>(MissingName));
		}
		Details->SetStringField(TEXT("level"), DestLevel->GetOutermost() ? DestLevel->GetOutermost()->GetName() : FString());
		Details->SetNumberField(TEXT("moved"), MovedActors.Num());
		Details->SetNumberField(TEXT("expected"), ToMove.Num());
		Details->SetNumberField(TEXT("failed_count"), ToMove.Num() - MovedActors.Num());
		Details->SetBoolField(TEXT("partial"), MovedActors.Num() > 0);
		Details->SetBoolField(TEXT("rolled_back"), false);
		Details->SetNumberField(TEXT("total"), Objects.Num());
		Details->SetArrayField(TEXT("items"), Items);
		Details->SetArrayField(TEXT("missing"), MissingJson);
		Details->SetStringField(
			TEXT("hint"),
			TEXT("The editor cut/paste path produced fewer actors in the destination level than requested; the source actors may already be gone. Verify with level_get_actor before retrying."));
		return FUnrealMCPResult::Error(
			TEXT("MoveFailed"),
			FString::Printf(TEXT("Only %d of %d actors reached '%s'"), MovedActors.Num(), ToMove.Num(), *LevelPath),
			Details);
	}

	TArray<AActor*> Result = AlreadyThere;
	Result.Append(MovedActors);
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("level"), DestLevel->GetOutermost() ? DestLevel->GetOutermost()->GetName() : FString());
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Result));
	Payload->SetNumberField(TEXT("count"), Result.Num());
	Payload->SetNumberField(TEXT("moved"), MovedActors.Num());
	Payload->SetNumberField(TEXT("total"), Objects.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetNumberField(TEXT("succeeded"), Result.Num());
	Payload->SetBoolField(TEXT("applied"), true);
	Payload->SetArrayField(TEXT("items"), Items);
	TArray<TSharedPtr<FJsonValue>> MissingJson;
	for (const FString& MissingName : Missing)
	{
		MissingJson.Add(MakeShared<FJsonValueString>(MissingName));
	}
	Payload->SetArrayField(TEXT("missing"), MissingJson);
	Payload->SetNumberField(TEXT("missing_count"), Missing.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetViewport(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}
	return FUnrealMCPResult::Ok(_LevelHandler::ViewportToJson(Client));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetViewport(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}

	TSharedPtr<FJsonObject> PreviousViewport = MakeShared<FJsonObject>();
	PreviousViewport->SetObjectField(
		TEXT("location"), FUnrealMCPUtils::VectorToJson(Client->GetViewLocation()));
	PreviousViewport->SetObjectField(
		TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Client->GetViewRotation()));
	PreviousViewport->SetNumberField(TEXT("fov"), Client->ViewFOV);
	PreviousViewport->SetNumberField(TEXT("ortho_zoom"), Client->GetOrthoZoom());
	PreviousViewport->SetBoolField(TEXT("ortho"), Client->IsOrtho());
	FVector Location = Client->GetViewLocation();
	FRotator Rotation = Client->GetViewRotation();
	bool bLocation = false;
	bool bRotation = false;
	FString Error;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bFovPresent = false;
	double Fov = Client->ViewFOV;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("fov"), bFovPresent, Fov, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bOrthoZoomPresent = false;
	double OrthoZoom = Client->GetOrthoZoom();
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("ortho_zoom"), bOrthoZoomPresent, OrthoZoom, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bOrthoPresent = false;
	bool bOrtho = Client->IsOrtho();
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("ortho"), bOrthoPresent, bOrtho, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bLocation && !bRotation && !bFovPresent && !bOrthoZoomPresent && !bOrthoPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("location, rotation, fov, ortho_zoom, or ortho is required"));
	}
	if (bFovPresent && (Fov < _LevelHandler::GMinViewFov || Fov > _LevelHandler::GMaxViewFov))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fov must be from 5 to 170"));
	}
	if (bOrthoZoomPresent && (OrthoZoom <= 0.0 || OrthoZoom > 1.0e9))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("ortho_zoom must be greater than 0 and at most 1e9"));
	}

	if (bOrthoPresent)
	{
		Client->SetViewportType(bOrtho ? LVT_OrthoXY : LVT_Perspective);
	}
	if (bLocation)
	{
		Client->SetViewLocation(Location);
	}
	if (bRotation)
	{
		Client->SetViewRotation(Rotation);
	}
	if (bFovPresent)
	{
		Client->ViewFOV = static_cast<float>(Fov);
	}
	if (bOrthoZoomPresent)
	{
		Client->SetOrthoZoom(static_cast<float>(OrthoZoom));
	}
	Client->Invalidate();
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ViewportToJson(Client);
	Payload->SetObjectField(TEXT("previous"), PreviousViewport);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleFocusActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}
	const TSharedPtr<FJsonObject> PreviousViewport = _LevelHandler::ViewportToJson(Client);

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

	const float Padding = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("padding"), 1.25));
	const bool bHasView = Params.IsValid()
		&& (Params->HasField(TEXT("distance")) || Params->HasField(TEXT("yaw")) || Params->HasField(TEXT("pitch")) || Params->HasField(TEXT("fov")));
	if (bHasView && Actors.Num() > 0)
	{
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector(100.0f);
		Actors[0]->GetActorBounds(false, Origin, Extent);
		const float Distance = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("distance"), static_cast<double>(FMath::Max(10.0f, Extent.Size() * 2.2f))));
		const float Yaw = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("yaw"), 225.0));
		const float Pitch = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("pitch"), -25.0));
		const FRotator ViewRotation(FMath::Clamp(Pitch, -89.0f, 89.0f), Yaw, 0.0f);
		const FVector ViewLocation = Origin - ViewRotation.Vector() * FMath::Max(10.0f, Distance);
		Client->SetViewLocation(ViewLocation);
		Client->SetViewRotation(ViewRotation);
		if (Params->HasField(TEXT("fov")))
		{
			Client->ViewFOV = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("fov"), Client->ViewFOV));
		}
		Client->Invalidate(false);
	}
	else
	{
		GEditor->MoveViewportCamerasToActor(Actors, false);
	}
	if (Client->IsOrtho() && Actors.Num() > 0)
	{
		_LevelHandler::ApplyOrthoZoom(Client, Actors, Padding);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ViewportToJson(Client);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetObjectField(TEXT("previous"), PreviousViewport);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetTransforms(const TSharedPtr<FJsonObject>& Params) const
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

	TArray<_LevelHandler::TransformEdit> Edits;
	TArray<TSharedPtr<FJsonValue>> Items;
	Edits.Reserve(Objects.Num());
	Items.Reserve(Objects.Num());
	for (int32 Index = 0; Index < Objects.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>& Object = Objects[Index];
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Object, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Object, TEXT("level")),
			Code,
			Error);
		if (!Actor)
		{
			Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, Code, Error));
			return _LevelHandler::BatchItemError(Index, Objects, Items, Code, Error, 0);
		}
		_LevelHandler::TransformEdit Edit;
		if (!_LevelHandler::ReadTransformEdit(Object, Actor, Edit, true, Error))
		{
			Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, TEXT("InvalidRequest"), Error));
			return _LevelHandler::BatchItemError(Index, Objects, Items, TEXT("InvalidRequest"), Error, 0);
		}
		Items.Add(_LevelHandler::BatchItemJson(Index, Object, true, FString(), FString()));
		Edits.Add(Edit);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorTransforms", "Set Actor Transforms"));
	TArray<AActor*> Actors;
	for (const _LevelHandler::TransformEdit& Edit : Edits)
	{
		_LevelHandler::ApplyTransformEdit(Edit);
		Actors.Add(Edit.Actor);
	}
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("total"), Objects.Num());
	Payload->SetNumberField(TEXT("count"), Objects.Num());
	Payload->SetNumberField(TEXT("failed"), Objects.Num() - Actors.Num());
	Payload->SetNumberField(TEXT("failed_count"), Objects.Num() - Actors.Num());
	Payload->SetNumberField(TEXT("succeeded"), Actors.Num());
	Payload->SetBoolField(TEXT("applied"), true);
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetBoolField(TEXT("partial"), false);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	Payload->SetArrayField(TEXT("items"), Items);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetPropertiesMany(const TSharedPtr<FJsonObject>& Params) const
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

	struct FPropertyEdit
	{
		AActor* Actor = nullptr;
		UObject* Target = nullptr;
	};
	TArray<FPropertyEdit> Edits;
	TArray<TSharedPtr<FJsonObject>> ValuesList;
	TArray<TSharedPtr<FJsonValue>> Items;
	Edits.Reserve(Objects.Num());
	Items.Reserve(Objects.Num());
	for (int32 Index = 0; Index < Objects.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>& Object = Objects[Index];
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Object, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Object, TEXT("level")),
			Code,
			Error);
		if (!Actor)
		{
			Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, Code, Error));
			return _LevelHandler::BatchItemError(Index, Objects, Items, Code, Error, 0);
		}

		const TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Object, TEXT("values"));
		if (!Values.IsValid() || Values->Values.Num() == 0)
		{
			Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, TEXT("InvalidRequest"), TEXT("values object is required")));
			return _LevelHandler::BatchItemError(
				Index, Objects, Items, TEXT("InvalidRequest"), TEXT("values object is required"), 0);
		}

		UObject* Target = Actor;
		const FString ComponentName = FUnrealMCPUtils::GetStringParam(Object, TEXT("component"));
		if (!ComponentName.IsEmpty())
		{
			UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error);
			if (!Component)
			{
				Items.Add(_LevelHandler::BatchItemJson(Index, Object, false, TEXT("ComponentNotFound"), Error));
				return _LevelHandler::BatchItemError(Index, Objects, Items, TEXT("ComponentNotFound"), Error, 0);
			}
			Target = Component;
		}

		FPropertyEdit Edit;
		Edit.Actor = Actor;
		Edit.Target = Target;
		Edits.Add(Edit);
		ValuesList.Add(Values);
		Items.Add(_LevelHandler::BatchItemJson(Index, Object, true, FString(), FString()));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActorPropertiesMany", "Set Actor Properties"));
	FUnrealMCPDirtyGuard Guard(World);
	FString PathCode;
	FString PathError;
	TSharedPtr<FJsonObject> PathDetails;
	for (int32 Index = 0; Index < Edits.Num(); ++Index)
	{
		if (!FUnrealMCPUtils::ApplyObjectPropertiesWithPaths(
				Edits[Index].Target, ValuesList[Index], PathCode, PathError, &PathDetails))
		{
			Transaction.Cancel();
			Guard.Restore();
			const FString PropertyCode = PathCode.IsEmpty()
				? _LevelHandler::PropertyCode(PathError, TEXT("SetPropertyFailed"))
				: PathCode;
			Items[Index] = _LevelHandler::BatchItemJson(Index, Objects[Index], false, PropertyCode, PathError);
			return _LevelHandler::BatchItemError(Index, Objects, Items, PropertyCode, PathError, 0, true);
		}
	}

	TArray<AActor*> Actors;
	for (const FPropertyEdit& Edit : Edits)
	{
		Actors.Add(Edit.Actor);
	}
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actors"), _LevelHandler::ActorsToJson(Actors));
	Payload->SetNumberField(TEXT("total"), Objects.Num());
	Payload->SetNumberField(TEXT("count"), Objects.Num());
	Payload->SetNumberField(TEXT("failed"), Objects.Num() - Actors.Num());
	Payload->SetNumberField(TEXT("failed_count"), Objects.Num() - Actors.Num());
	Payload->SetNumberField(TEXT("succeeded"), Actors.Num());
	Payload->SetBoolField(TEXT("applied"), true);
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetBoolField(TEXT("partial"), false);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	Payload->SetArrayField(TEXT("items"), Items);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetSpline(const TSharedPtr<FJsonObject>& Params) const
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
	USplineComponent* Spline = _LevelHandler::FindSpline(Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Error);
	if (!Spline)
	{
		return FUnrealMCPResult::Error(TEXT("SplineNotFound"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Points;
	const int32 Count = Spline->GetNumberOfSplinePoints();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		TSharedPtr<FJsonObject> Point = MakeShared<FJsonObject>();
		Point->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World)));
		Point->SetObjectField(TEXT("arrive"), FUnrealMCPUtils::VectorToJson(Spline->GetArriveTangentAtSplinePoint(Index, ESplineCoordinateSpace::World)));
		Point->SetObjectField(TEXT("leave"), FUnrealMCPUtils::VectorToJson(Spline->GetLeaveTangentAtSplinePoint(Index, ESplineCoordinateSpace::World)));
		Point->SetStringField(TEXT("type"), FUnrealMCPUtils::SplinePointTypeToString(Spline->GetSplinePointType(Index)));
		Points.Add(MakeShareable(new FJsonValueObject(Point)));
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Spline->GetName());
	Payload->SetBoolField(TEXT("closed"), Spline->IsClosedLoop());
	Payload->SetArrayField(TEXT("points"), Points);
	Payload->SetNumberField(TEXT("count"), Points.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetSpline(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const bool bHasPoints = Params.IsValid() && Params->HasField(TEXT("points"));
	bool bClosedPresent = false;
	bool bClosed = false;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("closed"), bClosedPresent, bClosed, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (!bHasPoints && !bClosedPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("points or closed is required"));
	}

	struct FSplineEdit
	{
		FVector Location = FVector::ZeroVector;
		FVector Arrive = FVector::ZeroVector;
		FVector Leave = FVector::ZeroVector;
		ESplinePointType::Type Type = ESplinePointType::Curve;
	};
	TArray<FSplineEdit> Edits;
	if (bHasPoints)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(TEXT("points"), Values) || !Values)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("points must be an array"));
		}
		if (Values->Num() > _LevelHandler::GMaxSplinePoints)
		{
			return FUnrealMCPResult::Error(TEXT("TooManyPoints"), FString::Printf(TEXT("points is limited to %d entries"), _LevelHandler::GMaxSplinePoints));
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("points entries must be objects"));
			}
			FSplineEdit Edit;
			if (!_LevelHandler::ReadRequiredVector(*Object, TEXT("location"), Edit.Location, BoolError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
			}
			bool bArrive = false;
			bool bLeave = false;
			if (!FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("arrive"), Edit.Arrive, bArrive, BoolError)
				|| !FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("leave"), Edit.Leave, bLeave, BoolError))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
			}
			FString TypeName;
			if ((*Object)->HasField(TEXT("type")))
			{
				if (!(*Object)->TryGetStringField(TEXT("type"), TypeName) || !FUnrealMCPUtils::ParseSplinePointType(TypeName, Edit.Type))
				{
					return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type must be linear, curve, curve_clamped, curve_custom, or constant"));
				}
			}
			Edits.Add(Edit);
		}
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
	USplineComponent* Spline = _LevelHandler::FindSpline(Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Error);
	if (!Spline)
	{
		return FUnrealMCPResult::Error(TEXT("SplineNotFound"), Error);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetSpline", "Set Spline"));
	Spline->Modify();
	if (bHasPoints)
	{
		TArray<FVector> Locations;
		Locations.Reserve(Edits.Num());
		for (const FSplineEdit& Edit : Edits)
		{
			Locations.Add(Edit.Location);
		}
		Spline->SetSplinePoints(Locations, ESplineCoordinateSpace::World, false);
		for (int32 Index = 0; Index < Edits.Num(); ++Index)
		{
			Spline->SetSplinePointType(Index, Edits[Index].Type, false);
			Spline->SetTangentsAtSplinePoint(Index, Edits[Index].Arrive, Edits[Index].Leave, ESplineCoordinateSpace::World, false);
		}
		Spline->UpdateSpline();
	}
	if (bClosedPresent)
	{
		Spline->SetClosedLoop(bClosed, true);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Spline->GetName());
	Payload->SetBoolField(TEXT("closed"), Spline->IsClosedLoop());
	Payload->SetNumberField(TEXT("count"), Spline->GetNumberOfSplinePoints());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetMesh(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString MeshPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("mesh"));
	FString AssetError;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(MeshPath, AssetError, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			AssetError.IsEmpty() ? TEXT("Mesh was not found") : AssetError,
			FUnrealMCPUtils::AssetNotFoundDetails(MeshPath, Suggestions));
	}
	UStaticMesh* Mesh = Cast<UStaticMesh>(AssetData.GetAsset());
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a Static Mesh"), *MeshPath));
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
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	UStaticMeshComponent* MeshComponent = nullptr;
	if (!ComponentName.IsEmpty())
	{
		MeshComponent = Cast<UStaticMeshComponent>(FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error));
		if (!MeshComponent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error.IsEmpty() ? TEXT("The component is not a static mesh") : Error);
		}
	}
	else
	{
		TInlineComponentArray<UStaticMeshComponent*> Components;
		Actor->GetComponents(Components);
		MeshComponent = Components.Num() > 0 ? Components[0] : nullptr;
		if (!MeshComponent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), TEXT("The actor has no static mesh component"));
		}
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetMesh", "Set Mesh"));
	MeshComponent->Modify();
	MeshComponent->SetStaticMesh(Mesh);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), MeshComponent->GetName());
	Payload->SetStringField(TEXT("mesh"), Mesh->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetMaterial(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString MaterialPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("material"));
	FString AssetError;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(MaterialPath, AssetError, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			AssetError.IsEmpty() ? TEXT("Material was not found") : AssetError,
			FUnrealMCPUtils::AssetNotFoundDetails(MaterialPath, Suggestions));
	}
	UMaterialInterface* Material = Cast<UMaterialInterface>(AssetData.GetAsset());
	if (!Material)
	{
		return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a material"), *MaterialPath));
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

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	UActorComponent* Component = nullptr;
	if (!ComponentName.IsEmpty())
	{
		Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error);
		if (!Component)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
		}
	}
	else
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		if (Meshes.Num() > 0)
		{
			Component = Meshes[0];
		}
		else
		{
			TInlineComponentArray<UDecalComponent*> Decals;
			Actor->GetComponents(Decals);
			Component = Decals.Num() > 0 ? Decals[0] : Cast<UActorComponent>(Actor->GetRootComponent());
		}
	}
	UDecalComponent* Decal = Cast<UDecalComponent>(Component);
	UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
	if (!Decal && !Primitive)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), TEXT("The component cannot hold a material"));
	}

	int32 Index = 0;
	if (!Decal && Params.IsValid() && Params->HasField(TEXT("index")))
	{
		double IndexValue = 0.0;
		if (!Params->TryGetNumberField(TEXT("index"), IndexValue) || IndexValue < 0.0 || FMath::Frac(IndexValue) != 0.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index must be a non-negative integer"));
		}
		Index = static_cast<int32>(IndexValue);
		if (Index >= Primitive->GetNumMaterials())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index is outside the material slots"));
		}
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetMaterial", "Set Material"));
	Component->Modify();
	if (Decal)
	{
		Decal->SetDecalMaterial(Material);
	}
	else
	{
		Primitive->SetMaterial(Index, Material);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Component->GetName());
	Payload->SetStringField(TEXT("material"), Material->GetPathName());
	Payload->SetNumberField(TEXT("index"), Decal ? 0 : Index);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetCollision(const TSharedPtr<FJsonObject>& Params) const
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
	UPrimitiveComponent* Primitive = _LevelHandler::FindPrimitive(Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Error);
	if (!Primitive)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
	}
	const ECollisionChannel Channels[] = {
		ECC_Visibility, ECC_Camera, ECC_WorldStatic, ECC_WorldDynamic, ECC_Pawn, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible
	};
	const TCHAR* Names[] = {
		TEXT("visibility"), TEXT("camera"), TEXT("world_static"), TEXT("world_dynamic"), TEXT("pawn"), TEXT("physics_body"), TEXT("vehicle"), TEXT("destructible")
	};
	TSharedPtr<FJsonObject> Responses = MakeShared<FJsonObject>();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Channels); ++Index)
	{
		Responses->SetStringField(Names[Index], FUnrealMCPUtils::CollisionResponseToString(Primitive->GetCollisionResponseToChannel(Channels[Index])));
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Primitive->GetName());
	Payload->SetStringField(TEXT("profile"), Primitive->GetCollisionProfileName().ToString());
	Payload->SetStringField(TEXT("collision_enabled"), FUnrealMCPUtils::CollisionEnabledToString(Primitive->GetCollisionEnabled()));
	Payload->SetObjectField(TEXT("responses"), Responses);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetCollision(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const bool bProfile = Params.IsValid() && Params->HasField(TEXT("profile"));
	FString Profile;
	if (bProfile && !Params->TryGetStringField(TEXT("profile"), Profile))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("profile must be a string"));
	}
	const bool bEnabledField = Params.IsValid() && Params->HasField(TEXT("enabled"));
	FString EnabledName;
	ECollisionEnabled::Type Enabled = ECollisionEnabled::QueryAndPhysics;
	if (bEnabledField && (!Params->TryGetStringField(TEXT("enabled"), EnabledName) || !FUnrealMCPUtils::ParseCollisionEnabled(EnabledName, Enabled)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enabled must be no_collision, query, physics, or query_and_physics"));
	}
	const TSharedPtr<FJsonObject> Responses = FUnrealMCPUtils::GetObjectParam(Params, TEXT("responses"));
	if (!bProfile && !bEnabledField && !Responses.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("profile, enabled, or responses is required"));
	}
	TArray<TPair<ECollisionChannel, ECollisionResponse>> ParsedResponses;
	if (Responses.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Responses->Values)
		{
			ECollisionChannel Channel = ECC_Visibility;
			ECollisionResponse Response = ECR_Ignore;
			FString ResponseName;
			if (!FUnrealMCPUtils::ParseCollisionChannel(Field.Key, Channel) || !Field.Value.IsValid() || !Field.Value->TryGetString(ResponseName) || !FUnrealMCPUtils::ParseCollisionResponse(ResponseName, Response))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("responses.%s is not a supported channel or response"), *Field.Key));
			}
			ParsedResponses.Emplace(Channel, Response);
		}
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
	UPrimitiveComponent* Primitive = _LevelHandler::FindPrimitive(Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Error);
	if (!Primitive)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetCollision", "Set Collision"));
	Primitive->Modify();
	if (bProfile)
	{
		Primitive->SetCollisionProfileName(FName(*Profile));
	}
	if (bEnabledField)
	{
		Primitive->SetCollisionEnabled(Enabled);
	}
	for (const TPair<ECollisionChannel, ECollisionResponse>& Response : ParsedResponses)
	{
		Primitive->SetCollisionResponseToChannel(Response.Key, Response.Value);
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Primitive->GetName());
	Payload->SetStringField(TEXT("profile"), Primitive->GetCollisionProfileName().ToString());
	Payload->SetStringField(TEXT("collision_enabled"), FUnrealMCPUtils::CollisionEnabledToString(Primitive->GetCollisionEnabled()));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetMobility(const TSharedPtr<FJsonObject>& Params) const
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
	USceneComponent* Scene = _LevelHandler::FindSceneComponent(Actor, FUnrealMCPUtils::GetStringParam(Params, TEXT("component")), Code, Error);
	if (!Scene)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetStringField(TEXT("component"), Scene->GetName());
	Payload->SetStringField(TEXT("mobility"), _LevelHandler::MobilityName(Scene->Mobility));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetMobility(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	EComponentMobility::Type Mobility = EComponentMobility::Static;
	if (!_LevelHandler::ParseMobility(FUnrealMCPUtils::GetStringParam(Params, TEXT("mobility")), Mobility))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mobility must be static, stationary, or movable"));
	}
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	TArray<AActor*> Actors;
	FString Code;
	FString Error;
	const TArray<TSharedPtr<FJsonValue>>* ActorValues = nullptr;
	if (Params.IsValid() && Params->TryGetArrayField(TEXT("actors"), ActorValues))
	{
		TArray<TSharedPtr<FJsonObject>> ActorObjects;
		if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, ActorObjects, Code, Error)
			|| !_LevelHandler::ResolveActors(World, ActorObjects, Actors, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	else
	{
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
		if (!Actor)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Actors.Add(Actor);
	}

	TArray<USceneComponent*> Components;
	for (AActor* Actor : Actors)
	{
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("The level containing '%s' is locked"), *Actor->GetName()));
		}
		USceneComponent* Scene = _LevelHandler::FindSceneComponent(Actor, ComponentName, Code, Error);
		if (!Scene)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Components.Add(Scene);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetMobility", "Set Mobility"));
	TArray<TSharedPtr<FJsonValue>> Results;
	for (int32 Index = 0; Index < Actors.Num(); ++Index)
	{
		USceneComponent* Scene = Components[Index];
		Scene->Modify();
		Scene->SetMobility(Mobility);
		Scene->PostEditChange();
		TSharedPtr<FJsonObject> Json = _LevelHandler::ActorToJson(Actors[Index]);
		Json->SetStringField(TEXT("component"), Scene->GetName());
		Json->SetStringField(TEXT("mobility"), _LevelHandler::MobilityName(Scene->Mobility));
		Results.Add(MakeShared<FJsonValueObject>(Json));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mobility"), _LevelHandler::MobilityName(Mobility));
	Payload->SetArrayField(TEXT("actors"), Results);
	Payload->SetNumberField(TEXT("count"), Results.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetPivot(const TSharedPtr<FJsonObject>& Params) const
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
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetObjectField(TEXT("pivot_offset"), FUnrealMCPUtils::VectorToJson(Actor->GetPivotOffset()));
	return FUnrealMCPResult::Ok(Payload);
}
