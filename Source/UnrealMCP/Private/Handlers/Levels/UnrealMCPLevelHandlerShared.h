// Shared declarations for _LevelHandler. Definitions live in UnrealMCPLevelHandler.cpp.
#pragma once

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
#include "Engine/LevelScriptBlueprint.h"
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

namespace _LevelHandler
{
extern const int32 GDefaultActorLimit;

extern const int32 GMaxActorLimit;

extern const int32 GMaxBatchActors;

extern const int32 GMaxDuplicateCount;

extern const int32 GMaxSelectActors;

extern const int32 GMaxSplinePoints;

extern const float GMinViewFov;

extern const float GMaxViewFov;

	TSharedPtr<FJsonObject> StreamingToJson(const UWorld* World, const ULevelStreaming* StreamingLevel);

	TSharedPtr<FJsonObject> TileToJson(const UWorld* World, const FWorldCompositionTile& Tile);

	void DeselectLevelActors(ULevel* Level);

	bool IsPersistentPackage(const UWorld* World, const FString& PackageName);

	int32 CountActors(const ULevel* Level);

	TSharedPtr<FJsonObject> LevelToJson(const UWorld* World, const ULevel* Level);

	TSharedPtr<FJsonObject> BuildCurrentPayload(
		const UWorld* World, const TSharedPtr<FJsonObject>& Params = nullptr);

	FUnrealMCPResult ReadPage(
		const TSharedPtr<FJsonObject>& Params,
		int32 DefaultLimit,
		int32 MaxLimit,
		const TCHAR* OffsetKey,
		const TCHAR* LimitKey,
		int32& OutOffset,
		int32& OutLimit);

