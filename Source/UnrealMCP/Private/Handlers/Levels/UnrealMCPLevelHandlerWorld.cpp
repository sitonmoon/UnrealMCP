// Methods split out of UnrealMCPLevelHandler.cpp as an independent translation unit.
#include "Handlers/Levels/UnrealMCPLevelHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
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

FUnrealMCPResult FUnrealMCPLevelHandler::HandleLoadStreaming(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (World->WorldComposition)
	{
		return _LevelHandler::LoadCompositionTile(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")));
	}

	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!StreamingLevel->GetLoadedLevel())
	{
		if (!_LevelHandler::LoadStreamingPackage(World, StreamingLevel, Error))
		{
			return FUnrealMCPResult::Error(TEXT("LoadFailed"), Error);
		}
	}
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::StreamingToJson(World, StreamingLevel));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleUnloadStreaming(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString Fallback = FUnrealMCPUtils::GetStringParam(Params, TEXT("fallback"), TEXT("none")).ToLower();
	if (Fallback != TEXT("none") && Fallback != TEXT("hide") && Fallback != TEXT("remove"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("fallback must be none, hide, or remove"));
	}
	if (World->WorldComposition)
	{
		if (Fallback != TEXT("none"))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("fallback is not supported for World Composition tiles"));
		}
		return _LevelHandler::UnloadCompositionTile(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")));
	}

	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	auto RemoveWithFallback = [this, &Params]() -> FUnrealMCPResult
	{
		FUnrealMCPResult Removed = HandleRemoveStreaming(Params);
		if (Removed.bOk && Removed.Payload.IsValid())
		{
			Removed.Payload->SetBoolField(TEXT("unloaded"), false);
			Removed.Payload->SetStringField(TEXT("fallback"), TEXT("remove"));
		}
		return Removed;
	};
	auto HideWithFallback = [this, World, StreamingLevel]() -> FUnrealMCPResult
	{
		StreamingLevel->SetShouldBeVisibleInEditor(false);
		_LevelHandler::RedrawEditorViewports();
		TSharedPtr<FJsonObject> Payload = _LevelHandler::StreamingToJson(World, StreamingLevel);
		Payload->SetBoolField(TEXT("unloaded"), false);
		Payload->SetStringField(TEXT("fallback"), TEXT("hide"));
		Payload->SetBoolField(TEXT("hidden"), true);
		return FUnrealMCPResult::Ok(Payload);
	};
	auto UnsupportedDetails = [Fallback]()
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("fallback"), Fallback);
		TArray<TSharedPtr<FJsonValue>> Alternatives;
		Alternatives.Add(MakeShared<FJsonValueString>(TEXT("fallback=hide")));
		Alternatives.Add(MakeShared<FJsonValueString>(TEXT("fallback=remove")));
		Details->SetArrayField(TEXT("alternatives"), Alternatives);
		return Details;
	};

	ULevelStreamingDynamic* DynamicLevel = Cast<ULevelStreamingDynamic>(StreamingLevel);
	ULevel* LoadedLevel = StreamingLevel->GetLoadedLevel();
	if (!DynamicLevel)
	{
		if (!LoadedLevel)
		{
			return FUnrealMCPResult::Ok(_LevelHandler::StreamingToJson(World, StreamingLevel));
		}
		if (Fallback == TEXT("remove"))
		{
			return RemoveWithFallback();
		}
		if (Fallback == TEXT("hide"))
		{
			return HideWithFallback();
		}
		return FUnrealMCPResult::Error(
			TEXT("StreamingAlwaysLoaded"),
			TEXT("Always loaded streaming levels stay resident. Pass fallback=hide or fallback=remove, or use level_remove_streaming."),
			UnsupportedDetails());
	}
	if (!LoadedLevel)
	{
		return FUnrealMCPResult::Ok(_LevelHandler::StreamingToJson(World, StreamingLevel));
	}
	if (LoadedLevel->IsPersistentLevel())
	{
		return FUnrealMCPResult::Error(TEXT("PersistentLevel"), TEXT("The persistent level cannot be unloaded"));
	}
	if (World->GetCurrentLevel() == LoadedLevel)
	{
		UEditorLevelUtils::MakeLevelCurrent(World->PersistentLevel, true);
	}
	_LevelHandler::DeselectLevelActors(LoadedLevel);
	if (!World->IsGameWorld())
	{
		if (Fallback == TEXT("remove"))
		{
			return RemoveWithFallback();
		}
		if (Fallback == TEXT("hide"))
		{
			return HideWithFallback();
		}
		// Editor worlds keep streaming levels loaded; DetermineTargetState re-loads them unless the
		// streaming level is removed from the world. Unloading a kept reference is a game-world path.
		return FUnrealMCPResult::Error(
			TEXT("UnloadNotSupported"),
			FString::Printf(
				TEXT("Editor worlds keep streaming level '%s' loaded for editing. Pass fallback=hide or ")
				TEXT("fallback=remove, or use level_remove_streaming / level_set_level visible=false."),
				*StreamingLevel->GetWorldAssetPackageName()),
			UnsupportedDetails());
	}
	DynamicLevel->SetShouldBeLoaded(false);
	DynamicLevel->SetShouldBeVisible(false);
	StreamingLevel->SetShouldBeVisibleInEditor(false);
	World->FlushLevelStreaming();
	if (StreamingLevel->GetLoadedLevel())
	{
		return FUnrealMCPResult::Error(TEXT("UnloadFailed"), FString::Printf(TEXT("Streaming level '%s' is still loaded"), *StreamingLevel->GetWorldAssetPackageName()));
	}
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::StreamingToJson(World, StreamingLevel));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRemoveStreaming(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (World->WorldComposition)
	{
		return _LevelHandler::RemoveCompositionTile(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")));
	}

	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString PackageName = StreamingLevel->GetWorldAssetPackageName();
	ULevel* LoadedLevel = StreamingLevel->GetLoadedLevel();
	if (LoadedLevel)
	{
		if (LoadedLevel->IsPersistentLevel())
		{
			return FUnrealMCPResult::Error(TEXT("PersistentLevel"), TEXT("The persistent level cannot be removed"));
		}
		if (FLevelUtils::IsLevelLocked(LoadedLevel))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The streaming level is locked"));
		}
		if (!UEditorLevelUtils::RemoveLevelFromWorld(LoadedLevel))
		{
			return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Failed to remove '%s'"), *PackageName));
		}
	}
	else
	{
		StreamingLevel->MarkPendingKill();
		World->RemoveStreamingLevel(StreamingLevel);
		World->RefreshStreamingLevels(TArray<ULevelStreaming*>());
		World->MarkPackageDirty();
		World->BroadcastLevelsChanged();
		FEditorDelegates::RefreshLevelBrowser.Broadcast();
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("package"), PackageName);
	Payload->SetBoolField(TEXT("removed"), true);
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetCurrent(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	if (LevelPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("level is required"));
	}

	const FString PackageName = FUnrealMCPUtils::NormalizeLevelPackage(LevelPath);
	ULevel* Level = nullptr;
	if (_LevelHandler::IsPersistentPackage(World, PackageName))
	{
		Level = World->PersistentLevel;
	}
	else
	{
		FString Code;
		FString Error;
		ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, LevelPath, Code, Error);
		if (!StreamingLevel)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Level = StreamingLevel->GetLoadedLevel();
		if (!Level)
		{
			return FUnrealMCPResult::Error(TEXT("LevelNotLoaded"), FString::Printf(TEXT("Streaming level '%s' is not loaded"), *LevelPath));
		}
	}

	UEditorLevelUtils::MakeLevelCurrent(Level);
	if (World->GetCurrentLevel() != Level)
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("Level '%s' could not be made current"), *PackageName));
	}
	return FUnrealMCPResult::Ok(_LevelHandler::BuildCurrentPayload(World));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLevel(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	if (LevelPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("level is required"));
	}

	bool bVisiblePresent = false;
	bool bVisible = false;
	bool bLockedPresent = false;
	bool bLocked = false;
	bool bDistancePresent = false;
	bool bDistanceStreaming = false;
	FString FieldError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("visible"), bVisiblePresent, bVisible, FieldError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("locked"), bLockedPresent, bLocked, FieldError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("distance_streaming"), bDistancePresent, bDistanceStreaming, FieldError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldError);
	}

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, FieldError)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, FieldError)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, FieldError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldError);
	}

	const bool bLayer = Params.IsValid() && Params->HasField(TEXT("layer"));
	FString Layer;
	if (bLayer && !Params->TryGetStringField(TEXT("layer"), Layer))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer must be a string"));
	}
	const bool bParent = Params.IsValid() && Params->HasField(TEXT("parent"));
	FString Parent;
	if (bParent && !Params->TryGetStringField(TEXT("parent"), Parent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent must be a string"));
	}
	const bool bStreamingDistance = Params.IsValid() && Params->HasField(TEXT("streaming_distance"));
	double StreamingDistance = 0.0;
	if (bStreamingDistance && !Params->TryGetNumberField(TEXT("streaming_distance"), StreamingDistance))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("streaming_distance must be a number"));
	}

	const bool bTileField = bLayer || bParent || bStreamingDistance || bDistancePresent;
	if (!bVisiblePresent && !bLockedPresent && !bLocation && !bRotation && !bScale && !bTileField)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("at least one field is required"));
	}

	const FString PackageName = FUnrealMCPUtils::NormalizeLevelPackage(LevelPath);
	if (_LevelHandler::IsLodTilePackage(PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("LodTileNotSupported"), FString::Printf(TEXT("'%s' is a world composition LOD package"), *PackageName));
	}

	if (_LevelHandler::IsPersistentPackage(World, PackageName))
	{
		if (bLocation || bRotation || bScale || bTileField)
		{
			return FUnrealMCPResult::Error(TEXT("PersistentLevel"), TEXT("The persistent level only accepts visible and locked"));
		}
		ULevel* Level = World->PersistentLevel;
		if (bVisiblePresent)
		{
			UEditorLevelUtils::SetLevelVisibility(Level, bVisible, true);
		}
		if (bLockedPresent)
		{
			_LevelHandler::SetLevelLock(Level, bLocked);
		}
		_LevelHandler::RedrawEditorViewports();
		return FUnrealMCPResult::Ok(_LevelHandler::LevelToJson(World, Level));
	}

	if (World->WorldComposition)
	{
		if (bRotation || bScale)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rotation and scale are not used on a world composition map"));
		}
		FString Code;
		FString Error;
		const FWorldCompositionTile* FoundTile = _LevelHandler::FindCompositionTile(World, PackageName, Code, Error);
		if (!FoundTile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		const FWorldCompositionTile Tile = *FoundTile;
		ULevel* LoadedLevel = _LevelHandler::FindLoadedLevelByPackage(World, Tile.PackageName.ToString());
		if ((bVisiblePresent || bLockedPresent) && !LoadedLevel)
		{
			return FUnrealMCPResult::Error(TEXT("LevelNotLoaded"), FString::Printf(TEXT("Streaming level '%s' is not loaded"), *PackageName));
		}

		FWorldTileInfo Info = Tile.Info;
		const FIntVector OldAbsolute = Info.AbsolutePosition;
		FIntVector NewAbsolute = OldAbsolute;
		if (bLocation)
		{
			if (!FMath::IsFinite(Location.X) || !FMath::IsFinite(Location.Y) || !FMath::IsFinite(Location.Z)
				|| FMath::Abs(Location.X) > MAX_int32 || FMath::Abs(Location.Y) > MAX_int32 || FMath::Abs(Location.Z) > MAX_int32)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("location is outside the integer tile position range"));
			}
			NewAbsolute = FIntVector(FMath::RoundToInt(Location.X), FMath::RoundToInt(Location.Y), FMath::RoundToInt(Location.Z));
		}

		FString ParentPackage = Info.ParentTilePackageName;
		if (bParent)
		{
			ParentPackage = Parent.IsEmpty() ? FName(NAME_None).ToString() : FUnrealMCPUtils::NormalizeLevelPackage(Parent);
			if (!ParentPackage.IsEmpty() && !ParentPackage.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				if (_LevelHandler::IsLodTilePackage(ParentPackage))
				{
					return FUnrealMCPResult::Error(TEXT("LodTileNotSupported"), FString::Printf(TEXT("'%s' is a world composition LOD package"), *ParentPackage));
				}
				if (!World->WorldComposition->DoesTileExists(FName(*ParentPackage)))
				{
					TArray<FString> TileNames;
					for (const ULevelStreaming* TileStreaming : World->WorldComposition->TilesStreaming)
					{
						if (TileStreaming)
						{
							TileNames.Add(TileStreaming->GetWorldAssetPackageName());
						}
					}
					return FUnrealMCPUtils::NotFoundError(
						TEXT("ParentNotFound"),
						TEXT("world composition tile"),
						ParentPackage,
						FString::Printf(TEXT("Parent tile '%s' was not found"), *ParentPackage),
						TileNames);
				}
			}
		}
		if (_LevelHandler::TileParentCycles(World, Tile.PackageName, ParentPackage))
		{
			return FUnrealMCPResult::Error(TEXT("ParentCycle"), TEXT("The parent tile would create a cycle"));
		}

		FWorldCompositionTile Preview = Tile;
		Preview.Info.AbsolutePosition = NewAbsolute;
		if (bVisiblePresent && bVisible && !_LevelHandler::TileShouldBeVisible(World, Preview))
		{
			return FUnrealMCPResult::Error(TEXT("TileOutsideEditableArea"), TEXT("The tile is outside the editable world area"));
		}

		if (bLocation || bParent)
		{
			FIntVector ParentAbsolute = FIntVector::ZeroValue;
			if (!ParentPackage.IsEmpty() && !ParentPackage.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				ParentAbsolute = World->WorldComposition->GetTileInfo(FName(*ParentPackage)).AbsolutePosition;
			}
			Info.ParentTilePackageName = ParentPackage;
			Info.AbsolutePosition = NewAbsolute;
			Info.Position = NewAbsolute - ParentAbsolute;
		}
		if (bLayer)
		{
			Info.Layer.Name = Layer;
		}
		if (bStreamingDistance)
		{
			Info.Layer.StreamingDistance = FMath::RoundToInt(StreamingDistance);
		}
		if (bDistancePresent)
		{
			Info.Layer.DistanceStreamingEnabled = bDistanceStreaming;
		}
		if (bLocation || bTileField)
		{
			World->WorldComposition->OnTileInfoUpdated(Tile.PackageName, Info);
		}

		const bool bWasVisible = LoadedLevel && LoadedLevel->bIsVisible;
		if (LoadedLevel && bWasVisible && (bLocation || bParent))
		{
			if (!_LevelHandler::TileShouldBeVisible(World, Preview))
			{
				UEditorLevelUtils::SetLevelVisibility(LoadedLevel, false, true);
			}
			if (NewAbsolute != OldAbsolute)
			{
				LoadedLevel->ApplyWorldOffset(FVector(NewAbsolute - OldAbsolute), false);
			}
		}
		if (bVisiblePresent)
		{
			UEditorLevelUtils::SetLevelVisibility(LoadedLevel, bVisible, true);
		}
		if (bLockedPresent)
		{
			_LevelHandler::SetLevelLock(LoadedLevel, bLocked);
		}
		_LevelHandler::RedrawEditorViewports();

		const FWorldCompositionTile* Updated = _LevelHandler::FindCompositionTile(World, PackageName, Code, Error);
		return Updated ? FUnrealMCPResult::Ok(_LevelHandler::TileToJson(World, *Updated)) : FUnrealMCPResult::Error(Code, Error);
	}

	if (bTileField)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer, parent, and streaming distance are only used on a world composition map"));
	}

	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, PackageName, Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	ULevel* LoadedLevel = StreamingLevel->GetLoadedLevel();
	if ((bVisiblePresent || bLockedPresent) && !LoadedLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotLoaded"), FString::Printf(TEXT("Streaming level '%s' is not loaded"), *PackageName));
	}
	if (bLocation || bRotation || bScale)
	{
		const FTransform Current = StreamingLevel->LevelTransform;
		const FVector NewLocation = bLocation ? Location : Current.GetLocation();
		const FRotator NewRotation = bRotation ? Rotation : Current.Rotator();
		const FVector NewScale = bScale ? Scale : Current.GetScale3D();
		FLevelUtils::SetEditorTransform(StreamingLevel, FTransform(NewRotation, NewLocation, NewScale), true);
	}
	if (bVisiblePresent)
	{
		UEditorLevelUtils::SetLevelVisibility(LoadedLevel, bVisible, true);
		if (LoadedLevel->bIsVisible != bVisible)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetBoolField(TEXT("requested"), bVisible);
			Details->SetBoolField(TEXT("actual"), LoadedLevel->bIsVisible != 0);
			return FUnrealMCPResult::Error(
				TEXT("VisibilityFailed"),
				FString::Printf(
					TEXT("Requested visible=%s but the level reports visible=%s"),
					bVisible ? TEXT("true") : TEXT("false"),
					LoadedLevel->bIsVisible ? TEXT("true") : TEXT("false")),
				Details);
		}
	}
	if (bLockedPresent)
	{
		_LevelHandler::SetLevelLock(LoadedLevel, bLocked);
	}
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::StreamingToJson(World, StreamingLevel));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetWorldSettings(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	AWorldSettings* Settings = World->GetWorldSettings();
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("NoWorldSettings"), TEXT("The world has no World Settings actor"));
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Settings);
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false))
	{
		TSharedPtr<FJsonObject> Properties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(Settings, Properties, PropertyError))
		{
			return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(PropertyError, TEXT("InvalidRequest")), PropertyError);
		}
		Payload->SetObjectField(TEXT("properties"), Properties);
	}
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetWorldSettings(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (!Values.IsValid() || Values->Values.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("values object is required"));
	}
	AWorldSettings* Settings = World->GetWorldSettings();
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("NoWorldSettings"), TEXT("The world has no World Settings actor"));
	}

	FString Error;
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetWorldSettings", "Set World Settings"));
	FUnrealMCPDirtyGuard Guard(World);
	if (!_LevelHandler::ApplyProperties(Settings, Values, Error))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(Error, TEXT("SetPropertyFailed")), Error);
	}
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::ActorToJson(Settings));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleBuildNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UNavigationSystemV1* NavSys = _LevelHandler::GetNavigationSystem(World);
	if (!NavSys)
	{
		return FUnrealMCPResult::Error(TEXT("NavigationUnavailable"), TEXT("This world has no navigation system"));
	}
	if (UNavigationSystemV1::IsNavigationBeingBuilt(World))
	{
		return FUnrealMCPResult::Error(TEXT("NavigationBuildInProgress"), TEXT("Navigation is already being built"));
	}

	FNavigationSystem::Build(*World);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("building"), UNavigationSystemV1::IsNavigationBeingBuilt(World));
	Payload->SetNumberField(TEXT("remaining_tasks"), NavSys->GetNumRemainingBuildTasks());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UNavigationSystemV1* NavSys = _LevelHandler::GetNavigationSystem(World);
	if (!NavSys)
	{
		return FUnrealMCPResult::Error(TEXT("NavigationUnavailable"), TEXT("This world has no navigation system"));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("building"), UNavigationSystemV1::IsNavigationBeingBuilt(World));
	Payload->SetNumberField(TEXT("remaining_tasks"), NavSys->GetNumRemainingBuildTasks());

	ANavigationData* NavData = NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate);
	const bool bHasNavData = NavData != nullptr;
	Payload->SetBoolField(TEXT("has_nav_data"), bHasNavData);
	Payload->SetStringField(TEXT("nav_data"), bHasNavData ? NavData->GetName() : FString());
	if (bHasNavData)
	{
		const FBox Bounds = NavData->GetBounds();
		if (Bounds.IsValid)
		{
			Payload->SetObjectField(TEXT("bounds_min"), FUnrealMCPUtils::VectorToJson(Bounds.Min));
			Payload->SetObjectField(TEXT("bounds_max"), FUnrealMCPUtils::VectorToJson(Bounds.Max));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Agents;
	for (const FNavDataConfig& Agent : NavSys->GetSupportedAgents())
	{
		Agents.Add(MakeShareable(new FJsonValueString(Agent.Name.ToString())));
	}
	Payload->SetArrayField(TEXT("agents"), Agents);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleProjectNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UNavigationSystemV1* NavSys = _LevelHandler::GetNavigationSystem(World);
	if (!NavSys)
	{
		return FUnrealMCPResult::Error(TEXT("NavigationUnavailable"), TEXT("This world has no navigation system"));
	}
	if (!NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
	{
		return FUnrealMCPResult::Error(TEXT("NavigationNotBuilt"), TEXT("Navigation data has not been built"));
	}

	FVector Location = FVector::ZeroVector;
	FString Error;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("location"), Location, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FVector Extent = FVector::ZeroVector;
	bool bExtent = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("extent"), Extent, bExtent, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	FNavLocation Projected;
	const bool bHit = bExtent
		? NavSys->ProjectPointToNavigation(Location, Projected, Extent)
		: NavSys->ProjectPointToNavigation(Location, Projected);
	if (!bHit)
	{
		return FUnrealMCPResult::Error(TEXT("PointOffNavMesh"), TEXT("The point is not on the navigation mesh"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Projected.Location));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleFindNavigationPath(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UNavigationSystemV1* NavSys = _LevelHandler::GetNavigationSystem(World);
	if (!NavSys)
	{
		return FUnrealMCPResult::Error(TEXT("NavigationUnavailable"), TEXT("This world has no navigation system"));
	}
	if (!NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
	{
		return FUnrealMCPResult::Error(TEXT("NavigationNotBuilt"), TEXT("Navigation data has not been built"));
	}

	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	FString Error;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("start"), Start, Error)
		|| !_LevelHandler::ReadRequiredVector(Params, TEXT("end"), End, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Start, End);
	if (!Path || Path->PathPoints.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("PathNotFound"), TEXT("No navigation path was found"));
	}

	TArray<TSharedPtr<FJsonValue>> Points;
	float Length = 0.0f;
	for (int32 Index = 0; Index < Path->PathPoints.Num(); ++Index)
	{
		Points.Add(MakeShareable(new FJsonValueObject(FUnrealMCPUtils::VectorToJson(Path->PathPoints[Index]))));
		if (Index > 0)
		{
			Length += FVector::Distance(Path->PathPoints[Index - 1], Path->PathPoints[Index]);
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("points"), Points);
	Payload->SetNumberField(TEXT("length"), Length);
	Payload->SetBoolField(TEXT("partial"), Path->IsPartial());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListLayers(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	ULayersSubsystem* Layers = _LevelHandler::GetLayers();
	if (!Layers)
	{
		return FUnrealMCPResult::Error(TEXT("LayersUnavailable"), TEXT("The editor layers subsystem is not available"));
	}
	TArray<ULayer*> AllLayers;
	Layers->AddAllLayersTo(AllLayers);
	AllLayers.RemoveAll([](const ULayer* Layer) { return Layer == nullptr; });
	AllLayers.Sort([](const ULayer& Left, const ULayer& Right)
	{
		return Left.LayerName.ToString() < Right.LayerName.ToString();
	});
	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 50, 500, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	static const TArray<FString> LayerFields = {
		TEXT("name"),
		TEXT("visible"),
		TEXT("actor_count"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), LayerFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 Start = FMath::Min(Offset, AllLayers.Num());
	const int32 End = FMath::Min(AllLayers.Num(), Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Items;
	Items.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		ULayer* Layer = AllLayers[Index];
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("name")))
		{
			Item->SetStringField(TEXT("name"), Layer->LayerName.ToString());
		}
		if (Fields.Matches(TEXT("visible")))
		{
			Item->SetBoolField(TEXT("visible"), Layer->bIsVisible != 0);
		}
		if (Fields.Matches(TEXT("actor_count")))
		{
			Item->SetNumberField(TEXT("actor_count"), _LevelHandler::LayerActorCount(Layers, Layer));
		}
		Items.Add(MakeShared<FJsonValueObject>(Item));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("layers"), Items);
	Payload->SetNumberField(TEXT("total"), AllLayers.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetBoolField(TEXT("truncated"), End < AllLayers.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLayer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	ULayersSubsystem* Layers = _LevelHandler::GetLayers();
	if (!Layers)
	{
		return FUnrealMCPResult::Error(TEXT("LayersUnavailable"), TEXT("The editor layers subsystem is not available"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	bool bVisiblePresent = false;
	bool bVisible = false;
	bool bCreatePresent = false;
	bool bCreate = false;
	bool bRemovePresent = false;
	bool bRemove = false;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("visible"), bVisiblePresent, bVisible, BoolError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("create"), bCreatePresent, bCreate, BoolError)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("remove"), bRemovePresent, bRemove, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}
	if (bCreate && bRemove)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("create and remove cannot both be set"));
	}
	if (!bVisiblePresent && !bCreate && !bRemove)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("visible, create, or remove is required"));
	}

	const FName LayerName(*Name);
	const bool bExists = Layers->IsLayer(LayerName);
	if (bRemove)
	{
		if (!bExists)
		{
			return _LevelHandler::LayerNotFound(Layers, Name);
		}
		Layers->DeleteLayer(LayerName);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Name);
		Payload->SetBoolField(TEXT("removed"), true);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!bExists)
	{
		if (!bCreate)
		{
			return _LevelHandler::LayerNotFound(Layers, Name);
		}
		if (!Layers->CreateLayer(LayerName))
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to create layer '%s'"), *Name));
		}
	}
	if (bVisiblePresent)
	{
		Layers->SetLayerVisibility(LayerName, bVisible);
	}

	TArray<ULayer*> AllLayers;
	Layers->AddAllLayersTo(AllLayers);
	for (ULayer* Layer : AllLayers)
	{
		if (Layer && Layer->LayerName == LayerName)
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("name"), Layer->LayerName.ToString());
			Payload->SetBoolField(TEXT("visible"), Layer->bIsVisible != 0);
			Payload->SetNumberField(TEXT("actor_count"), _LevelHandler::LayerActorCount(Layers, Layer));
			Payload->SetBoolField(TEXT("created"), bCreate && !bExists);
			return FUnrealMCPResult::Ok(Payload);
		}
	}
	return _LevelHandler::LayerNotFound(Layers, Name);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAddActorsToLayer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	ULayersSubsystem* Layers = _LevelHandler::GetLayers();
	if (!Layers)
	{
		return FUnrealMCPResult::Error(TEXT("LayersUnavailable"), TEXT("The editor layers subsystem is not available"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("layer"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer is required"));
	}
	const FName LayerName(*Name);
	if (!Layers->IsLayer(LayerName))
	{
		return _LevelHandler::LayerNotFound(Layers, Name);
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
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
		}
	}
	if (!Layers->AddActorsToLayer(Actors, LayerName))
	{
		return FUnrealMCPResult::Error(TEXT("LayerUpdateFailed"), FString::Printf(TEXT("Failed to add actors to layer '%s'"), *Name));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("layer"), Name);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRemoveActorsFromLayer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	ULayersSubsystem* Layers = _LevelHandler::GetLayers();
	if (!Layers)
	{
		return FUnrealMCPResult::Error(TEXT("LayersUnavailable"), TEXT("The editor layers subsystem is not available"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("layer"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("layer is required"));
	}
	const FName LayerName(*Name);
	if (!Layers->IsLayer(LayerName))
	{
		return _LevelHandler::LayerNotFound(Layers, Name);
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
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
		}
	}
	if (!Layers->RemoveActorsFromLayer(Actors, LayerName))
	{
		return FUnrealMCPResult::Error(TEXT("LayerUpdateFailed"), FString::Printf(TEXT("Failed to remove actors from layer '%s'"), *Name));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("layer"), Name);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListFoliage(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	AInstancedFoliageActor* FoliageActor = _LevelHandler::GetFoliageActor(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), false, Code, Error);
	if (!FoliageActor && Code == TEXT("LevelNotFound"))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString TypeFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("foliage_type"));
	UFoliageType* FilterType = nullptr;
	if (!TypeFilter.IsEmpty())
	{
		FilterType = _LevelHandler::LoadFoliageType(TypeFilter, Code, Error);
		if (!FilterType)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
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

	TArray<UFoliageType*> ListedTypes;
	if (FoliageActor)
	{
		for (const TPair<UFoliageType*, TUniqueObj<FFoliageInfo>>& Pair : FoliageActor->FoliageInfos)
		{
			UFoliageType* FoliageType = Pair.Key;
			if (!FoliageType)
			{
				continue;
			}
			const bool bSelected = !FilterType || FoliageType == FilterType || FoliageType->GetPathName().Equals(FilterType->GetPathName(), ESearchCase::IgnoreCase);
			if (!TypeFilter.IsEmpty() && !bSelected)
			{
				continue;
			}
			ListedTypes.Add(FoliageType);
		}
	}
	ListedTypes.Sort([](const UFoliageType& Left, const UFoliageType& Right)
	{
		return Left.GetPathName().Compare(Right.GetPathName()) < 0;
	});

	int32 TypeOffset = 0;
	int32 TypeLimit = 0;
	const FUnrealMCPResult TypePage = _LevelHandler::ReadPage(
		Params, 50, 500, TEXT("type_offset"), TEXT("type_limit"), TypeOffset, TypeLimit);
	if (!TypePage.bOk)
	{
		return TypePage;
	}
	TArray<TSharedPtr<FJsonValue>> Types;
	TArray<TSharedPtr<FJsonValue>> Instances;
	int32 InstanceTotal = 0;
	int32 TypeTotal = 0;
	for (UFoliageType* FoliageType : ListedTypes)
	{
		const TUniqueObj<FFoliageInfo>* InfoPtr = FoliageActor->FoliageInfos.Find(FoliageType);
		if (!InfoPtr)
		{
			continue;
		}
		const FFoliageInfo& Info = InfoPtr->Get();
		const int32 TypeIndex = TypeTotal++;
		if (TypeIndex >= TypeOffset && TypeIndex < TypeOffset + TypeLimit)
		{
			TSharedPtr<FJsonObject> TypeJson = MakeShared<FJsonObject>();
			TypeJson->SetStringField(TEXT("foliage_type"), FoliageType->GetPathName());
			TypeJson->SetStringField(TEXT("name"), FoliageType->GetName());
			TypeJson->SetNumberField(TEXT("count"), Info.Instances.Num());
			Types.Add(MakeShareable(new FJsonValueObject(TypeJson)));
		}
		if (!FilterType)
		{
			continue;
		}
		InstanceTotal = Info.Instances.Num();
		const int32 End = FMath::Min(Info.Instances.Num(), Offset + Limit);
		for (int32 Index = Offset; Index < End; ++Index)
		{
			const FFoliageInstance& Instance = Info.Instances[Index];
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetNumberField(TEXT("index"), Index);
			Item->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Instance.Location));
			Item->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Instance.Rotation));
			Item->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(Instance.DrawScale3D));
			Instances.Add(MakeShareable(new FJsonValueObject(Item)));
		}
	}

	const int32 TypeEnd = FMath::Min(TypeTotal, TypeOffset + TypeLimit);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("types"), Types);
	Payload->SetNumberField(TEXT("type_count"), TypeTotal);
	Payload->SetNumberField(TEXT("types_total"), TypeTotal);
	Payload->SetNumberField(TEXT("types_offset"), TypeOffset);
	Payload->SetNumberField(TEXT("types_limit"), TypeLimit);
	Payload->SetNumberField(TEXT("types_count"), Types.Num());
	Payload->SetBoolField(TEXT("types_truncated"), TypeEnd < TypeTotal);
	if (FilterType)
	{
		const int32 InstanceEnd = FMath::Min(InstanceTotal, Offset + Limit);
		Payload->SetNumberField(TEXT("total"), InstanceTotal);
		Payload->SetNumberField(TEXT("offset"), Offset);
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Instances.Num());
		Payload->SetBoolField(TEXT("truncated"), InstanceTotal > InstanceEnd);
		Payload->SetArrayField(TEXT("instances"), Instances);
	}
	else
	{
		Payload->SetNumberField(TEXT("total"), TypeTotal);
		Payload->SetNumberField(TEXT("offset"), TypeOffset);
		Payload->SetNumberField(TEXT("limit"), TypeLimit);
		Payload->SetNumberField(TEXT("count"), Types.Num());
		Payload->SetBoolField(TEXT("truncated"), TypeEnd < TypeTotal);
	}
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAddFoliage(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	UFoliageType* FoliageType = _LevelHandler::LoadFoliageType(FUnrealMCPUtils::GetStringParam(Params, TEXT("foliage_type")), Code, Error);
	if (!FoliageType)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("instances"), Values) || !Values || Values->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("instances must not be empty"));
	}
	if (Values->Num() > _LevelHandler::GMaxBatchActors)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyActors"), FString::Printf(TEXT("instances is limited to %d entries"), _LevelHandler::GMaxBatchActors));
	}

	TArray<FFoliageInstance> NewInstances;
	TArray<const FFoliageInstance*> InstancePtrs;
	NewInstances.Reserve(Values->Num());
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("instances entries must be objects"));
		}
		FFoliageInstance Instance;
		if (!_LevelHandler::ReadRequiredVector(*Object, TEXT("location"), Instance.Location, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		bool bRotation = false;
		bool bScale = false;
		if (!FUnrealMCPUtils::ReadPartialRotator(*Object, TEXT("rotation"), Instance.Rotation, bRotation, Error)
			|| !FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("scale"), Instance.DrawScale3D, bScale, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		NewInstances.Add(Instance);
	}
	InstancePtrs.Reserve(NewInstances.Num());
	for (const FFoliageInstance& Instance : NewInstances)
	{
		InstancePtrs.Add(&Instance);
	}

	AInstancedFoliageActor* FoliageActor = _LevelHandler::GetFoliageActor(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), true, Code, Error);
	if (!FoliageActor)
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("CreateFailed") : Code, Error.IsEmpty() ? TEXT("Failed to create the foliage actor") : Error);
	}
	FFoliageInfo* Info = FoliageActor->FindInfo(FoliageType);
	UFoliageType* AddedType = FoliageType;
	if (!Info)
	{
		AddedType = FoliageActor->AddFoliageType(FoliageType, &Info);
		if (!AddedType)
		{
			AddedType = FoliageType;
		}
	}
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to add the foliage type"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "AddFoliage", "Add Foliage"));
	FoliageActor->Modify();
	Info->AddInstances(FoliageActor, AddedType, InstancePtrs);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("foliage_type"), AddedType->GetPathName());
	Payload->SetNumberField(TEXT("count"), InstancePtrs.Num());
	Payload->SetNumberField(TEXT("total"), Info->Instances.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRemoveFoliage(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	UFoliageType* FoliageType = _LevelHandler::LoadFoliageType(FUnrealMCPUtils::GetStringParam(Params, TEXT("foliage_type")), Code, Error);
	if (!FoliageType)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("indices"), Values) || !Values || Values->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("indices must not be empty"));
	}
	if (Values->Num() > _LevelHandler::GMaxBatchActors)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyActors"), FString::Printf(TEXT("indices is limited to %d entries"), _LevelHandler::GMaxBatchActors));
	}

	AInstancedFoliageActor* FoliageActor = _LevelHandler::GetFoliageActor(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), false, Code, Error);
	if (!FoliageActor)
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("FoliageNotFound") : Code, Error.IsEmpty() ? TEXT("The level has no foliage") : Error);
	}
	FFoliageInfo* Info = FoliageActor->FindInfo(FoliageType);
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("FoliageNotFound"), FString::Printf(TEXT("'%s' is not painted in this level"), *FoliageType->GetPathName()));
	}

	TArray<int32> Indices;
	TSet<int32> Seen;
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		double Number = 0.0;
		if (!Value.IsValid() || !Value->TryGetNumber(Number) || Number < 0.0 || FMath::Frac(Number) != 0.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("indices must be non-negative integers"));
		}
		const int32 Index = static_cast<int32>(Number);
		if (!Info->Instances.IsValidIndex(Index) || Seen.Contains(Index))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Foliage index %d is invalid"), Index));
		}
		Seen.Add(Index);
		Indices.Add(Index);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RemoveFoliage", "Remove Foliage"));
	FoliageActor->Modify();
	Info->RemoveInstances(FoliageActor, Indices, true);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("foliage_type"), FoliageType->GetPathName());
	Payload->SetNumberField(TEXT("count"), Indices.Num());
	Payload->SetNumberField(TEXT("total"), Info->Instances.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleBuildLighting(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!GUnrealEd)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("The Unreal editor is not available"));
	}
	if (GUnrealEd->IsLightingBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(TEXT("LightingBuildInProgress"), TEXT("A lighting build is already running"));
	}

	const FString QualityName = FUnrealMCPUtils::GetStringParam(Params, TEXT("quality"));
	ELightingBuildQuality Quality = Quality_Preview;
	if (QualityName.IsEmpty() || QualityName.Equals(TEXT("preview"), ESearchCase::IgnoreCase))
	{
		Quality = Quality_Preview;
	}
	else if (QualityName.Equals(TEXT("medium"), ESearchCase::IgnoreCase))
	{
		Quality = Quality_Medium;
	}
	else if (QualityName.Equals(TEXT("high"), ESearchCase::IgnoreCase))
	{
		Quality = Quality_High;
	}
	else if (QualityName.Equals(TEXT("production"), ESearchCase::IgnoreCase))
	{
		Quality = Quality_Production;
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("quality must be preview, medium, high, or production"));
	}
	bool bCurrentPresent = false;
	bool bCurrentLevel = false;
	FString BoolError;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("current_level"), bCurrentPresent, bCurrentLevel, BoolError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError);
	}

	FLightingBuildOptions Options;
	Options.QualityLevel = Quality;
	Options.bOnlyBuildCurrentLevel = bCurrentLevel;
	GUnrealEd->BuildLighting(Options);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("building"), GUnrealEd->IsLightingBuildCurrentlyRunning());
	Payload->SetBoolField(TEXT("exporting"), GUnrealEd->IsLightingBuildCurrentlyExporting());
	Payload->SetStringField(TEXT("quality"), QualityName.IsEmpty() ? TEXT("preview") : QualityName.ToLower());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetLighting(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	if (!GUnrealEd)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("The Unreal editor is not available"));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("building"), GUnrealEd->IsLightingBuildCurrentlyRunning());
	Payload->SetBoolField(TEXT("exporting"), GUnrealEd->IsLightingBuildCurrentlyExporting());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleTrace(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	FString Error;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("start"), Start, Error)
		|| !_LevelHandler::ReadRequiredVector(Params, TEXT("end"), End, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Start.Equals(End))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("start and end must be different"));
	}
	ECollisionChannel Channel = ECC_Visibility;
	if (!FUnrealMCPUtils::ParseTraceChannel(FUnrealMCPUtils::GetStringParam(Params, TEXT("channel")), Channel))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("channel must be visibility, camera, world_static, or world_dynamic"));
	}
	bool bComplexPresent = false;
	bool bComplex = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("complex"), bComplexPresent, bComplex, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(LevelTrace), bComplex);
	FHitResult Hit;
	World->LineTraceSingleByChannel(Hit, Start, End, Channel, QueryParams);
	return FUnrealMCPResult::Ok(_LevelHandler::TraceToJson(World, Start, Hit));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleTraceViewport(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level viewport is active"));
	}
	double Distance = 100000.0;
	if (Params.IsValid() && Params->HasField(TEXT("distance")) && !Params->TryGetNumberField(TEXT("distance"), Distance))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("distance must be a number"));
	}
	if (Distance <= 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("distance must be positive"));
	}
	const FVector Start = Client->GetViewLocation();
	const FVector End = Start + Client->GetViewRotation().Vector() * static_cast<float>(Distance);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(LevelTraceViewport), false);
	FHitResult Hit;
	World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, QueryParams);
	return FUnrealMCPResult::Ok(_LevelHandler::TraceToJson(World, Start, Hit));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListLandscapes(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	static const TArray<FString> AllowedFields = {
		TEXT("name"),
		TEXT("level"),
		TEXT("location"),
		TEXT("resolution"),
		TEXT("component_count"),
		TEXT("material"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	TArray<TSharedPtr<FJsonValue>> Landscapes;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level)
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (const ALandscapeProxy* Landscape = Cast<ALandscapeProxy>(Actor))
			{
				Landscapes.Add(MakeShareable(new FJsonValueObject(_LevelHandler::LandscapeToJson(Landscape))));
			}
		}
	}
	auto SortKey = [](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
		return Row.IsValid()
			? Row->GetStringField(TEXT("level")) + TEXT("|") + Row->GetStringField(TEXT("name"))
			: FString();
	};
	Landscapes.Sort([&SortKey](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		return SortKey(A) < SortKey(B);
	});
	if (!Fields.bAll)
	{
		for (TSharedPtr<FJsonValue>& Value : Landscapes)
		{
			if (const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr)
			{
				Value = MakeShared<FJsonValueObject>(FUnrealMCPUtils::ProjectObject(Row, Fields));
			}
		}
	}
	int32 PageOffset = 0;
	int32 PageLimit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 0, 2000, TEXT("offset"), TEXT("limit"), PageOffset, PageLimit);
	if (!Page.bOk)
	{
		return Page;
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("landscapes"), Landscapes);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("landscapes"), PageOffset, PageLimit);
	Payload->SetNumberField(TEXT("landscapes_total"), Payload->GetNumberField(TEXT("total")));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetLandscapeHeight(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	int32 X = 0;
	int32 Y = 0;
	int32 Width = 0;
	int32 Height = 0;
	FString Error;
	if (!_LevelHandler::ReadLandscapeRect(Params, X, Y, Width, Height, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FString Code;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("LandscapeNotFound"), TEXT("The landscape has no info"));
	}
	TArray<uint16> Samples;
	Samples.SetNumZeroed(Width * Height);
	UPackage* Package = Landscape->GetOutermost();
	const bool bWasDirty = Package && Package->IsDirty();
	{
		FLandscapeEditDataInterface Editor(Info);
		Editor.GetHeightDataFast(X, Y, X + Width - 1, Y + Height - 1, Samples.GetData(), Width);
	}
	if (Package && !bWasDirty)
	{
		// The edit interface touches the package; a read must not leave the map dirty.
		Package->SetDirtyFlag(false);
	}
	uint16 MinHeight = MAX_uint16;
	uint16 MaxHeight = 0;
	for (uint16 Sample : Samples)
	{
		MinHeight = FMath::Min(MinHeight, Sample);
		MaxHeight = FMath::Max(MaxHeight, Sample);
	}
	if (Samples.Num() == 0)
	{
		MinHeight = 0;
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::LandscapeToJson(Landscape);
	Payload->SetNumberField(TEXT("x"), X);
	Payload->SetNumberField(TEXT("y"), Y);
	Payload->SetNumberField(TEXT("width"), Width);
	Payload->SetNumberField(TEXT("height"), Height);
	Payload->SetNumberField(TEXT("min"), MinHeight);
	Payload->SetNumberField(TEXT("max"), MaxHeight);
	if (Width <= _LevelHandler::GMaxLandscapeSamples && Height <= _LevelHandler::GMaxLandscapeSamples)
	{
		TArray<TSharedPtr<FJsonValue>> JsonSamples;
		JsonSamples.Reserve(Samples.Num());
		for (uint16 Sample : Samples)
		{
			JsonSamples.Add(MakeShareable(new FJsonValueNumber(Sample)));
		}
		Payload->SetArrayField(TEXT("samples"), JsonSamples);
	}
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLandscapeHeight(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	int32 X = 0;
	int32 Y = 0;
	int32 Width = 0;
	int32 Height = 0;
	FString Error;
	if (!_LevelHandler::ReadLandscapeRect(Params, X, Y, Width, Height, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bHeight = Params.IsValid() && Params->HasField(TEXT("height"));
	const bool bRaw = Params.IsValid() && Params->HasField(TEXT("raw"));
	if (bHeight == bRaw)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("provide either height or raw"));
	}
	TArray<uint16> Samples;
	Samples.SetNumUninitialized(Width * Height);
	if (bHeight)
	{
		double HeightValue = 0.0;
		if (!Params->TryGetNumberField(TEXT("height"), HeightValue) || HeightValue < 0.0 || HeightValue > MAX_uint16 || FMath::Frac(HeightValue) != 0.0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("height must be an integer from 0 to 65535"));
		}
		for (uint16& Sample : Samples)
		{
			Sample = static_cast<uint16>(HeightValue);
		}
	}
	else
	{
		FString RawPath;
		if (!Params->TryGetStringField(TEXT("raw"), RawPath) || RawPath.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("raw must be a file path"));
		}
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *RawPath))
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), FString::Printf(TEXT("Failed to read '%s'"), *RawPath));
		}
		const int32 Expected = Width * Height * static_cast<int32>(sizeof(uint16));
		if (Bytes.Num() != Expected)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("raw file must be %d bytes"), Expected));
		}
		FMemory::Memcpy(Samples.GetData(), Bytes.GetData(), Bytes.Num());
	}

	FString Code;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(Landscape))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The landscape level is locked"));
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("LandscapeNotFound"), TEXT("The landscape has no info"));
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetLandscapeHeight", "Set Landscape Height"));
	Landscape->Modify();
	FLandscapeEditDataInterface Editor(Info);
	Editor.SetHeightData(X, Y, X + Width - 1, Y + Height - 1, Samples.GetData(), Width, true);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::LandscapeToJson(Landscape);
	Payload->SetNumberField(TEXT("count"), Samples.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListLandscapeLayers(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!Info)
	{
		return FUnrealMCPResult::Error(TEXT("LandscapeNotFound"), TEXT("The landscape has no info"));
	}
	TArray<ULandscapeGrassType*> GrassTypes;
	if (UMaterial* BaseMaterial = Landscape->LandscapeMaterial ? Landscape->LandscapeMaterial->GetMaterial() : nullptr)
	{
		for (UMaterialExpression* Expression : BaseMaterial->Expressions)
		{
			const UMaterialExpressionLandscapeGrassOutput* GrassOutput = Cast<UMaterialExpressionLandscapeGrassOutput>(Expression);
			if (!GrassOutput)
			{
				continue;
			}
			for (const FGrassInput& Input : GrassOutput->GrassTypes)
			{
				if (Input.GrassType)
				{
					GrassTypes.Add(Input.GrassType);
				}
			}
		}
	}
	TArray<TSharedPtr<FJsonValue>> GrassJson;
	for (ULandscapeGrassType* GrassType : GrassTypes)
	{
		if (GrassType)
		{
			GrassJson.Add(MakeShareable(new FJsonValueString(GrassType->GetPathName())));
		}
	}
	int32 LayerOffset = 0;
	int32 LayerLimit = 0;
	const FUnrealMCPResult LayerPage = _LevelHandler::ReadPage(
		Params, 0, 2000, TEXT("offset"), TEXT("limit"), LayerOffset, LayerLimit);
	if (!LayerPage.bOk)
	{
		return LayerPage;
	}
	static const TArray<FString> LayerFields = {
		TEXT("name"),
		TEXT("layer_info"),
		TEXT("grass"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), LayerFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 LayerStart = FMath::Min(LayerOffset, Info->Layers.Num());
	const int32 LayerEnd = FMath::Min(Info->Layers.Num(), LayerStart + LayerLimit);
	TArray<TSharedPtr<FJsonValue>> Layers;
	for (int32 LayerIndex = LayerStart; LayerIndex < LayerEnd; ++LayerIndex)
	{
		const FLandscapeInfoLayerSettings& Layer = Info->Layers[LayerIndex];
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("name")))
		{
			Item->SetStringField(TEXT("name"), Layer.LayerName.ToString());
		}
		if (Fields.Matches(TEXT("layer_info")))
		{
			Item->SetStringField(TEXT("layer_info"), Layer.LayerInfoObj ? Layer.LayerInfoObj->GetPathName() : FString());
		}
		if (Fields.Matches(TEXT("grass")))
		{
			Item->SetArrayField(TEXT("grass"), GrassJson);
		}
		Layers.Add(MakeShareable(new FJsonValueObject(Item)));
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::LandscapeToJson(Landscape);
	Payload->SetArrayField(TEXT("layers"), Layers);
	Payload->SetNumberField(TEXT("layers_total"), Info->Layers.Num());
	Payload->SetNumberField(TEXT("offset"), LayerStart);
	Payload->SetNumberField(TEXT("limit"), LayerLimit);
	Payload->SetNumberField(TEXT("count"), Layers.Num());
	Payload->SetBoolField(TEXT("truncated"), LayerEnd < Info->Layers.Num());
	Payload->SetArrayField(TEXT("grass"), GrassJson);
	Payload->SetNumberField(TEXT("grass_total"), GrassJson.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLandscapeGrass(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString LayerInfoPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("layer_info"));
	FString AssetError;
	const FAssetData LayerAsset = FUnrealMCPUtils::FindAssetData(LayerInfoPath, AssetError);
	ULandscapeLayerInfoObject* LayerInfo = Cast<ULandscapeLayerInfoObject>(LayerAsset.GetAsset());
	if (!LayerInfo)
	{
		return FUnrealMCPResult::Error(LayerAsset.IsValid() ? TEXT("WrongAssetType") : TEXT("AssetNotFound"), LayerAsset.IsValid() ? TEXT("The asset is not a landscape layer info") : (AssetError.IsEmpty() ? TEXT("Layer info was not found") : AssetError));
	}
	if (!FindFProperty<FArrayProperty>(LayerInfo->GetClass(), TEXT("GrassTypes")))
	{
		return FUnrealMCPResult::Error(TEXT("GrassTypesUnavailable"), TEXT("This engine stores landscape grass on the landscape material, not the layer info"));
	}
	const TArray<TSharedPtr<FJsonValue>>* GrassValues = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("grass"), GrassValues) || !GrassValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("grass must be an array of asset paths"));
	}
	TArray<TSharedPtr<FJsonValue>> GrassProperties;
	for (const TSharedPtr<FJsonValue>& Value : *GrassValues)
	{
		FString Path;
		if (!Value.IsValid() || !Value->TryGetString(Path))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("grass entries must be asset paths"));
		}
		const FAssetData GrassAsset = FUnrealMCPUtils::FindAssetData(Path, AssetError);
		if (!Cast<ULandscapeGrassType>(GrassAsset.GetAsset()))
		{
			return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a landscape grass type"), *Path));
		}
		GrassProperties.Add(MakeShareable(new FJsonValueString(Cast<ULandscapeGrassType>(GrassAsset.GetAsset())->GetPathName())));
	}
	TSharedPtr<FJsonObject> Values = MakeShared<FJsonObject>();
	Values->SetArrayField(TEXT("GrassTypes"), GrassProperties);
	FString CheckoutError;
	if (!FUnrealMCPUtils::CheckoutPackage(LayerInfo->GetOutermost(), CheckoutError))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetLandscapeGrass", "Set Landscape Grass"));
	FUnrealMCPDirtyGuard Guard(World);
	if (!_LevelHandler::ApplyProperties(LayerInfo, Values, AssetError))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(_LevelHandler::PropertyCode(AssetError, TEXT("SetPropertyFailed")), AssetError);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("layer_info"), LayerInfo->GetPathName());
	Payload->SetNumberField(TEXT("count"), GrassProperties.Num());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListHLOD(const TSharedPtr<FJsonObject>& Params) const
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
	static const TArray<FString> AllowedFields = {
		TEXT("name"),
		TEXT("level"),
		TEXT("lod_level"),
		TEXT("sub_actor_count"),
		TEXT("mesh"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	TArray<TSharedPtr<FJsonValue>> Items;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (FilterLevel && Level != FilterLevel))
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			const ALODActor* LODActor = Cast<ALODActor>(Actor);
			if (!LODActor)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Item = _LevelHandler::ActorToJson(LODActor);
			Item->SetNumberField(TEXT("lod_level"), LODActor->LODLevel);
			Item->SetNumberField(TEXT("sub_actor_count"), LODActor->SubActors.Num());
			const UStaticMesh* Mesh = LODActor->GetStaticMeshComponent() ? LODActor->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
			Item->SetStringField(TEXT("mesh"), Mesh ? Mesh->GetPathName() : FString());
			Items.Add(MakeShareable(new FJsonValueObject(Item)));
		}
	}
	auto SortKey = [](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
		return Row.IsValid()
			? Row->GetStringField(TEXT("level")) + TEXT("|") + Row->GetStringField(TEXT("name"))
			: FString();
	};
	Items.Sort([&SortKey](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		return SortKey(A) < SortKey(B);
	});
	if (!Fields.bAll)
	{
		for (TSharedPtr<FJsonValue>& Value : Items)
		{
			if (const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr)
			{
				Value = MakeShared<FJsonValueObject>(FUnrealMCPUtils::ProjectObject(Row, Fields));
			}
		}
	}
	int32 PageOffset = 0;
	int32 PageLimit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 0, 2000, TEXT("offset"), TEXT("limit"), PageOffset, PageLimit);
	if (!Page.bOk)
	{
		return Page;
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("clusters"), Items);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("clusters"), PageOffset, PageLimit);
	Payload->SetNumberField(TEXT("clusters_total"), Payload->GetNumberField(TEXT("total")));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleBuildHLOD(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const int32 LODLevel = FUnrealMCPUtils::GetIntParam(Params, TEXT("lod_level"), 0);
	if (LODLevel < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("lod_level must be zero or positive"));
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
	ULevel* ClusterLevel = nullptr;
	for (AActor* Actor : Actors)
	{
		if (!_LevelHandler::RejectImmovableActor(Actor, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (!ClusterLevel)
		{
			ClusterLevel = Actor->GetLevel();
		}
		else if (Actor->GetLevel() != ClusterLevel)
		{
			return FUnrealMCPResult::Error(TEXT("ActorsNotInSameLevel"), TEXT("Actors must be in the same level"));
		}
	}
	AWorldSettings* WorldSettings = World->GetWorldSettings();
	if (!WorldSettings || !WorldSettings->bEnableHierarchicalLODSystem)
	{
		// CreateNewClusterFromActors asserts on this flag and takes the editor down.
		return FUnrealMCPResult::Error(
			TEXT("HLODDisabled"),
			TEXT("Hierarchical LOD is disabled in World Settings; enable it before building an HLOD cluster"));
	}
	IHierarchicalLODUtilitiesModule& Module = FModuleManager::LoadModuleChecked<IHierarchicalLODUtilitiesModule>(TEXT("HierarchicalLODUtilities"));
	IHierarchicalLODUtilities* Utilities = Module.GetUtilities();
	if (!Utilities)
	{
		return FUnrealMCPResult::Error(TEXT("HLODUnavailable"), TEXT("Hierarchical LOD utilities are not available"));
	}
	ALODActor* LODActor = Utilities->CreateNewClusterFromActors(World, WorldSettings, Actors, LODLevel);
	if (!LODActor)
	{
		return FUnrealMCPResult::Error(TEXT("HLODBuildFailed"), TEXT("Failed to create the HLOD cluster"));
	}
	UHLODProxy* Proxy = Utilities->CreateOrRetrieveLevelHLODProxy(ClusterLevel, static_cast<uint32>(LODLevel));
	FHierarchicalSimplification Setup;
	if (WorldSettings && WorldSettings->GetHierarchicalLODSetup().IsValidIndex(LODLevel))
	{
		Setup = WorldSettings->GetHierarchicalLODSetup()[LODLevel];
	}
	if (Proxy && !Utilities->BuildStaticMeshForLODActor(LODActor, Proxy, Setup, nullptr))
	{
		return FUnrealMCPResult::Error(TEXT("HLODBuildFailed"), TEXT("The HLOD cluster was created but its mesh was not built"));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(LODActor);
	Payload->SetNumberField(TEXT("lod_level"), LODActor->LODLevel);
	Payload->SetNumberField(TEXT("sub_actor_count"), LODActor->SubActors.Num());
	const UStaticMesh* Mesh = LODActor->GetStaticMeshComponent() ? LODActor->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
	Payload->SetStringField(TEXT("mesh"), Mesh ? Mesh->GetPathName() : FString());
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleRemoveHLOD(const TSharedPtr<FJsonObject>& Params) const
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
	ALODActor* LODActor = Cast<ALODActor>(Actor);
	if (Actor && !LODActor)
	{
		return FUnrealMCPResult::Error(TEXT("HLODNotFound"), FString::Printf(TEXT("'%s' is not an HLOD cluster"), *Actor->GetName()));
	}
	if (!LODActor)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(LODActor))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The HLOD level is locked"));
	}
	IHierarchicalLODUtilitiesModule& Module = FModuleManager::LoadModuleChecked<IHierarchicalLODUtilitiesModule>(TEXT("HierarchicalLODUtilities"));
	IHierarchicalLODUtilities* Utilities = Module.GetUtilities();
	if (!Utilities)
	{
		return FUnrealMCPResult::Error(TEXT("HLODUnavailable"), TEXT("Hierarchical LOD utilities are not available"));
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(LODActor);
	Utilities->DestroyLODActor(LODActor);
	_LevelHandler::RedrawEditorViewports();
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSpawnVolume(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"));
	UClass* VolumeClass = nullptr;
	if (Kind.Equals(TEXT("trigger"), ESearchCase::IgnoreCase))
	{
		VolumeClass = ATriggerVolume::StaticClass();
	}
	else if (Kind.Equals(TEXT("blocking"), ESearchCase::IgnoreCase))
	{
		VolumeClass = ABlockingVolume::StaticClass();
	}
	else if (Kind.Equals(TEXT("post_process"), ESearchCase::IgnoreCase))
	{
		VolumeClass = APostProcessVolume::StaticClass();
	}
	else if (Kind.Equals(TEXT("lightmass"), ESearchCase::IgnoreCase))
	{
		VolumeClass = ALightmassImportanceVolume::StaticClass();
	}
	else if (Kind.Equals(TEXT("camera"), ESearchCase::IgnoreCase))
	{
		VolumeClass = ACameraBlockingVolume::StaticClass();
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("kind must be trigger, blocking, post_process, lightmass, or camera"));
	}
	FVector Extent = FVector::ZeroVector;
	FString Error;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("extent"), Extent, Error) || Extent.X <= 0.0f || Extent.Y <= 0.0f || Extent.Z <= 0.0f)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("extent components must be positive") : Error);
	}
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	bool bLocation = false;
	bool bRotation = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	bool bLevelSpecified = false;
	ULevel* Level = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, Error);
	if (bLevelSpecified && !Level)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), Error);
	}
	if (!Level)
	{
		Level = World->GetCurrentLevel() ? World->GetCurrentLevel() : World->PersistentLevel;
	}
	if (Level && FLevelUtils::IsLevelLocked(Level))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The level is locked"));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.OverrideLevel = Level;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Transform(bRotation ? Rotation : FRotator::ZeroRotator, bLocation ? Location : FVector::ZeroVector);
	ABrush* Volume = Cast<ABrush>(World->SpawnActor(VolumeClass, &Transform, SpawnParams));
	if (!Volume)
	{
		return FUnrealMCPResult::Error(TEXT("SpawnFailed"), TEXT("Failed to spawn the volume"));
	}
	UCubeBuilder* Builder = NewObject<UCubeBuilder>(Volume);
	Builder->X = Extent.X;
	Builder->Y = Extent.Y;
	Builder->Z = Extent.Z;
	Volume->BrushBuilder = Builder;
	Builder->Build(World, Volume);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Volume);
	Payload->SetStringField(TEXT("kind"), Kind.ToLower());
	Payload->SetObjectField(TEXT("extent"), FUnrealMCPUtils::VectorToJson(Extent));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListLandscapeSplines(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Landscape);
	TArray<TSharedPtr<FJsonValue>> PointsJson;
	const TArray<ULandscapeSplineControlPoint*>* Points = Landscape->SplineComponent ? &_LevelHandler::LandscapeControlPoints(Landscape->SplineComponent) : nullptr;
	int32 PointOffset = 0;
	int32 PointLimit = 0;
	const FUnrealMCPResult PointPage = _LevelHandler::ReadPage(
		Params, 0, 2000, TEXT("offset"), TEXT("limit"), PointOffset, PointLimit);
	if (!PointPage.bOk)
	{
		return PointPage;
	}
	static const TArray<FString> PointFields = {
		TEXT("index"),
		TEXT("location"),
		TEXT("width"),
		TEXT("layer"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), PointFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 PointTotal = Points ? Points->Num() : 0;
	const int32 PointStart = FMath::Min(PointOffset, PointTotal);
	const int32 PointEnd = FMath::Min(PointTotal, PointStart + PointLimit);
	if (Points)
	{
		for (int32 Index = PointStart; Index < PointEnd; ++Index)
		{
			TSharedPtr<FJsonObject> Point = _LevelHandler::LandscapeSplinePointToJson(Landscape, (*Points)[Index], Index);
			TSharedPtr<FJsonObject> Projected = MakeShared<FJsonObject>();
			for (const TCHAR* Key : { TEXT("index"), TEXT("location"), TEXT("width"), TEXT("layer") })
			{
				if (Fields.Matches(Key))
				{
					TSharedPtr<FJsonValue> Value = Point->TryGetField(Key);
					if (Value.IsValid())
					{
						Projected->SetField(Key, Value);
					}
				}
			}
			PointsJson.Add(MakeShared<FJsonValueObject>(Projected));
		}
	}
	Payload->SetNumberField(TEXT("points_total"), PointTotal);
	Payload->SetNumberField(TEXT("offset"), PointStart);
	Payload->SetNumberField(TEXT("limit"), PointLimit);
	Payload->SetNumberField(TEXT("count"), PointsJson.Num());
	Payload->SetBoolField(TEXT("truncated"), PointEnd < PointTotal);
	Payload->SetArrayField(TEXT("points"), PointsJson);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleAddLandscapeSplinePoint(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(Landscape))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The landscape level is locked"));
	}
	FVector WorldLocation = FVector::ZeroVector;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("location"), WorldLocation, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bWidth = false;
	double WidthValue = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("width"), bWidth, WidthValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bWidth && WidthValue <= 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("width must be positive"));
	}
	const bool bLayer = Params.IsValid() && Params->HasField(TEXT("layer"));
	const FString Layer = bLayer ? FUnrealMCPUtils::GetStringParam(Params, TEXT("layer")) : FString();
	if (Landscape->SplineComponent && _LevelHandler::LandscapeControlPoints(Landscape->SplineComponent).Num() >= _LevelHandler::GMaxSplinePoints)
	{
		return FUnrealMCPResult::Error(TEXT("TooManyPoints"), FString::Printf(TEXT("Landscape spline points are limited to %d"), _LevelHandler::GMaxSplinePoints));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "AddLandscapeSplinePoint", "Add Landscape Spline Point"));
	FUnrealMCPDirtyGuard Guard(World);
	ULandscapeSplinesComponent* Splines = _LevelHandler::EnsureLandscapeSplines(Landscape);
	if (!Splines)
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("SplineNotFound"), TEXT("The landscape has no spline component"));
	}
	TArray<ULandscapeSplineControlPoint*>& Points = _LevelHandler::LandscapeControlPoints(Splines);
	ULandscapeSplineControlPoint* Previous = Points.Num() > 0 ? Points.Last() : nullptr;
	Splines->Modify();
	ULandscapeSplineControlPoint* NewPoint = NewObject<ULandscapeSplineControlPoint>(Splines, NAME_None, RF_Transactional);
	NewPoint->Location = _LevelHandler::LandscapeSplineTransform(Landscape, Splines).TransformPosition(WorldLocation);
	if (Previous)
	{
		NewPoint->Width = Previous->Width;
		NewPoint->LayerWidthRatio = Previous->LayerWidthRatio;
		NewPoint->SideFalloff = Previous->SideFalloff;
		NewPoint->LeftSideFalloffFactor = Previous->LeftSideFalloffFactor;
		NewPoint->RightSideFalloffFactor = Previous->RightSideFalloffFactor;
		NewPoint->LeftSideLayerFalloffFactor = Previous->LeftSideLayerFalloffFactor;
		NewPoint->RightSideLayerFalloffFactor = Previous->RightSideLayerFalloffFactor;
		NewPoint->EndFalloff = Previous->EndFalloff;
		NewPoint->LayerName = Previous->LayerName;
		const FVector Direction = NewPoint->Location - Previous->Location;
		if (!Direction.IsNearlyZero())
		{
			NewPoint->Rotation = Direction.Rotation();
		}
	}
	if (bWidth)
	{
		NewPoint->Width = static_cast<float>(WidthValue);
	}
	if (bLayer)
	{
		NewPoint->LayerName = Layer.IsEmpty() ? NAME_None : FName(*Layer);
	}
	Points.Add(NewPoint);
	if (Previous)
	{
		Previous->Modify();
		_LevelHandler::ConnectLandscapeSplinePoints(Splines, Previous, NewPoint, NewPoint->LayerName);
	}
	else
	{
		NewPoint->UpdateSplinePoints();
	}
	_LevelHandler::RefreshLandscapeSplines(Splines);
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Landscape);
	Payload->SetNumberField(TEXT("count"), Points.Num());
	Payload->SetObjectField(TEXT("point"), _LevelHandler::LandscapeSplinePointToJson(Landscape, NewPoint, Points.Num() - 1));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetLandscapeSplinePoint(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	ALandscapeProxy* Landscape = _LevelHandler::FindLandscape(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!Landscape)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(Landscape))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The landscape level is locked"));
	}
	double IndexValue = 0.0;
	if (!Params.IsValid() || !Params->TryGetNumberField(TEXT("index"), IndexValue) || FMath::Frac(IndexValue) != 0.0 || IndexValue < 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index must be a non-negative integer"));
	}
	bool bWidth = false;
	double WidthValue = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("width"), bWidth, WidthValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bWidth && WidthValue <= 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("width must be positive"));
	}
	const bool bLayer = Params.IsValid() && Params->HasField(TEXT("layer"));
	if (!bWidth && !bLayer)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("width or layer is required"));
	}
	ULandscapeSplinesComponent* Splines = Landscape->SplineComponent;
	const int32 Index = static_cast<int32>(IndexValue);
	TArray<ULandscapeSplineControlPoint*>* Points = Splines ? &_LevelHandler::LandscapeControlPoints(Splines) : nullptr;
	if (!Points || !Points->IsValidIndex(Index) || !(*Points)[Index])
	{
		const int32 PointCount = Points ? Points->Num() : 0;
		TArray<FString> Candidates;
		for (int32 Candidate = 0; Candidate < PointCount && Candidates.Num() < 5; ++Candidate)
		{
			Candidates.Add(FString::FromInt(Candidate));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("point"), FString::FromInt(Index), Candidates);
		Details->SetNumberField(TEXT("requested_index"), Index);
		Details->SetNumberField(TEXT("point_count"), PointCount);
		return FUnrealMCPResult::Error(
			TEXT("PointNotFound"),
			FString::Printf(TEXT("Landscape spline point %d was not found (%d points)"), Index, PointCount),
			Details);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetLandscapeSplinePoint", "Set Landscape Spline Point"));
	ULandscapeSplineControlPoint* Point = (*Points)[Index];
	Point->Modify();
	if (bWidth)
	{
		Point->Width = static_cast<float>(WidthValue);
	}
	if (bLayer)
	{
		const FString Layer = FUnrealMCPUtils::GetStringParam(Params, TEXT("layer"));
		Point->LayerName = Layer.IsEmpty() ? NAME_None : FName(*Layer);
		for (const FLandscapeSplineConnection& Connection : Point->ConnectedSegments)
		{
			if (Connection.Segment)
			{
				Connection.Segment->Modify();
				Connection.Segment->LayerName = Point->LayerName;
			}
		}
	}
	_LevelHandler::RefreshLandscapeSplines(Splines);
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::LandscapeSplinePointToJson(Landscape, Point, Index));
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleListStreamingVolumes(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	static const TArray<FString> AllowedFields = {
		TEXT("name"),
		TEXT("level"),
		TEXT("streaming_levels"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	TArray<TSharedPtr<FJsonValue>> Volumes;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level)
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (const ALevelStreamingVolume* Volume = Cast<ALevelStreamingVolume>(Actor))
			{
				Volumes.Add(MakeShared<FJsonValueObject>(_LevelHandler::StreamingVolumeToJson(Volume)));
			}
		}
	}
	auto SortKey = [](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
		return Row.IsValid()
			? Row->GetStringField(TEXT("level")) + TEXT("|") + Row->GetStringField(TEXT("name"))
			: FString();
	};
	Volumes.Sort([&SortKey](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		return SortKey(A) < SortKey(B);
	});
	if (!Fields.bAll)
	{
		for (TSharedPtr<FJsonValue>& Value : Volumes)
		{
			if (const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr)
			{
				Value = MakeShared<FJsonValueObject>(FUnrealMCPUtils::ProjectObject(Row, Fields));
			}
		}
	}
	int32 PageOffset = 0;
	int32 PageLimit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 0, 2000, TEXT("offset"), TEXT("limit"), PageOffset, PageLimit);
	if (!Page.bOk)
	{
		return Page;
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("volumes"), Volumes);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("volumes"), PageOffset, PageLimit);
	Payload->SetNumberField(TEXT("volumes_total"), Payload->GetNumberField(TEXT("total")));
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetStreamingVolumes(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel = _LevelHandler::FindStreaming(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	ULevel* LoadedLevel = StreamingLevel->GetLoadedLevel();
	if (!LoadedLevel)
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotLoaded"), TEXT("The streaming level is not loaded"));
	}
	if (FLevelUtils::IsLevelLocked(LoadedLevel))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The streaming level is locked"));
	}
	TArray<TSharedPtr<FJsonObject>> VolumeObjects;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("volumes"), _LevelHandler::GMaxBatchActors, true, VolumeObjects, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TArray<ALevelStreamingVolume*> Volumes;
	TSet<ALevelStreamingVolume*> Seen;
	for (const TSharedPtr<FJsonObject>& Object : VolumeObjects)
	{
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Object, TEXT("name")), FUnrealMCPUtils::GetStringParam(Object, TEXT("level")), Code, Error);
		ALevelStreamingVolume* Volume = Cast<ALevelStreamingVolume>(Actor);
		if (Actor && !Volume)
		{
			return FUnrealMCPResult::Error(TEXT("VolumeNotFound"), FString::Printf(TEXT("'%s' is not a level streaming volume"), *Actor->GetName()));
		}
		if (!Volume)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		if (Seen.Contains(Volume))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("volumes contains a duplicate volume"));
		}
		if (FLevelUtils::IsLevelLocked(Volume))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("The level containing '%s' is locked"), *Volume->GetName()));
		}
		Seen.Add(Volume);
		Volumes.Add(Volume);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetStreamingVolumes", "Set Streaming Volumes"));
	FUnrealMCPUtils::PrepareTransactional(StreamingLevel);
	StreamingLevel->Modify();
	TArray<ALevelStreamingVolume*> Previous = StreamingLevel->EditorStreamingVolumes;
	StreamingLevel->EditorStreamingVolumes = Volumes;
	TSet<ALevelStreamingVolume*> Touched;
	Touched.Append(Previous);
	Touched.Append(Volumes);
	for (ALevelStreamingVolume* Volume : Touched)
	{
		if (!Volume)
		{
			continue;
		}
		Volume->Modify();
		_LevelHandler::UpdateStreamingLevelNames(Volume);
	}
	_LevelHandler::RedrawEditorViewports();

	TArray<TSharedPtr<FJsonValue>> VolumeJson;
	for (ALevelStreamingVolume* Volume : Volumes)
	{
		VolumeJson.Add(MakeShared<FJsonValueObject>(_LevelHandler::StreamingVolumeToJson(Volume)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("level"), StreamingLevel->GetWorldAssetPackageName());
	Payload->SetArrayField(TEXT("volumes"), VolumeJson);
	Payload->SetNumberField(TEXT("count"), VolumeJson.Num());
	return FUnrealMCPResult::Ok(Payload);
}

#include "Handlers/Levels/UnrealMCPLevelHandlerWorld.inl"
