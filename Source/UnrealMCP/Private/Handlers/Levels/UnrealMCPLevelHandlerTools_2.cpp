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

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetPivot(const TSharedPtr<FJsonObject>& Params) const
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
	if (FLevelUtils::IsLevelLocked(Actor))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The actor's level is locked"));
	}
	FVector Offset = FVector::ZeroVector;
	if (!_LevelHandler::ReadRequiredVector(Params, TEXT("offset"), Offset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetPivot", "Set Pivot"));
	Actor->Modify();
	Actor->SetPivotOffset(Offset);
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = _LevelHandler::ActorToJson(Actor);
	Payload->SetObjectField(TEXT("pivot_offset"), FUnrealMCPUtils::VectorToJson(Actor->GetPivotOffset()));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleMergeMeshes(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FUnrealMCPAssetPath Parsed;
	FString Error;
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error) || !FPackageName::IsValidLongPackageName(Parsed.PackageName, false))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("path must be a package under /Game") : Error);
	}
	if (!Parsed.PackageName.StartsWith(TEXT("/Game/")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path must be a package under /Game"));
	}
	FString Code;
	TArray<TSharedPtr<FJsonObject>> ActorObjects;
	TArray<AActor*> Actors;
	if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, ActorObjects, Code, Error)
		|| !_LevelHandler::ResolveActors(World, ActorObjects, Actors, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Actors.Num() < 2)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors requires at least 2 actors"));
	}
	TArray<UPrimitiveComponent*> Components;
	for (AActor* Actor : Actors)
	{
		if (FLevelUtils::IsLevelLocked(Actor))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("The level containing '%s' is locked"), *Actor->GetName()));
		}
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		bool bFound = false;
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh && Mesh->GetStaticMesh())
			{
				Components.Add(Mesh);
				bFound = true;
			}
		}
		if (!bFound)
		{
			return FUnrealMCPResult::Error(TEXT("MeshNotFound"), FString::Printf(TEXT("'%s' has no static mesh"), *Actor->GetName()));
		}
	}
	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		UPackage* ExistingPackage = LoadPackage(nullptr, *Parsed.PackageName, LOAD_None);
		FString CheckoutError;
		if (!ExistingPackage || !FUnrealMCPUtils::CheckoutPackage(ExistingPackage, CheckoutError))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError.IsEmpty() ? TEXT("Failed to check out the merge package") : CheckoutError);
		}
	}

	IMeshMergeModule* MergeModule = FModuleManager::LoadModulePtr<IMeshMergeModule>(TEXT("MeshMergeUtilities"));
	if (!MergeModule)
	{
		return FUnrealMCPResult::Error(TEXT("MergeFailed"), TEXT("Mesh merge utilities are not available"));
	}
	TArray<UObject*> Assets;
	FVector MergedLocation = FVector::ZeroVector;
	const FMeshMergingSettings Settings;
	MergeModule->GetUtilities().MergeComponentsToStaticMesh(Components, World, Settings, nullptr, nullptr, Parsed.PackageName, Assets, MergedLocation, 1.0f, true);
	if (Assets.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("MergeFailed"), TEXT("Mesh merge did not create an asset"));
	}

	TArray<TSharedPtr<FJsonValue>> AssetPaths;
	FString MeshPath;
	TSet<UPackage*> Packages;
	for (UObject* Asset : Assets)
	{
		if (!Asset)
		{
			continue;
		}
		FUnrealMCPUtils::RegisterCreatedAsset(Asset);
		Packages.Add(Asset->GetOutermost());
		AssetPaths.Add(MakeShared<FJsonValueString>(Asset->GetPathName()));
		if (MeshPath.IsEmpty() && Asset->IsA(UStaticMesh::StaticClass()))
		{
			MeshPath = Asset->GetPathName();
		}
	}
	for (UPackage* Package : Packages)
	{
		if (Package && FPackageName::DoesPackageExist(Package->GetName()))
		{
			FString CheckoutError;
			if (!FUnrealMCPUtils::CheckoutPackage(Package, CheckoutError))
			{
				return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
			}
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Parsed.PackageName);
	Payload->SetStringField(TEXT("mesh"), MeshPath);
	Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(MergedLocation));
	Payload->SetArrayField(TEXT("assets"), AssetPaths);
	Payload->SetNumberField(TEXT("source_count"), Actors.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetWorldOrigin(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const AWorldSettings* Settings = World->GetWorldSettings();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("origin"), _LevelHandler::OriginToJson(World->OriginLocation));
	Payload->SetBoolField(TEXT("rebasing"), Settings && Settings->bEnableWorldOriginRebasing);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetWorldOrigin(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const AWorldSettings* Settings = World->GetWorldSettings();
	if (!Settings || !Settings->bEnableWorldOriginRebasing)
	{
		return FUnrealMCPResult::Error(TEXT("OriginRebasingDisabled"), TEXT("World origin rebasing is disabled"));
	}
	FIntVector Origin = FIntVector::ZeroValue;
	FString Error;
	if (!_LevelHandler::ReadOrigin(Params, Origin, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetWorldOrigin", "Set World Origin"));
	FUnrealMCPDirtyGuard Guard(World);
	if (!World->SetNewWorldOrigin(Origin))
	{
		Transaction.Cancel();
		Guard.Restore();
		return FUnrealMCPResult::Error(TEXT("OriginMoveFailed"), TEXT("The world origin could not be moved"));
	}
	_LevelHandler::RedrawEditorViewports();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("origin"), _LevelHandler::OriginToJson(World->OriginLocation));
	Payload->SetBoolField(TEXT("rebasing"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetPostProcess(const TSharedPtr<FJsonObject>& Params) const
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
	const APostProcessVolume* Volume = Cast<APostProcessVolume>(Actor);
	if (Actor && !Volume)
	{
		return FUnrealMCPResult::Error(TEXT("PostProcessNotFound"), FString::Printf(TEXT("'%s' is not a post process volume"), *Actor->GetName()));
	}
	if (!Volume)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_LevelHandler::PostProcessToJson(Volume));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetPostProcess(const TSharedPtr<FJsonObject>& Params) const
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
	APostProcessVolume* Volume = Cast<APostProcessVolume>(Actor);
	if (Actor && !Volume)
	{
		return FUnrealMCPResult::Error(TEXT("PostProcessNotFound"), FString::Printf(TEXT("'%s' is not a post process volume"), *Actor->GetName()));
	}
	if (!Volume)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (FLevelUtils::IsLevelLocked(Volume))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The post process volume level is locked"));
	}

	bool bEnabled = false;
	bool bEnabledPresent = false;
	bool bUnbound = false;
	bool bUnboundPresent = false;
	double BlendWeight = 0.0;
	bool bBlendWeight = false;
	double Priority = 0.0;
	bool bPriority = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("enabled"), bEnabledPresent, bEnabled, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("unbound"), bUnboundPresent, bUnbound, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("blend_weight"), bBlendWeight, BlendWeight, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("priority"), bPriority, Priority, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (bBlendWeight && (BlendWeight < 0.0 || BlendWeight > 1.0))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("blend_weight must be from 0 to 1"));
	}

	const TSharedPtr<FJsonObject> Exposure = FUnrealMCPUtils::GetObjectParam(Params, TEXT("exposure"));
	const TSharedPtr<FJsonObject> Color = FUnrealMCPUtils::GetObjectParam(Params, TEXT("color"));
	const TSharedPtr<FJsonObject> DepthOfField = FUnrealMCPUtils::GetObjectParam(Params, TEXT("dof"));
	double Bias = 0.0;
	double MinBrightness = 0.0;
	double MaxBrightness = 0.0;
	bool bBias = false;
	bool bMinBrightness = false;
	bool bMaxBrightness = false;
	FVector4 Saturation = FVector4(1.0, 1.0, 1.0, 1.0);
	FVector4 Contrast = FVector4(1.0, 1.0, 1.0, 1.0);
	FVector4 Gain = FVector4(1.0, 1.0, 1.0, 1.0);
	bool bSaturation = false;
	bool bContrast = false;
	bool bGain = false;
	double FocalDistance = 0.0;
	double FocalRegion = 0.0;
	double Scale = 0.0;
	double NearTransition = 0.0;
	double FarTransition = 0.0;
	double Fstop = 0.0;
	bool bFocalDistance = false;
	bool bFocalRegion = false;
	bool bScale = false;
	bool bNearTransition = false;
	bool bFarTransition = false;
	bool bFstop = false;
	if ((Exposure.IsValid() && (!FUnrealMCPUtils::TryReadPresentNumber(Exposure, TEXT("bias"), bBias, Bias, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(Exposure, TEXT("min_brightness"), bMinBrightness, MinBrightness, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(Exposure, TEXT("max_brightness"), bMaxBrightness, MaxBrightness, Error)))
		|| (Color.IsValid() && (!_LevelHandler::ReadVector4Field(Color, TEXT("saturation"), bSaturation, Saturation, Error)
			|| !_LevelHandler::ReadVector4Field(Color, TEXT("contrast"), bContrast, Contrast, Error)
			|| !_LevelHandler::ReadVector4Field(Color, TEXT("gain"), bGain, Gain, Error)))
		|| (DepthOfField.IsValid() && (!FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("focal_distance"), bFocalDistance, FocalDistance, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("focal_region"), bFocalRegion, FocalRegion, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("scale"), bScale, Scale, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("near_transition"), bNearTransition, NearTransition, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("far_transition"), bFarTransition, FarTransition, Error)
			|| !FUnrealMCPUtils::TryReadPresentNumber(DepthOfField, TEXT("fstop"), bFstop, Fstop, Error))))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bAny = bEnabledPresent || bUnboundPresent || bBlendWeight || bPriority
		|| bBias || bMinBrightness || bMaxBrightness
		|| bSaturation || bContrast || bGain
		|| bFocalDistance || bFocalRegion || bScale || bNearTransition || bFarTransition || bFstop;
	if (!bAny)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one post process field is required"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetPostProcess", "Set Post Process"));
	Volume->Modify();
	if (bEnabledPresent)
	{
		Volume->bEnabled = bEnabled;
	}
	if (bUnboundPresent)
	{
		Volume->bUnbound = bUnbound;
	}
	if (bBlendWeight)
	{
		Volume->BlendWeight = static_cast<float>(BlendWeight);
	}
	if (bPriority)
	{
		Volume->Priority = static_cast<float>(Priority);
	}
	FPostProcessSettings& Settings = Volume->Settings;
	if (bBias)
	{
		Settings.bOverride_AutoExposureBias = true;
		Settings.AutoExposureBias = static_cast<float>(Bias);
	}
	if (bMinBrightness)
	{
		Settings.bOverride_AutoExposureMinBrightness = true;
		Settings.AutoExposureMinBrightness = static_cast<float>(MinBrightness);
	}
	if (bMaxBrightness)
	{
		Settings.bOverride_AutoExposureMaxBrightness = true;
		Settings.AutoExposureMaxBrightness = static_cast<float>(MaxBrightness);
	}
	if (bSaturation)
	{
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = Saturation;
	}
	if (bContrast)
	{
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = Contrast;
	}
	if (bGain)
	{
		Settings.bOverride_ColorGain = true;
		Settings.ColorGain = Gain;
	}
	if (bFocalDistance)
	{
		Settings.bOverride_DepthOfFieldFocalDistance = true;
		Settings.DepthOfFieldFocalDistance = static_cast<float>(FocalDistance);
	}
	if (bFocalRegion)
	{
		Settings.bOverride_DepthOfFieldFocalRegion = true;
		Settings.DepthOfFieldFocalRegion = static_cast<float>(FocalRegion);
	}
	if (bScale)
	{
		Settings.bOverride_DepthOfFieldScale = true;
		Settings.DepthOfFieldScale = static_cast<float>(Scale);
	}
	if (bNearTransition)
	{
		Settings.bOverride_DepthOfFieldNearTransitionRegion = true;
		Settings.DepthOfFieldNearTransitionRegion = static_cast<float>(NearTransition);
	}
	if (bFarTransition)
	{
		Settings.bOverride_DepthOfFieldFarTransitionRegion = true;
		Settings.DepthOfFieldFarTransitionRegion = static_cast<float>(FarTransition);
	}
	if (bFstop)
	{
		Settings.bOverride_DepthOfFieldFstop = true;
		Settings.DepthOfFieldFstop = static_cast<float>(Fstop);
	}
	Volume->PostEditChange();
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::PostProcessToJson(Volume));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetLevelBounds(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (!Name.IsEmpty())
	{
		FString Code;
		FString Error;
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Name, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
		const ALevelBounds* Bounds = Cast<ALevelBounds>(Actor);
		if (Actor && !Bounds)
		{
			return FUnrealMCPResult::Error(TEXT("LevelBoundsNotFound"), FString::Printf(TEXT("'%s' is not a level bounds actor"), *Actor->GetName()));
		}
		if (!Bounds)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		return FUnrealMCPResult::Ok(_LevelHandler::LevelBoundsToJson(Bounds));
	}

	FString Error;
	ULevel* Level = nullptr;
	if (!_LevelHandler::ResolveLevelForBounds(World, Params, Level, Error))
	{
		return FUnrealMCPResult::Error(TEXT("LevelNotFound"), Error);
	}
	TArray<ALevelBounds*> BoundsActors;
	for (AActor* Actor : Level->Actors)
	{
		if (ALevelBounds* Bounds = Cast<ALevelBounds>(Actor))
		{
			BoundsActors.Add(Bounds);
		}
	}
	if (BoundsActors.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("LevelBoundsNotFound"), TEXT("The level has no level bounds actor"));
	}
	if (BoundsActors.Num() > 1)
	{
		return FUnrealMCPResult::Error(TEXT("LevelBoundsAmbiguous"), TEXT("The level has more than one level bounds actor"));
	}
	return FUnrealMCPResult::Ok(_LevelHandler::LevelBoundsToJson(BoundsActors[0]));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleUpdateLevelBounds(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	bool bAutoUpdate = false;
	bool bAutoUpdatePresent = false;
	FString Error;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("auto_update"), bAutoUpdatePresent, bAutoUpdate, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bCreate = FUnrealMCPUtils::GetBoolParam(Params, TEXT("create"), false);
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	ALevelBounds* Bounds = nullptr;
	ULevel* Level = nullptr;
	if (!Name.IsEmpty())
	{
		FString Code;
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Name, FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), Code, Error);
		Bounds = Cast<ALevelBounds>(Actor);
		if (Actor && !Bounds)
		{
			return FUnrealMCPResult::Error(TEXT("LevelBoundsNotFound"), FString::Printf(TEXT("'%s' is not a level bounds actor"), *Actor->GetName()));
		}
		if (!Bounds)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		Level = Bounds->GetLevel();
	}
	else
	{
		if (!_LevelHandler::ResolveLevelForBounds(World, Params, Level, Error))
		{
			return FUnrealMCPResult::Error(TEXT("LevelNotFound"), Error);
		}
		TArray<ALevelBounds*> BoundsActors;
		for (AActor* Actor : Level->Actors)
		{
			if (ALevelBounds* Existing = Cast<ALevelBounds>(Actor))
			{
				BoundsActors.Add(Existing);
			}
		}
		if (BoundsActors.Num() > 1)
		{
			return FUnrealMCPResult::Error(TEXT("LevelBoundsAmbiguous"), TEXT("The level has more than one level bounds actor"));
		}
		if (BoundsActors.Num() == 1)
		{
			Bounds = BoundsActors[0];
		}
		else if (!bCreate)
		{
			return FUnrealMCPResult::Error(TEXT("LevelBoundsNotFound"), TEXT("The level has no level bounds actor"));
		}
	}
	if (Level && FLevelUtils::IsLevelLocked(Level))
	{
		return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The level is locked"));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "UpdateLevelBounds", "Update Level Bounds"));
	FUnrealMCPDirtyGuard Guard(World);
	if (!Bounds)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.OverrideLevel = Level;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Bounds = World->SpawnActor<ALevelBounds>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (!Bounds)
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("SpawnFailed"), TEXT("Failed to spawn level bounds"));
		}
	}
	Bounds->Modify();
	if (bAutoUpdatePresent)
	{
		Bounds->bAutoUpdateBounds = bAutoUpdate;
	}
	Bounds->UpdateLevelBoundsImmediately();
	_LevelHandler::RedrawEditorViewports();
	return FUnrealMCPResult::Ok(_LevelHandler::LevelBoundsToJson(Bounds));
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCapture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	int32 MaxEdge = 2048;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client || !Client->Viewport)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}

	const bool bForceRedraw = FUnrealMCPUtils::GetBoolParam(Params, TEXT("force_redraw"), true);
	if (bForceRedraw)
	{
		Client->Invalidate();
		GEditor->RedrawLevelEditingViewports();
		FlushRenderingCommands();
	}

	FIntRect CropRect(0, 0, -1, -1);
	bool bCropped = false;
	if (Params.IsValid() && Params->HasField(TEXT("actors")))
	{
		TArray<TSharedPtr<FJsonObject>> Objects;
		FString Code;
		FString ActorError;
		if (!_LevelHandler::ReadObjectArray(Params, TEXT("actors"), _LevelHandler::GMaxBatchActors, false, Objects, Code, ActorError))
		{
			return FUnrealMCPResult::Error(Code, ActorError);
		}
		TArray<AActor*> Actors;
		if (!_LevelHandler::ResolveActors(World, Objects, Actors, Code, ActorError))
		{
			return FUnrealMCPResult::Error(Code, ActorError);
		}
		const float Padding = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("padding"), 16.0));
		bCropped = _LevelHandler::ComputeActorCropRect(Client, Actors, Padding, CropRect);
		if (!bCropped)
		{
			return FUnrealMCPResult::Error(TEXT("CropFailed"), TEXT("Unable to project the actors into the active viewport"));
		}
	}

	FUnrealMCPResult Result = FUnrealMCPUtils::CaptureViewport(Client->Viewport, MaxEdge, CropRect);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetBoolField(TEXT("force_redraw"), bForceRedraw);
		Result.Payload->SetBoolField(TEXT("cropped"), bCropped);
		if (bCropped)
		{
			TSharedPtr<FJsonObject> Crop = MakeShared<FJsonObject>();
			Crop->SetNumberField(TEXT("x"), CropRect.Min.X);
			Crop->SetNumberField(TEXT("y"), CropRect.Min.Y);
			Crop->SetNumberField(TEXT("width"), CropRect.Width());
			Crop->SetNumberField(TEXT("height"), CropRect.Height());
			Result.Payload->SetObjectField(TEXT("crop"), Crop);
		}
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetTransformReport(const TSharedPtr<FJsonObject>& Params) const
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

	const bool bIncludeComponents = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_components"), true);
	const bool bIncludeBones = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_bones"), false)
		|| (Params.IsValid() && Params->HasField(TEXT("bones")));
	const bool bIncludeAnim = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_anim"), false);
	const FString BoneFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("bones"));
	int32 MaxBones = 200;
	FUnrealMCPResult RangeError;
	if (!FUnrealMCPUtils::ReadIntRange(
		Params, TEXT("max_bones"), 200, 1, 5000, MaxBones, RangeError))
	{
		return RangeError;
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, MAX_int32, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}

	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::TransformReportToJson(
		Target, Actor, bIncludeComponents, bIncludeBones, bIncludeAnim, BoneFilter, MaxBones, Offset, Limit);
	Payload->SetStringField(TEXT("world"), TEXT("editor"));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCaptureActor(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	int32 MaxEdge = 2048;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	FLevelEditorViewportClient* Client = _LevelHandler::GetViewportClient();
	if (!Client || !Client->Viewport)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No level editor viewport is active"));
	}

	struct CameraRestore
	{
		FLevelEditorViewportClient* Client = nullptr;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float FOV = 0.0f;
		float OrthoZoom = 1.0f;
		ELevelViewportType ViewportType = LVT_Perspective;
		bool bRestored = false;

		bool Restore()
		{
			if (!Client || bRestored)
			{
				return bRestored;
			}
			Client->SetViewportType(ViewportType);
			Client->SetViewLocation(Location);
			Client->SetViewRotation(Rotation);
			Client->ViewFOV = FOV;
			Client->SetOrthoZoom(OrthoZoom);
			Client->Invalidate(false);
			_LevelHandler::RedrawEditorViewports();
			bRestored = true;
			return bRestored;
		}

		~CameraRestore()
		{
			Restore();
		}
	} CameraRestore;
	CameraRestore.Client = Client;
	CameraRestore.Location = Client->GetViewLocation();
	CameraRestore.Rotation = Client->GetViewRotation();
	CameraRestore.FOV = Client->ViewFOV;
	CameraRestore.OrthoZoom = Client->GetOrthoZoom();
	CameraRestore.ViewportType = Client->GetViewportType();

	FString Code;
	FString ActorError;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
		World,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
		Code,
		ActorError);
	if (!Actor)
	{
		return FUnrealMCPResult::Error(Code, ActorError);
	}

	FVector Origin = Actor->GetActorLocation();
	FVector Extent = FVector(100.0f);
	Actor->GetActorBounds(false, Origin, Extent);
	const float Distance = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("distance"), static_cast<double>(FMath::Max(10.0f, Extent.Size() * 2.2f))));
	const float Yaw = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("yaw"), 225.0));
	const float Pitch = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("pitch"), -25.0));
	const float Fov = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("fov"), 60.0));
	const FRotator ViewRotation(FMath::Clamp(Pitch, -89.0f, 89.0f), Yaw, 0.0f);
	const FVector ViewLocation = Origin - ViewRotation.Vector() * FMath::Max(10.0f, Distance);

	Client->SetViewLocation(ViewLocation);
	Client->SetViewRotation(ViewRotation);
	const bool bCaptureOrtho = Client->IsOrtho();
	if (bCaptureOrtho)
	{
		TArray<AActor*> FocusActors;
		FocusActors.Add(Actor);
		_LevelHandler::ApplyOrthoZoom(Client, FocusActors, 1.25f);
	}
	else
	{
		Client->ViewFOV = FMath::Clamp(Fov, 5.0f, 170.0f);
	}
	Client->Invalidate(false);
	_LevelHandler::RedrawEditorViewports();
	const float CaptureOrthoZoom = Client->GetOrthoZoom();

	FUnrealMCPResult Result = FUnrealMCPUtils::CaptureViewport(Client->Viewport, MaxEdge);
	const bool bCameraRestored = CameraRestore.Restore();
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("actor"), Actor->GetName());
		Result.Payload->SetObjectField(TEXT("camera_location"), FUnrealMCPUtils::VectorToJson(ViewLocation));
		Result.Payload->SetObjectField(TEXT("camera_rotation"), FUnrealMCPUtils::RotatorToJson(ViewRotation));
		Result.Payload->SetBoolField(TEXT("ortho"), bCaptureOrtho);
		Result.Payload->SetNumberField(TEXT("ortho_zoom"), CaptureOrthoZoom);
		Result.Payload->SetBoolField(TEXT("camera_restored"), bCameraRestored);
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCompareActor(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	FString Code;
	FString Error;
	AActor* EditorActor = FUnrealMCPUtils::FindActorByIdentity(
		World,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
		Code,
		Error);
	if (!EditorActor)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UWorld* PieWorld = GEditor ? GEditor->PlayWorld : nullptr;
	AActor* PieActor = nullptr;
	if (PieWorld)
	{
		const FString BaseName = UWorld::RemovePIEPrefix(EditorActor->GetName());
		AActor* NameMatch = nullptr;
		for (ULevel* Level : PieWorld->GetLevels())
		{
			if (!Level)
			{
				continue;
			}
			for (AActor* Candidate : Level->Actors)
			{
				if (!IsValid(Candidate))
				{
					continue;
				}
				const bool bNameMatch = UWorld::RemovePIEPrefix(Candidate->GetName()).Equals(BaseName, ESearchCase::IgnoreCase);
				const AActor* ParentActor = Candidate->GetAttachParentActor();
				const bool bParentMatch = ParentActor && UWorld::RemovePIEPrefix(ParentActor->GetName()).Equals(BaseName, ESearchCase::IgnoreCase);
				if (!bNameMatch && !bParentMatch)
				{
					continue;
				}
				const bool bHasMesh = Candidate->FindComponentByClass<USkeletalMeshComponent>() != nullptr;
				if (bParentMatch && bHasMesh && !PieActor)
				{
					PieActor = Candidate;
				}
				if (bNameMatch && bHasMesh && !PieActor)
				{
					PieActor = Candidate;
				}
				if (bNameMatch && !NameMatch)
				{
					NameMatch = Candidate;
				}
			}
		}
		if (!PieActor)
		{
			PieActor = NameMatch;
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("editor_actor"), EditorActor->GetName());
	Payload->SetObjectField(TEXT("editor"), FUnrealMCPUtils::TransformReportToJson(EditorActor, EditorActor, true, false, false, FString(), 0));
	if (PieActor)
	{
		Payload->SetStringField(TEXT("pie_actor"), PieActor->GetName());
		const AActor* PieParent = PieActor->GetAttachParentActor();
		Payload->SetStringField(TEXT("pie_parent"), PieParent ? PieParent->GetName() : FString());
		Payload->SetObjectField(TEXT("pie"), FUnrealMCPUtils::TransformReportToJson(PieActor, PieActor, true, false, false, FString(), 0));

		const FVector LocationDelta = PieActor->GetActorLocation() - EditorActor->GetActorLocation();
		const FRotator RotationDelta = (PieActor->GetActorRotation() - EditorActor->GetActorRotation()).GetNormalized();
		const FVector ScaleDelta = PieActor->GetActorScale3D() - EditorActor->GetActorScale3D();
		const bool bEqual = LocationDelta.IsNearlyZero(0.01f)
			&& RotationDelta.IsNearlyZero(0.01f)
			&& ScaleDelta.IsNearlyZero(0.001f);

		TSharedPtr<FJsonObject> Deltas = MakeShared<FJsonObject>();
		Deltas->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(LocationDelta));
		Deltas->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(RotationDelta));
		Deltas->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(ScaleDelta));

		USkeletalMeshComponent* EditorMesh = EditorActor->FindComponentByClass<USkeletalMeshComponent>();
		USkeletalMeshComponent* PieMesh = PieActor->FindComponentByClass<USkeletalMeshComponent>();
		if (EditorMesh && PieMesh)
		{
			const FRotator EditorMeshRotation = EditorMesh->GetComponentRotation();
			const FRotator PieMeshRotation = PieMesh->GetComponentRotation();
			TSharedPtr<FJsonObject> MeshJson = MakeShared<FJsonObject>();
			MeshJson->SetStringField(TEXT("editor_component"), EditorMesh->GetName());
			MeshJson->SetStringField(TEXT("pie_component"), PieMesh->GetName());
			MeshJson->SetObjectField(TEXT("editor_world_rotation"), FUnrealMCPUtils::RotatorToJson(EditorMeshRotation));
			MeshJson->SetObjectField(TEXT("pie_world_rotation"), FUnrealMCPUtils::RotatorToJson(PieMeshRotation));
			MeshJson->SetObjectField(TEXT("world_rotation_delta"), FUnrealMCPUtils::RotatorToJson((PieMeshRotation - EditorMeshRotation).GetNormalized()));
			MeshJson->SetObjectField(TEXT("editor_relative_rotation"), FUnrealMCPUtils::RotatorToJson(EditorMesh->GetRelativeRotation()));
			MeshJson->SetObjectField(TEXT("pie_relative_rotation"), FUnrealMCPUtils::RotatorToJson(PieMesh->GetRelativeRotation()));
			Payload->SetObjectField(TEXT("mesh"), MeshJson);
		}
		Payload->SetObjectField(TEXT("deltas"), Deltas);
		Payload->SetBoolField(TEXT("transform_equal"), bEqual);
	}
	else
	{
		Payload->SetField(TEXT("pie"), MakeShared<FJsonValueNull>());
		Payload->SetBoolField(TEXT("transform_equal"), false);
		if (!PieWorld)
		{
			Payload->SetStringField(TEXT("pie_error"), TEXT("No play world is active"));
		}
		else
		{
			Payload->SetStringField(TEXT("pie_error"), TEXT("No matching actor was found in the play world"));
		}
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSearchActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, false);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Query = FUnrealMCPUtils::GetStringParam(Params, TEXT("query")).TrimStartAndEnd();
	const FString Scope = FUnrealMCPUtils::GetStringParam(Params, TEXT("scope"), TEXT("all")).ToLower();
	if (Scope != TEXT("all") && Scope != TEXT("name") && Scope != TEXT("label")
		&& Scope != TEXT("tag") && Scope != TEXT("class"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("scope must be all, name, label, tag, or class"));
	}
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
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

	bool bHasSpatial = false;
	FVector Near = FVector::ZeroVector;
	double Radius = 0.0;
	bool bNearest = false;
	FString SpatialCode;
	FString SpatialError;
	TSharedPtr<FJsonObject> SpatialDetails;
	if (!FUnrealMCPUtils::ReadSpatialFilter(
			Params, bHasSpatial, Near, Radius, bNearest, SpatialCode, SpatialError, SpatialDetails))
	{
		return FUnrealMCPResult::Error(SpatialCode, SpatialError, SpatialDetails);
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
	const double Deadline = Started + MaxSeconds;

	auto MatchesQuery = [&Query, &Scope](const AActor* Actor)
	{
		if (Query.IsEmpty())
		{
			return true;
		}
		if (Scope == TEXT("all") || Scope == TEXT("name"))
		{
			if (FUnrealMCPUtils::MatchesNameFilter(Actor->GetName(), Query))
			{
				return true;
			}
		}
		if (Scope == TEXT("all") || Scope == TEXT("label"))
		{
			if (FUnrealMCPUtils::MatchesNameFilter(Actor->GetActorLabel(), Query))
			{
				return true;
			}
		}
		if (Scope == TEXT("all") || Scope == TEXT("class"))
		{
			if (FUnrealMCPUtils::MatchesNameFilter(Actor->GetClass()->GetName(), Query)
				|| FUnrealMCPUtils::MatchesNameFilter(Actor->GetClass()->GetPathName(), Query))
			{
				return true;
			}
		}
		if (Scope == TEXT("all") || Scope == TEXT("tag"))
		{
			for (const FName& ActorTag : Actor->Tags)
			{
				if (FUnrealMCPUtils::MatchesNameFilter(ActorTag.ToString(), Query))
				{
					return true;
				}
			}
		}
		return false;
	};

	TArray<AActor*> Matched;
	int32 Scanned = 0;
	FString Stopped;
	bool bFull = false;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (RequestedLevel && Level != RequestedLevel))
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			++Scanned;
			if ((Scanned & 0xFF) == 0 && FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			if (FilterClass && !Actor->IsA(FilterClass))
			{
				continue;
			}
			if (!TagFilter.IsEmpty() && !Actor->Tags.Contains(FName(*TagFilter)))
			{
				continue;
			}
			if (bHasSpatial && FVector::Dist(Actor->GetActorLocation(), Near) > Radius)
			{
				continue;
			}
			if (!MatchesQuery(Actor))
			{
				continue;
			}
			if (bFull)
			{
				Stopped = TEXT("actors");
				break;
			}
			Matched.Add(Actor);
			if (Matched.Num() >= MaxActors)
			{
				bFull = true;
			}
		}
		if (!Stopped.IsEmpty())
		{
			break;
		}
	}
	FUnrealMCPUtils::SortActorsByLevelAndName(Matched);
	if (bHasSpatial && bNearest)
	{
		Matched.Sort(
			[Near](const AActor& A, const AActor& B)
			{
				const double DistA = FVector::Dist(A.GetActorLocation(), Near);
				const double DistB = FVector::Dist(B.GetActorLocation(), Near);
				if (!FMath::IsNearlyEqual(DistA, DistB))
				{
					return DistA < DistB;
				}
				return A.GetName() < B.GetName();
			});
	}

	TArray<TSharedPtr<FJsonValue>> Actors;
	const int32 End = FMath::Min(Matched.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Row = _LevelHandler::ActorToJson(Matched[Index], &Fields);
		if (bHasSpatial)
		{
			Row->SetNumberField(
				TEXT("distance"), FVector::Dist(Matched[Index]->GetActorLocation(), Near));
		}
		Actors.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("query"), Query);
	Payload->SetStringField(TEXT("scope"), Scope);
	Payload->SetStringField(TEXT("class_filter"), ClassName);
	Payload->SetStringField(TEXT("tag_filter"), TagFilter);
	Payload->SetStringField(TEXT("level"), LevelPath);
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
	Payload->SetBoolField(TEXT("has_near"), bHasSpatial);
	Payload->SetBoolField(TEXT("nearest"), bHasSpatial && bNearest);
	if (bHasSpatial)
	{
		Payload->SetObjectField(TEXT("near"), FUnrealMCPUtils::VectorToJson(Near));
		Payload->SetNumberField(TEXT("radius"), Radius);
	}
	Payload->SetArrayField(TEXT("actors"), Actors);
	return FUnrealMCPResult::Ok(Payload);
}