	TSharedPtr<FJsonObject> ActorToJson(const AActor* Actor, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	const TArray<FString>& ActorFieldNames();

	FUnrealMCPResult RequireWorld(UWorld*& OutWorld, bool bWrite);
	FUnrealMCPResult ResolveActorWriteWorld(
		const TSharedPtr<FJsonObject>& Params,
		UWorld*& OutWorld,
		bool& bOutPie,
		int32& OutInstance);

	UObject* ResolveTarget(UWorld* World, const TSharedPtr<FJsonObject>& Params, AActor*& OutActor, FString& OutCode, FString& OutError);

	void RedrawEditorViewports();

	const TCHAR* AppMsgTypeToString(EAppMsgType::Type Type);

	const TCHAR* AppReturnTypeToString(EAppReturnType::Type Type);

	EAppReturnType::Type DefaultDialogResult(EAppMsgType::Type Type);

	bool ComputeActorCropRect(FLevelEditorViewportClient* Client, const TArray<AActor*>& Actors, float Padding, FIntRect& OutRect);

	void ApplyOrthoZoom(FLevelEditorViewportClient* Client, const TArray<AActor*>& Actors, float Padding);

	const TCHAR* PropertyCode(const FString& Error, const TCHAR* Fallback);

	bool ApplyProperties(UObject* Target, const TSharedPtr<FJsonObject>& Values, FString& OutError);

	bool RememberCurrentMapFile(const UWorld* World, FString& OutFilename);

	bool RestoreMapFile(const FString& Filename);

	bool SaveLoadedLevel(
		ULevel* Level,
		FString& OutCode,
		FString& OutError,
		bool bCheckoutRelated = true,
		TArray<FString>* OutCheckedOut = nullptr,
		TArray<FString>* OutRelated = nullptr);

	FUnrealMCPResult SaveDirtyWorld(UWorld* World, bool bSaveDirty);

	TSharedPtr<FJsonObject> StreamingToJson(const UWorld* World, const ULevelStreaming* StreamingLevel);

	TArray<AActor*> SelectedActors();

	void ClearComponentSelection();

	TArray<TSharedPtr<FJsonValue>> ActorsToJson(const TArray<AActor*>& Actors);

	bool ReadObjectArray(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		int32 MaxCount,
		bool bAllowEmpty,
		TArray<TSharedPtr<FJsonObject>>& OutObjects,
		FString& OutCode,
		FString& OutError);

	TSharedPtr<FJsonValue> BatchItemJson(
		int32 Index,
		const TSharedPtr<FJsonObject>& Object,
		bool bOk,
		const FString& Code,
		const FString& Message);

	FUnrealMCPResult BatchItemError(
		int32 Index,
		const TArray<TSharedPtr<FJsonObject>>& Objects,
		const TArray<TSharedPtr<FJsonValue>>& Items,
		const FString& Code,
		const FString& Message,
		int32 SucceededOverride = -1,
		bool bRolledBack = false);

	bool ResolveActors(
		UWorld* World,
		const TArray<TSharedPtr<FJsonObject>>& Objects,
		TArray<AActor*>& OutActors,
		FString& OutCode,
		FString& OutError);

	bool IsLodTilePackage(const FString& PackageName);

	ULevel* FindLoadedLevelByPackage(const UWorld* World, const FString& PackageName);

	bool TileShouldBeVisible(const UWorld* World, const FWorldCompositionTile& Tile);

	FString TileParentPackage(const FWorldCompositionTile& Tile);

	TSharedPtr<FJsonObject> TileToJson(const UWorld* World, const FWorldCompositionTile& Tile);

	const FWorldCompositionTile* FindCompositionTile(UWorld* World, const FString& LevelPath, FString& OutCode, FString& OutError);

	ULevelStreaming* FindTransientStreaming(UWorld* World, const FName& PackageName);

	void ResetEditorUndo(const TCHAR* Reason);

	void RefreshCompositionBrowser(UWorld* World);

	bool IsUnderWorldRoot(const UWorld* World, const FString& PackageName);

	bool UnloadLoadedCompositionLevel(UWorld* World, ULevel* LoadedLevel, const FString& PackageName, FString& OutError);

	FUnrealMCPResult LoadCompositionTile(UWorld* World, const FString& LevelPath);

	FUnrealMCPResult UnloadCompositionTile(UWorld* World, const FString& LevelPath);

	FUnrealMCPResult AddCompositionTile(UWorld* World, const TSharedPtr<FJsonObject>& Params);

	FUnrealMCPResult RemoveCompositionTile(UWorld* World, const FString& LevelPath);

	bool IsPersistentPackage(const UWorld* World, const FString& PackageName);

	bool HasStreamingPackage(const UWorld* World, const FString& PackageName);

	UClass* ResolveStreamingClass(const FString& Name, FString& OutError);

	ULevelStreaming* FindStreaming(UWorld* World, const FString& LevelPath, FString& OutCode, FString& OutError);

	bool IsEditorOnlyActor(const AActor* Actor);

	bool LoadStreamingPackage(UWorld* World, ULevelStreaming* StreamingLevel, FString& OutError);

	void DeselectLevelActors(ULevel* Level);

	TArray<AActor*> DuplicateRoots(const TArray<AActor*>& Selected, const AActor* Source);

	FLevelEditorViewportClient* GetViewportClient();

	TSharedPtr<FJsonObject> ViewportToJson(const FLevelEditorViewportClient* Client);

	bool ActorAttachesTo(const AActor* Child, const AActor* Parent);

	void SetLevelLock(ULevel* Level, bool bLocked);

	bool TileParentCycles(UWorld* World, const FName& TileName, const FString& ParentPackage);

	bool FolderMatches(const FString& ActorFolder, const FString& Query, bool bRecursive);

	bool RejectImmovableActor(const AActor* Actor, FString& OutCode, FString& OutError);

	float AxisValue(const FVector& Value, int32 Axis);

	void SetAxisValue(FVector& Value, int32 Axis, float Component);

	UNavigationSystemV1* GetNavigationSystem(UWorld* World);

	bool ReadRequiredVector(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FVector& OutValue, FString& OutError);

	ULayersSubsystem* GetLayers();

	int32 LayerActorCount(ULayersSubsystem* Layers, const ULayer* Layer);

	USplineComponent* FindSpline(const AActor* Actor, const FString& ComponentName, FString& OutError);

	UFoliageType* LoadFoliageType(const FString& Path, FString& OutCode, FString& OutError);

	AInstancedFoliageActor* GetFoliageActor(UWorld* World, const FString& LevelPath, bool bCreate, FString& OutCode, FString& OutError);

extern const int32 GMaxLandscapeEdge;

extern const int32 GMaxLandscapeSamples;

	TSharedPtr<FJsonObject> TraceToJson(const UWorld* World, const FVector& Start, const FHitResult& Hit);

	UPrimitiveComponent* FindPrimitive(AActor* Actor, const FString& ComponentName, FString& OutError);

	ALandscapeProxy* FindLandscape(UWorld* World, const FString& Name, const FString& Level, FString& OutCode, FString& OutError);

	bool ReadLandscapeRect(const TSharedPtr<FJsonObject>& Params, int32& OutX, int32& OutY, int32& OutWidth, int32& OutHeight, FString& OutError);

	TSharedPtr<FJsonObject> LandscapeToJson(const ALandscapeProxy* Landscape);

	TArray<ULandscapeSplineControlPoint*>& LandscapeControlPoints(ULandscapeSplinesComponent* Component);

	TArray<ULandscapeSplineSegment*>& LandscapeSegments(ULandscapeSplinesComponent* Component);

	FTransform LandscapeSplineTransform(const ALandscapeProxy* Landscape, const ULandscapeSplinesComponent* Splines);

	TSharedPtr<FJsonObject> LandscapeSplinePointToJson(const ALandscapeProxy* Landscape, const ULandscapeSplineControlPoint* Point, int32 Index);

	void ConnectLandscapeSplinePoints(ULandscapeSplinesComponent* Splines, ULandscapeSplineControlPoint* Start, ULandscapeSplineControlPoint* End, const FName& LayerName);

	ULandscapeSplinesComponent* EnsureLandscapeSplines(ALandscapeProxy* Landscape);

	void RefreshLandscapeSplines(ULandscapeSplinesComponent* Splines);

	void UpdateStreamingLevelNames(ALevelStreamingVolume* Volume);

	TSharedPtr<FJsonObject> StreamingVolumeToJson(const ALevelStreamingVolume* Volume);

	FString MobilityName(EComponentMobility::Type Mobility);

	bool ParseMobility(const FString& Name, EComponentMobility::Type& OutMobility);

	USceneComponent* FindSceneComponent(AActor* Actor, const FString& ComponentName, FString& OutCode, FString& OutError);

	bool ReadBookmarkIndex(const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutError);

	TSharedPtr<FJsonObject> BookmarkToJson(int32 Index, const UBookMark* Bookmark);

	void CollectAttachedActors(AActor* Actor, TArray<AActor*>& OutActors);

	TSharedPtr<FJsonObject> OriginToJson(const FIntVector& Origin);

	bool ReadOrigin(const TSharedPtr<FJsonObject>& Params, FIntVector& OutOrigin, FString& OutError);

	TSharedPtr<FJsonObject> Vector4ToJson(const FVector4& Value);

	bool ReadVector4Field(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool& bPresent, FVector4& OutValue, FString& OutError);

	TSharedPtr<FJsonObject> PostProcessToJson(const APostProcessVolume* Volume);

	TSharedPtr<FJsonObject> LevelBoundsToJson(const ALevelBounds* Bounds);

	bool ResolveLevelForBounds(UWorld* World, const TSharedPtr<FJsonObject>& Params, ULevel*& OutLevel, FString& OutError);

	UActorComponent* ResolveComponentFilter(
		const AActor* Actor, const FString& Filter, FString& OutCode, FString& OutError);

	FUnrealMCPResult LayerNotFound(ULayersSubsystem* Layers, const FString& Name);

	struct ModalMessage
	{
		FString Type;
		FString Title;
		FString Text;
		FString Result;
	};

	struct TransformEdit
	{
		AActor* Actor = nullptr;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FVector Scale = FVector::OneVector;
		bool bLocation = false;
		bool bRotation = false;
		bool bScale = false;
	};

	class FScopedModalSuppressor
	{
	public:
		FScopedModalSuppressor(TArray<ModalMessage>& InMessages, bool bInEnabled)
			: Messages(InMessages)
			, bEnabled(bInEnabled)
		{
			if (bEnabled)
			{
				Previous = FCoreDelegates::ModalErrorMessage;
				FCoreDelegates::ModalErrorMessage.BindRaw(this, &FScopedModalSuppressor::Handle);
			}
		}

		~FScopedModalSuppressor()
		{
			if (bEnabled)
			{
				FCoreDelegates::ModalErrorMessage = Previous;
			}
		}

		FScopedModalSuppressor(const FScopedModalSuppressor&) = delete;
		FScopedModalSuppressor& operator=(const FScopedModalSuppressor&) = delete;

	private:
		EAppReturnType::Type Handle(EAppMsgType::Type MessageType, const FText& Text, const FText& Title)
		{
			const EAppReturnType::Type Result = DefaultDialogResult(MessageType);
			ModalMessage Message;
			Message.Type = AppMsgTypeToString(MessageType);
			Message.Title = Title.ToString();
			Message.Text = Text.ToString();
			Message.Result = AppReturnTypeToString(Result);
			Messages.Add(Message);
			return Result;
		}

		TArray<ModalMessage>& Messages;
		bool bEnabled = false;
		FCoreDelegates::FOnModalMessageBox Previous;
	};

	TArray<TSharedPtr<FJsonValue>> ModalMessagesToJson(const TArray<ModalMessage>& Messages);

	bool ReadTransformEdit(const TSharedPtr<FJsonObject>& Object, AActor* Actor, TransformEdit& OutEdit, bool bRequireAny, FString& OutError);

	void ApplyTransformEdit(const TransformEdit& Edit);
}
