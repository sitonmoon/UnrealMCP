#include "Handlers/Levels/UnrealMCPLevelHandler.h"
#include "Handlers/Levels/UnrealMCPLevelHandlerShared.h"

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

namespace _LevelHandler
{
extern const int32 GDefaultActorLimit = 50;

extern const int32 GMaxActorLimit = 500;

extern const int32 GMaxBatchActors = 100;

extern const int32 GMaxDuplicateCount = 20;

extern const int32 GMaxSelectActors = 500;

extern const int32 GMaxSplinePoints = 200;

extern const float GMinViewFov = 5.0f;

extern const float GMaxViewFov = 170.0f;

	TSharedPtr<FJsonObject> StreamingToJson(const UWorld* World, const ULevelStreaming* StreamingLevel);

	TSharedPtr<FJsonObject> TileToJson(const UWorld* World, const FWorldCompositionTile& Tile);

	void DeselectLevelActors(ULevel* Level);

	bool IsPersistentPackage(const UWorld* World, const FString& PackageName);

	int32 CountActors(const ULevel* Level){
		int32 Count = 0;
		if (!Level)
		{
			return 0;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (IsValid(Actor))
			{
				++Count;
			}
		}
		return Count;
	}

	TSharedPtr<FJsonObject> LevelToJson(const UWorld* World, const ULevel* Level){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
		const FString PackageName = Package ? Package->GetName() : FString();
		Json->SetStringField(TEXT("package"), PackageName);
		Json->SetStringField(TEXT("name"), FPackageName::GetShortName(PackageName));
		Json->SetBoolField(TEXT("is_persistent"), World && Level && Level == World->PersistentLevel);
		Json->SetBoolField(TEXT("is_current"), World && Level && Level == World->GetCurrentLevel());
		Json->SetBoolField(TEXT("is_visible"), Level && Level->bIsVisible);
		Json->SetBoolField(TEXT("is_dirty"), Package && Package->IsDirty());
		Json->SetBoolField(TEXT("is_locked"), Level && FLevelUtils::IsLevelLocked(const_cast<ULevel*>(Level)));
		Json->SetNumberField(TEXT("actor_count"), CountActors(Level));
		const ULevelScriptBlueprint* LevelScript = Level
			? const_cast<ULevel*>(Level)->GetLevelScriptBlueprint(true)
			: nullptr;
		Json->SetBoolField(TEXT("has_level_script"), LevelScript != nullptr);
		if (LevelScript)
		{
			Json->SetStringField(TEXT("level_script"), LevelScript->GetPathName());
		}
		return Json;
	}

	FUnrealMCPResult ReadPage(
		const TSharedPtr<FJsonObject>& Params,
		int32 DefaultLimit,
		int32 MaxLimit,
		const TCHAR* OffsetKey,
		const TCHAR* LimitKey,
		int32& OutOffset,
		int32& OutLimit){
		const int32 Offset = FUnrealMCPUtils::GetIntParam(Params, OffsetKey, 0);
		const int32 Limit = FUnrealMCPUtils::GetIntParam(Params, LimitKey, DefaultLimit);
		auto MakeDetails = [](const TCHAR* Parameter, int32 Min, int32 Max, int32 Got)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), Parameter);
			Details->SetNumberField(TEXT("min"), Min);
			if (Max >= 0)
			{
				Details->SetNumberField(TEXT("max"), Max);
			}
			Details->SetNumberField(TEXT("got"), Got);
			return Details;
		};
		if (Offset < 0)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be >= 0"), OffsetKey),
				MakeDetails(OffsetKey, 0, -1, Offset));
		}
		if (Limit < 0 || Limit > MaxLimit)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("%s must be from 0 to %d"), LimitKey, MaxLimit),
				MakeDetails(LimitKey, 0, MaxLimit, Limit));
		}
		OutOffset = Offset;
		OutLimit = Limit == 0 ? MaxLimit : Limit;
		return FUnrealMCPResult::Ok();
	}

	TSharedPtr<FJsonObject> BuildCurrentPayload(
		const UWorld* World, const TSharedPtr<FJsonObject>& Params){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		const UPackage* MapPackage = (World && World->PersistentLevel) ? World->PersistentLevel->GetOutermost() : nullptr;
		const FString MapPackageName = MapPackage ? MapPackage->GetName() : FString();
		Payload->SetStringField(TEXT("map_package"), MapPackageName);
		Payload->SetStringField(TEXT("map_name"), FPackageName::GetShortName(MapPackageName));
		const ULevel* CurrentLevel = World ? World->GetCurrentLevel() : nullptr;
		const UPackage* CurrentPackage = CurrentLevel ? CurrentLevel->GetOutermost() : nullptr;
		Payload->SetStringField(TEXT("current_level"), CurrentPackage ? CurrentPackage->GetName() : FString());
		const bool bComposition = World && World->WorldComposition;
		Payload->SetBoolField(TEXT("world_composition"), bComposition);
		Payload->SetStringField(TEXT("world_root"), bComposition ? World->WorldComposition->GetWorldRoot() : FString());

		TArray<const ULevel*> LoadedLevels;
		if (World)
		{
			for (const ULevel* Level : World->GetLevels())
			{
				if (Level)
				{
					LoadedLevels.Add(Level);
				}
			}
			LoadedLevels.Sort([](const ULevel& A, const ULevel& B)
			{
				const FString AName = A.GetOutermost() ? A.GetOutermost()->GetName() : FString();
				const FString BName = B.GetOutermost() ? B.GetOutermost()->GetName() : FString();
				return AName < BName;
			});
		}
		int32 LevelsOffset = FMath::Max(
			0, FUnrealMCPUtils::GetIntParam(Params, TEXT("levels_offset"), 0));
		const int32 RequestedLevelsLimit = FUnrealMCPUtils::GetIntParam(
			Params, TEXT("levels_limit"), 50);
		const int32 LevelsLimit = RequestedLevelsLimit <= 0
			? 2000
			: FMath::Clamp(RequestedLevelsLimit, 1, 2000);
		const int32 LevelsTotal = LoadedLevels.Num();
		LevelsOffset = FMath::Min(LevelsOffset, LevelsTotal);
		const int32 LevelsEnd = FMath::Min(LevelsTotal, LevelsOffset + LevelsLimit);
		TArray<TSharedPtr<FJsonValue>> Levels;
		for (int32 Index = LevelsOffset; Index < LevelsEnd; ++Index)
		{
			Levels.Add(MakeShareable(new FJsonValueObject(LevelToJson(World, LoadedLevels[Index]))));
		}
		Payload->SetArrayField(TEXT("levels"), Levels);
		Payload->SetNumberField(TEXT("levels_total"), LevelsTotal);
		Payload->SetNumberField(TEXT("levels_offset"), LevelsOffset);
		Payload->SetNumberField(TEXT("levels_limit"), LevelsLimit);
		Payload->SetNumberField(TEXT("levels_count"), Levels.Num());
		Payload->SetBoolField(TEXT("levels_truncated"), LevelsEnd < LevelsTotal);

		TArray<FWorldCompositionTile> Tiles;
		TArray<ULevelStreaming*> StreamingRefs;
		if (bComposition && World->WorldComposition)
		{
			Tiles = World->WorldComposition->GetTilesList();
			Tiles.Sort([](const FWorldCompositionTile& A, const FWorldCompositionTile& B)
			{
				return A.PackageName.ToString() < B.PackageName.ToString();
			});
		}
		else if (World)
		{
			for (ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
			{
				if (StreamingLevel)
				{
					StreamingRefs.Add(StreamingLevel);
				}
			}
			StreamingRefs.Sort([](const ULevelStreaming& A, const ULevelStreaming& B)
			{
				return A.GetWorldAssetPackageName() < B.GetWorldAssetPackageName();
			});
		}

		const int32 StreamingTotal = bComposition ? Tiles.Num() : StreamingRefs.Num();
		const int32 StreamingOffset = FMath::Max(
			0, FUnrealMCPUtils::GetIntParam(Params, TEXT("streaming_offset"), 0));
		const int32 RequestedLimit = FUnrealMCPUtils::GetIntParam(
			Params, TEXT("streaming_limit"), 50);
		const int32 StreamingLimit = RequestedLimit <= 0
			? 2000
			: FMath::Clamp(RequestedLimit, 1, 2000);
		const int32 StreamingStart = FMath::Min(StreamingOffset, StreamingTotal);
		const int32 StreamingEnd = FMath::Min(StreamingTotal, StreamingStart + StreamingLimit);

		TArray<TSharedPtr<FJsonValue>> StreamingLevels;
		StreamingLevels.Reserve(FMath::Max(0, StreamingEnd - StreamingStart));
		if (bComposition)
		{
			for (int32 Index = StreamingStart; Index < StreamingEnd; ++Index)
			{
				StreamingLevels.Add(MakeShareable(new FJsonValueObject(
					TileToJson(World, Tiles[Index]))));
			}
		}
		else
		{
			for (int32 Index = StreamingStart; Index < StreamingEnd; ++Index)
			{
				StreamingLevels.Add(MakeShareable(new FJsonValueObject(
					StreamingToJson(World, StreamingRefs[Index]))));
			}
		}
		Payload->SetArrayField(TEXT("streaming"), StreamingLevels);
		Payload->SetNumberField(TEXT("streaming_total"), StreamingTotal);
		Payload->SetNumberField(TEXT("streaming_offset"), StreamingOffset);
		Payload->SetNumberField(TEXT("streaming_limit"), StreamingLimit);
		Payload->SetNumberField(TEXT("streaming_count"), StreamingLevels.Num());
		Payload->SetBoolField(TEXT("streaming_truncated"), StreamingEnd < StreamingTotal);
		return Payload;
	}

	TSharedPtr<FJsonObject> ActorToJson(const AActor* Actor, const FUnrealMCPJsonFieldSet* Fields){
		return FUnrealMCPUtils::ActorToJson(Actor, Fields, false);
	}

	const TArray<FString>& ActorFieldNames(){
		return FUnrealMCPUtils::ActorFieldNames();
	}

	FUnrealMCPResult RequireWorld(UWorld*& OutWorld, bool bWrite){
		FString Error;
		OutWorld = FUnrealMCPUtils::GetEditorWorld(Error);
		if (!OutWorld)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), Error);
		}
		if (bWrite && FUnrealMCPUtils::IsPlayActive())
		{
			return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult ResolveActorWriteWorld(
		const TSharedPtr<FJsonObject>& Params,
		UWorld*& OutWorld,
		bool& bOutPie,
		int32& OutInstance){
		OutWorld = nullptr;
		bOutPie = false;
		OutInstance = INDEX_NONE;
		const FString Mode =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("world"), TEXT("editor")).ToLower();
		if (Mode == TEXT("pie"))
		{
			bOutPie = true;
			return FUnrealMCPUtils::ResolvePlayWorld(Params, OutWorld, OutInstance);
		}
		if (Mode != TEXT("editor"))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("world"));
			Details->SetArrayField(
				TEXT("allowed"),
				{MakeShared<FJsonValueString>(TEXT("editor")),
				 MakeShared<FJsonValueString>(TEXT("pie"))});
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("world must be editor or pie"), Details);
		}
		return RequireWorld(OutWorld, true);
	}

	UObject* ResolveTarget(UWorld* World, const TSharedPtr<FJsonObject>& Params, AActor*& OutActor, FString& OutCode, FString& OutError){
		OutActor = FUnrealMCPUtils::FindActorByIdentity(World, FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), FUnrealMCPUtils::GetStringParam(Params, TEXT("level")), OutCode, OutError);
		if (!OutActor)
		{
			return nullptr;
		}
		const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
		if (ComponentName.IsEmpty())
		{
			return OutActor;
		}
		UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(OutActor, ComponentName, OutError);
		if (!Component)
		{
			OutCode = TEXT("ComponentNotFound");
			return nullptr;
		}
		return Component;
	}

	void RedrawEditorViewports(){
		if (GEditor)
		{
			GEditor->RedrawLevelEditingViewports();
		}
	}

	const TCHAR* AppMsgTypeToString(EAppMsgType::Type Type){
		switch (Type)
		{
		case EAppMsgType::Ok: return TEXT("ok");
		case EAppMsgType::OkCancel: return TEXT("ok_cancel");
		case EAppMsgType::YesNo: return TEXT("yes_no");
		case EAppMsgType::YesNoCancel: return TEXT("yes_no_cancel");
		case EAppMsgType::CancelRetryContinue: return TEXT("cancel_retry_continue");
		case EAppMsgType::YesNoYesAllNoAll: return TEXT("yes_no_yes_all_no_all");
		case EAppMsgType::YesNoYesAllNoAllCancel: return TEXT("yes_no_yes_all_no_all_cancel");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* AppReturnTypeToString(EAppReturnType::Type Type){
		switch (Type)
		{
		case EAppReturnType::Ok: return TEXT("ok");
		case EAppReturnType::Cancel: return TEXT("cancel");
		case EAppReturnType::Yes: return TEXT("yes");
		case EAppReturnType::No: return TEXT("no");
		case EAppReturnType::YesAll: return TEXT("yes_all");
		case EAppReturnType::NoAll: return TEXT("no_all");
		case EAppReturnType::Retry: return TEXT("retry");
		case EAppReturnType::Continue: return TEXT("continue");
		default: return TEXT("no");
		}
	}

	EAppReturnType::Type DefaultDialogResult(EAppMsgType::Type Type){
		switch (Type)
		{
		case EAppMsgType::Ok: return EAppReturnType::Ok;
		case EAppMsgType::YesNo: return EAppReturnType::No;
		case EAppMsgType::OkCancel: return EAppReturnType::Cancel;
		case EAppMsgType::YesNoCancel: return EAppReturnType::Cancel;
		case EAppMsgType::CancelRetryContinue: return EAppReturnType::Cancel;
		case EAppMsgType::YesNoYesAllNoAll: return EAppReturnType::No;
		case EAppMsgType::YesNoYesAllNoAllCancel: return EAppReturnType::Yes;
		default: return EAppReturnType::Yes;
		}
	}

	TArray<TSharedPtr<FJsonValue>> ModalMessagesToJson(const TArray<ModalMessage>& Messages){
		TArray<TSharedPtr<FJsonValue>> Items;
		for (const ModalMessage& Message : Messages)
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("type"), Message.Type);
			Item->SetStringField(TEXT("title"), Message.Title);
			Item->SetStringField(TEXT("text"), Message.Text);
			Item->SetStringField(TEXT("result"), Message.Result);
			Items.Add(MakeShareable(new FJsonValueObject(Item)));
		}
		return Items;
	}

	bool ComputeActorCropRect(FLevelEditorViewportClient* Client, const TArray<AActor*>& Actors, float Padding, FIntRect& OutRect){
		if (!Client || !Client->Viewport || Actors.Num() == 0)
		{
			return false;
		}
		FBox Box(ForceInit);
		for (AActor* Actor : Actors)
		{
			if (Actor)
			{
				Box += Actor->GetComponentsBoundingBox(true);
			}
		}
		if (!Box.IsValid)
		{
			return false;
		}

		FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
			Client->Viewport,
			Client->GetScene(),
			Client->EngineShowFlags).SetRealtimeUpdate(false));
		FSceneView* View = Client->CalcSceneView(&ViewFamily);
		if (!View)
		{
			return false;
		}

		const FIntPoint Size = Client->Viewport->GetSizeXY();
		if (Size.X < 1 || Size.Y < 1)
		{
			return false;
		}
		const FIntRect ViewRect(0, 0, Size.X, Size.Y);
		float MinX = FLT_MAX;
		float MinY = FLT_MAX;
		float MaxX = -FLT_MAX;
		float MaxY = -FLT_MAX;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector Corner(
				(Index & 1) ? Box.Max.X : Box.Min.X,
				(Index & 2) ? Box.Max.Y : Box.Min.Y,
				(Index & 4) ? Box.Max.Z : Box.Min.Z);
			FVector2D Screen;
			if (FSceneView::ProjectWorldToScreen(Corner, ViewRect, View->ViewMatrices.GetViewProjectionMatrix(), Screen))
			{
				MinX = FMath::Min(MinX, static_cast<float>(Screen.X));
				MinY = FMath::Min(MinY, static_cast<float>(Screen.Y));
				MaxX = FMath::Max(MaxX, static_cast<float>(Screen.X));
				MaxY = FMath::Max(MaxY, static_cast<float>(Screen.Y));
			}
		}
		if (MinX > MaxX || MinY > MaxY)
		{
			return false;
		}

		const float SafePadding = FMath::Max(0.0f, Padding);
		OutRect = FIntRect(
			FMath::Clamp(FMath::FloorToInt(MinX - SafePadding), 0, Size.X),
			FMath::Clamp(FMath::FloorToInt(MinY - SafePadding), 0, Size.Y),
			FMath::Clamp(FMath::CeilToInt(MaxX + SafePadding), 0, Size.X),
			FMath::Clamp(FMath::CeilToInt(MaxY + SafePadding), 0, Size.Y));
		return OutRect.Width() > 0 && OutRect.Height() > 0;
	}

	void ApplyOrthoZoom(FLevelEditorViewportClient* Client, const TArray<AActor*>& Actors, float Padding){
		if (!Client || !Client->Viewport || Actors.Num() == 0)
		{
			return;
		}
		FBox Box(ForceInit);
		for (AActor* Actor : Actors)
		{
			if (Actor)
			{
				Box += Actor->GetComponentsBoundingBox(true);
			}
		}
		if (!Box.IsValid)
		{
			return;
		}
		const FIntPoint Size = Client->Viewport->GetSizeXY();
		if (Size.X < 1 || Size.Y < 1)
		{
			return;
		}

		const FVector Center = Box.GetCenter();
		const FMatrix RotationMatrix = FRotationMatrix(Client->GetViewRotation());
		const FVector Right = RotationMatrix.GetUnitAxis(EAxis::Y);
		const FVector Up = RotationMatrix.GetUnitAxis(EAxis::Z);
		float HalfWidth = 0.0f;
		float HalfHeight = 0.0f;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector Corner(
				(Index & 1) ? Box.Max.X : Box.Min.X,
				(Index & 2) ? Box.Max.Y : Box.Min.Y,
				(Index & 4) ? Box.Max.Z : Box.Min.Z);
			const FVector Delta = Corner - Center;
			HalfWidth = FMath::Max(HalfWidth, FMath::Abs(Delta | Right));
			HalfHeight = FMath::Max(HalfHeight, FMath::Abs(Delta | Up));
		}

		const float SafePadding = FMath::Max(1.0f, Padding);
		const float RequiredUnitsPerPixel = FMath::Max(
			HalfWidth * 2.0f * SafePadding / Size.X,
			HalfHeight * 2.0f * SafePadding / Size.Y);
		const float CurrentUnitsPerPixel = Client->GetOrthoUnitsPerPixel(Client->Viewport);
		if (RequiredUnitsPerPixel <= 0.0f || CurrentUnitsPerPixel <= 0.0f)
		{
			return;
		}
		const float NewZoom = Client->GetOrthoZoom() * (RequiredUnitsPerPixel / CurrentUnitsPerPixel);
		Client->SetOrthoZoom(FMath::Clamp(NewZoom, 1.0f, 1.0e9f));
		Client->Invalidate(false);
	}

	const TCHAR* PropertyCode(const FString& Error, const TCHAR* Fallback){
		if (Error.Contains(TEXT("not editable")))
		{
			return TEXT("PropertyNotEditable");
		}
		if (Error.Contains(TEXT("ambiguous")))
		{
			return TEXT("InvalidRequest");
		}
		if (Error.Contains(TEXT("not found")))
		{
			return TEXT("PropertyNotFound");
		}
		if (Error.Contains(TEXT("cannot be null")))
		{
			return TEXT("InvalidRequest");
		}
		return Fallback;
	}

	bool ApplyProperties(UObject* Target, const TSharedPtr<FJsonObject>& Values, FString& OutError){
		if (!Values.IsValid() || Values->Values.Num() == 0)
		{
			return true;
		}
		return FUnrealMCPUtils::PatchEditableObjectProperties(Target, Values, OutError, nullptr);
	}

	bool RememberCurrentMapFile(const UWorld* World, FString& OutFilename){
		OutFilename.Reset();
		const UPackage* Package = (World && World->PersistentLevel) ? World->PersistentLevel->GetOutermost() : nullptr;
		if (!FUnrealMCPUtils::IsPackageOnDisk(Package))
		{
			return false;
		}
		return FPackageName::DoesPackageExist(Package->GetName(), nullptr, &OutFilename);
	}

	bool RestoreMapFile(const FString& Filename){
		if (Filename.IsEmpty())
		{
			return false;
		}
		return UEditorLoadingAndSavingUtils::LoadMap(Filename) != nullptr;
	}

	bool SaveLoadedLevel(
		ULevel* Level,
		FString& OutCode,
		FString& OutError,
		bool bCheckoutRelated,
		TArray<FString>* OutCheckedOut,
		TArray<FString>* OutRelated){
		return FUnrealMCPUtils::SaveLoadedLevel(
			Level, OutCode, OutError, bCheckoutRelated, OutCheckedOut, OutRelated);
	}

	FUnrealMCPResult SaveDirtyWorld(UWorld* World, bool bSaveDirty){
		TArray<ULevel*> DirtyLevels;
		for (ULevel* Level : World->GetLevels())
		{
			if (Level && Level->GetOutermost() && Level->GetOutermost()->IsDirty())
			{
				DirtyLevels.Add(Level);
			}
		}
		if (DirtyLevels.Num() == 0)
		{
			return FUnrealMCPResult::Ok();
		}
		if (!bSaveDirty)
		{
			return FUnrealMCPResult::Error(TEXT("LevelDirty"), TEXT("The current world has unsaved level changes"));
		}
		for (ULevel* Level : DirtyLevels)
		{
			if (!FUnrealMCPUtils::IsPackageOnDisk(Level->GetOutermost()))
			{
				return FUnrealMCPResult::Error(
					TEXT("LevelNotOnDisk"),
					FString::Printf(TEXT("Level '%s' has not been saved to disk"), *Level->GetOutermost()->GetName()));
			}
		}
		for (ULevel* Level : DirtyLevels)
		{
			FString Code;
			FString Error;
			if (!SaveLoadedLevel(Level, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
		}
		return FUnrealMCPResult::Ok();
	}

	TSharedPtr<FJsonObject> StreamingToJson(const UWorld* World, const ULevelStreaming* StreamingLevel){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const FString PackageName = StreamingLevel ? StreamingLevel->GetWorldAssetPackageName() : FString();
		ULevel* LoadedLevel = StreamingLevel ? StreamingLevel->GetLoadedLevel() : nullptr;
		Json->SetStringField(TEXT("package"), PackageName);
		Json->SetStringField(TEXT("class"), StreamingLevel && StreamingLevel->GetClass() ? StreamingLevel->GetClass()->GetPathName() : FString());
		Json->SetBoolField(TEXT("loaded"), LoadedLevel != nullptr);
		Json->SetBoolField(TEXT("visible"), StreamingLevel && StreamingLevel->GetShouldBeVisibleInEditor());
		Json->SetBoolField(TEXT("is_current"), World && LoadedLevel && LoadedLevel == World->GetCurrentLevel());
		Json->SetBoolField(TEXT("is_locked"), LoadedLevel && FLevelUtils::IsLevelLocked(LoadedLevel));
		const FTransform LevelTransform = StreamingLevel ? StreamingLevel->LevelTransform : FTransform::Identity;
		Json->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(LevelTransform.GetLocation()));
		Json->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(LevelTransform.Rotator()));
		return Json;
	}

	TArray<AActor*> SelectedActors(){
		TArray<AActor*> Actors;
		if (!GEditor)
		{
			return Actors;
		}
		for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
		{
			if (AActor* Actor = Cast<AActor>(*It))
			{
				if (IsValid(Actor))
				{
					Actors.Add(Actor);
				}
			}
		}
		return Actors;
	}

	void ClearComponentSelection(){
		if (!GEditor)
		{
			return;
		}
		if (USelection* Components = GEditor->GetSelectedComponents())
		{
			Components->DeselectAll();
		}
	}

	TArray<TSharedPtr<FJsonValue>> ActorsToJson(const TArray<AActor*>& Actors){
		TArray<TSharedPtr<FJsonValue>> Values;
		for (AActor* Actor : Actors)
		{
			Values.Add(MakeShareable(new FJsonValueObject(ActorToJson(Actor))));
		}
		return Values;
	}

	bool ReadObjectArray(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		int32 MaxCount,
		bool bAllowEmpty,
		TArray<TSharedPtr<FJsonObject>>& OutObjects,
		FString& OutCode,
		FString& OutError){
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(Key, Values) || !Values)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s array is required"), Key);
			return false;
		}
		if (Values->Num() == 0)
		{
			if (bAllowEmpty)
			{
				return true;
			}
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must not be empty"), Key);
			return false;
		}
		if (Values->Num() > MaxCount)
		{
			OutCode = TEXT("TooManyActors");
			OutError = FString::Printf(TEXT("%s is limited to %d entries"), Key, MaxCount);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("%s entries must be objects"), Key);
				return false;
			}
			OutObjects.Add(*Object);
		}
		return true;
	}

	TSharedPtr<FJsonValue> BatchItemJson(
		int32 Index,
		const TSharedPtr<FJsonObject>& Object,
		bool bOk,
		const FString& Code,
		const FString& Message){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetStringField(TEXT("name"), FUnrealMCPUtils::GetStringParam(Object, TEXT("name")));
		Row->SetStringField(TEXT("level"), FUnrealMCPUtils::GetStringParam(Object, TEXT("level")));
		Row->SetBoolField(TEXT("ok"), bOk);
		if (!bOk)
		{
			TSharedPtr<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetStringField(TEXT("code"), Code);
			Error->SetStringField(TEXT("message"), Message);
			Row->SetObjectField(TEXT("error"), Error);
		}
		return MakeShared<FJsonValueObject>(Row);
	}

	FUnrealMCPResult BatchItemError(
		int32 Index,
		const TArray<TSharedPtr<FJsonObject>>& Objects,
		const TArray<TSharedPtr<FJsonValue>>& Items,
		const FString& Code,
		const FString& Message,
		int32 SucceededOverride,
		bool bRolledBack){
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		const int32 Succeeded = SucceededOverride >= 0
			? SucceededOverride
			: FMath::Max(0, Items.Num() - 1);
		Details->SetNumberField(TEXT("index"), Index);
		Details->SetNumberField(TEXT("total"), Objects.Num());
		Details->SetNumberField(TEXT("count"), Items.Num());
		Details->SetNumberField(TEXT("failed"), 1);
		Details->SetNumberField(TEXT("failed_count"), 1);
		Details->SetNumberField(TEXT("succeeded"), Succeeded);
		Details->SetBoolField(TEXT("partial"), Succeeded > 0);
		Details->SetBoolField(TEXT("rolled_back"), bRolledBack);
		Details->SetBoolField(TEXT("applied"), false);
		Details->SetArrayField(TEXT("items"), Items);
		return FUnrealMCPResult::Error(Code, Message, Details);
	}

	bool ResolveActors(
		UWorld* World,
		const TArray<TSharedPtr<FJsonObject>>& Objects,
		TArray<AActor*>& OutActors,
		FString& OutCode,
		FString& OutError){
		for (const TSharedPtr<FJsonObject>& Object : Objects)
		{
			AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
				World,
				FUnrealMCPUtils::GetStringParam(Object, TEXT("name")),
				FUnrealMCPUtils::GetStringParam(Object, TEXT("level")),
				OutCode,
				OutError);
			if (!Actor)
			{
				return false;
			}
			OutActors.Add(Actor);
		}
		return true;
	}

	bool IsLodTilePackage(const FString& PackageName){
		const FString ShortName = FPackageName::GetShortName(PackageName);
		const int32 SuffixPos = ShortName.Find(WORLDTILE_LOD_PACKAGE_SUFFIX, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (SuffixPos == INDEX_NONE)
		{
			return false;
		}
		const FString Suffix = ShortName.Mid(SuffixPos);
		for (int32 Index = 1; Index <= WORLDTILE_LOD_MAX_INDEX; ++Index)
		{
			if (Suffix.Equals(FString::Printf(TEXT("%s%d"), WORLDTILE_LOD_PACKAGE_SUFFIX, Index), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	ULevel* FindLoadedLevelByPackage(const UWorld* World, const FString& PackageName){
		if (!World)
		{
			return nullptr;
		}
		for (ULevel* Level : World->GetLevels())
		{
			const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
			if (Package && Package->GetName().Equals(PackageName, ESearchCase::IgnoreCase))
			{
				return Level;
			}
		}
		return nullptr;
	}

	bool TileShouldBeVisible(const UWorld* World, const FWorldCompositionTile& Tile){
		const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
		if (!Settings || !Settings->bEnableWorldOriginRebasing)
		{
			return true;
		}
		if (!Tile.Info.Bounds.IsValid)
		{
			return true;
		}

		const FVector Extent = Tile.Info.Bounds.GetExtent();
		const FVector Position = Tile.Info.Bounds.GetCenter() + FVector(Tile.Info.AbsolutePosition - World->OriginLocation);
		const FBox WorldBounds(Position - Extent, Position + Extent);
		const float AxisLength = HALF_WORLD_MAX;
		const FBox EditableArea(FVector(-AxisLength, -AxisLength, -AxisLength), FVector(AxisLength, AxisLength, AxisLength));
		return EditableArea.IsInsideXY(WorldBounds) || WorldBounds.IntersectXY(EditableArea);
	}

	FString TileParentPackage(const FWorldCompositionTile& Tile){
		const FString Parent = Tile.Info.ParentTilePackageName;
		if (Parent.IsEmpty() || Parent.Equals(TEXT("None"), ESearchCase::IgnoreCase))
		{
			return FString();
		}
		return Parent;
	}

	TSharedPtr<FJsonObject> TileToJson(const UWorld* World, const FWorldCompositionTile& Tile){
		const FString PackageName = Tile.PackageName.ToString();
		const ULevel* LoadedLevel = FindLoadedLevelByPackage(World, PackageName);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("package"), PackageName);
		Json->SetBoolField(TEXT("loaded"), LoadedLevel != nullptr);
		Json->SetBoolField(TEXT("visible"), LoadedLevel && LoadedLevel->bIsVisible);
		Json->SetBoolField(TEXT("is_current"), World && LoadedLevel && LoadedLevel == World->GetCurrentLevel());
		Json->SetBoolField(TEXT("is_locked"), LoadedLevel && FLevelUtils::IsLevelLocked(const_cast<ULevel*>(LoadedLevel)));
		Json->SetObjectField(TEXT("position"), FUnrealMCPUtils::VectorToJson(FVector(Tile.Info.AbsolutePosition)));
		Json->SetStringField(TEXT("parent"), TileParentPackage(Tile));
		Json->SetStringField(TEXT("layer"), Tile.Info.Layer.Name);
		Json->SetNumberField(TEXT("streaming_distance"), Tile.Info.Layer.StreamingDistance);
		Json->SetBoolField(TEXT("distance_streaming"), Tile.Info.Layer.DistanceStreamingEnabled);
		return Json;
	}

	const FWorldCompositionTile* FindCompositionTile(UWorld* World, const FString& LevelPath, FString& OutCode, FString& OutError){
		if (!World || !World->WorldComposition)
		{
			OutCode = TEXT("NoEditorWorld");
			OutError = TEXT("No editor world is open");
			return nullptr;
		}
		if (LevelPath.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("level is required");
			return nullptr;
		}

		const FString PackageName = FUnrealMCPUtils::NormalizeLevelPackage(LevelPath);
		if (IsLodTilePackage(PackageName))
		{
			OutCode = TEXT("LodTileNotSupported");
			OutError = FString::Printf(TEXT("'%s' is a world composition LOD package"), *PackageName);
			return nullptr;
		}
		if (IsPersistentPackage(World, PackageName))
		{
			OutCode = TEXT("PersistentLevel");
			OutError = TEXT("The persistent level is not a streaming level");
			return nullptr;
		}

		TArray<const FWorldCompositionTile*> Matches;
		for (const FWorldCompositionTile& Tile : World->WorldComposition->GetTilesList())
		{
			if (Tile.PackageName.ToString().Equals(PackageName, ESearchCase::IgnoreCase))
			{
				Matches.Add(&Tile);
			}
		}
		if (Matches.Num() == 0 && !PackageName.Contains(TEXT("/")))
		{
			for (const FWorldCompositionTile& Tile : World->WorldComposition->GetTilesList())
			{
				const FString ShortName = FPackageName::GetShortName(Tile.PackageName.ToString());
				if (ShortName.Equals(PackageName, ESearchCase::IgnoreCase))
				{
					Matches.Add(&Tile);
				}
			}
		}
		if (Matches.Num() == 0)
		{
			OutCode = TEXT("StreamingNotFound");
			OutError = FString::Printf(TEXT("Streaming level '%s' was not found"), *LevelPath);
			return nullptr;
		}
		if (Matches.Num() > 1)
		{
			OutCode = TEXT("StreamingAmbiguous");
			OutError = FString::Printf(TEXT("Streaming level '%s' matches more than one level"), *LevelPath);
			return nullptr;
		}
		return Matches[0];
	}

	ULevelStreaming* FindTransientStreaming(UWorld* World, const FName& PackageName){
		if (!World)
		{
			return nullptr;
		}
		for (ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (StreamingLevel && StreamingLevel->HasAnyFlags(RF_Transient) && StreamingLevel->GetWorldAssetPackageFName() == PackageName)
			{
				return StreamingLevel;
			}
		}
		return nullptr;
	}

	void ResetEditorUndo(const TCHAR* Reason){
		if (GEditor && GEditor->Trans)
		{
			GEditor->Trans->Reset(FText::FromString(Reason));
		}
	}

	void RefreshCompositionBrowser(UWorld* World){
		if (World)
		{
			World->BroadcastLevelsChanged();
		}
		FEditorDelegates::RefreshLevelBrowser.Broadcast();
		RedrawEditorViewports();
	}

	bool IsUnderWorldRoot(const UWorld* World, const FString& PackageName){
		const FString WorldRoot = (World && World->WorldComposition) ? World->WorldComposition->GetWorldRoot() : FString();
		return !WorldRoot.IsEmpty() && PackageName.StartsWith(WorldRoot, ESearchCase::IgnoreCase);
	}

	bool UnloadLoadedCompositionLevel(UWorld* World, ULevel* LoadedLevel, const FString& PackageName, FString& OutError){
		if (!LoadedLevel)
		{
			return true;
		}
		if (LoadedLevel->IsPersistentLevel())
		{
			OutError = TEXT("The persistent level cannot be unloaded");
			return false;
		}
		if (World->GetCurrentLevel() == LoadedLevel)
		{
			UEditorLevelUtils::MakeLevelCurrent(World->PersistentLevel, true);
		}

		DeselectLevelActors(LoadedLevel);
		if (ULevelStreaming* StreamingLevel = FindTransientStreaming(World, FName(*PackageName)))
		{
			StreamingLevel->MarkPendingKill();
			World->RemoveStreamingLevel(StreamingLevel);
		}
		if (!UEditorLevelUtils::RemoveLevelFromWorld(LoadedLevel))
		{
			OutError = FString::Printf(TEXT("Streaming level '%s' is still loaded"), *PackageName);
			return false;
		}

		ResetEditorUndo(TEXT("Unloading Level"));
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		if (FindLoadedLevelByPackage(World, PackageName))
		{
			OutError = FString::Printf(TEXT("Streaming level '%s' is still loaded"), *PackageName);
			return false;
		}
		return true;
	}

	FUnrealMCPResult LoadCompositionTile(UWorld* World, const FString& LevelPath){
		FString Code;
		FString Error;
		const FWorldCompositionTile* Tile = FindCompositionTile(World, LevelPath, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}

		const FWorldCompositionTile TileCopy = *Tile;
		const FString PackageName = TileCopy.PackageName.ToString();
		if (FindLoadedLevelByPackage(World, PackageName))
		{
			return FUnrealMCPResult::Ok(TileToJson(World, TileCopy));
		}

		const FName PackageFName(*PackageName);
		ULevelStreaming* StreamingLevel = FindTransientStreaming(World, PackageFName);
		if (!StreamingLevel)
		{
			ULevelStreamingDynamic* DynamicLevel = NewObject<ULevelStreamingDynamic>(World, NAME_None, RF_Transient);
			DynamicLevel->SetWorldAssetByPackageName(PackageFName);
			DynamicLevel->LevelTransform = FTransform::Identity;
			DynamicLevel->PackageNameToLoad = PackageFName;
			World->AddStreamingLevel(DynamicLevel);
			StreamingLevel = DynamicLevel;
		}

		ULevel::StreamedLevelsOwningWorld.Add(PackageFName, World);
		UWorld::WorldTypePreLoadMap.FindOrAdd(PackageFName) = World->WorldType;
		UPackage* LevelPackage = LoadPackage(nullptr, *PackageName, LOAD_None);
		ULevel::StreamedLevelsOwningWorld.Remove(PackageFName);
		UWorld::WorldTypePreLoadMap.Remove(PackageFName);
		if (!LevelPackage)
		{
			return FUnrealMCPResult::Error(TEXT("LoadFailed"), FString::Printf(TEXT("Failed to load '%s'"), *PackageName));
		}

		UWorld* LevelWorld = UWorld::FindWorldInPackage(LevelPackage);
		if (!LevelWorld)
		{
			LevelWorld = UWorld::FollowWorldRedirectorInPackage(LevelPackage);
		}
		if (LevelWorld && LevelWorld->PersistentLevel)
		{
			StreamingLevel->LevelColor = LevelWorld->PersistentLevel->LevelColor;
			if (LevelWorld->PersistentLevel->bIsVisible && LevelWorld->PersistentLevel->OwningWorld != World)
			{
				if (UWorldComposition* OldComposition = LevelWorld->WorldComposition)
				{
					OldComposition->OnLevelRemovedFromWorld(LevelWorld->PersistentLevel);
				}
				if (World->WorldComposition)
				{
					World->WorldComposition->OnLevelAddedToWorld(LevelWorld->PersistentLevel);
				}
			}
		}

		const bool bShouldBeVisible = TileShouldBeVisible(World, TileCopy);
		StreamingLevel->SetShouldBeLoaded(true);
		StreamingLevel->SetShouldBeVisible(false);
		StreamingLevel->SetShouldBeVisibleInEditor(false);
		World->FlushLevelStreaming();

		ULevel* LoadedLevel = StreamingLevel->GetLoadedLevel();
		if (!LoadedLevel)
		{
			LoadedLevel = FindLoadedLevelByPackage(World, PackageName);
		}
		if (!LoadedLevel)
		{
			return FUnrealMCPResult::Error(TEXT("LoadFailed"), FString::Printf(TEXT("Streaming level '%s' did not load"), *PackageName));
		}

		UEditorLevelUtils::SetLevelVisibility(LoadedLevel, bShouldBeVisible, true, ELevelVisibilityDirtyMode::DontModify);
		ResetEditorUndo(TEXT("Loading Level"));
		RefreshCompositionBrowser(World);

		Tile = FindCompositionTile(World, PackageName, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		return FUnrealMCPResult::Ok(TileToJson(World, *Tile));
	}

	FUnrealMCPResult UnloadCompositionTile(UWorld* World, const FString& LevelPath){
		FString Code;
		FString Error;
		const FWorldCompositionTile* Tile = FindCompositionTile(World, LevelPath, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}

		const FString PackageName = Tile->PackageName.ToString();
		ULevel* LoadedLevel = FindLoadedLevelByPackage(World, PackageName);
		const bool bPersistent = LoadedLevel && LoadedLevel->IsPersistentLevel();
		if (LoadedLevel && FLevelUtils::IsLevelLocked(LoadedLevel))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The streaming level is locked"));
		}
		if (!UnloadLoadedCompositionLevel(World, LoadedLevel, PackageName, Error))
		{
			return FUnrealMCPResult::Error(bPersistent ? TEXT("PersistentLevel") : TEXT("UnloadFailed"), Error);
		}

		RefreshCompositionBrowser(World);
		Tile = FindCompositionTile(World, PackageName, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		return FUnrealMCPResult::Ok(TileToJson(World, *Tile));
	}

	FUnrealMCPResult AddCompositionTile(UWorld* World, const TSharedPtr<FJsonObject>& Params){
		const FString StreamingName = FUnrealMCPUtils::GetStringParam(Params, TEXT("streaming"));
		if (!StreamingName.IsEmpty() && !StreamingName.Equals(TEXT("always_loaded"), ESearchCase::IgnoreCase))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("streaming must be always_loaded on a world composition map"));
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
		if (bRotation || bScale)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rotation and scale are not used on a world composition map"));
		}

		bool bCreatePresent = false;
		bool bCreate = false;
		if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("create"), bCreatePresent, bCreate, TransformError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TransformError);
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
		if (IsLodTilePackage(Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(TEXT("LodTileNotSupported"), FString::Printf(TEXT("'%s' is a world composition LOD package"), *Parsed.PackageName));
		}
		if (IsPersistentPackage(World, Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(TEXT("PersistentLevel"), TEXT("The persistent level is not a streaming level"));
		}
		if (World->WorldComposition->GetWorldRoot().IsEmpty())
		{
			World->WorldComposition->Rescan();
		}
		if (!IsUnderWorldRoot(World, Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("TileOutsideWorldRoot"),
				FString::Printf(TEXT("'%s' is outside the world composition root '%s'"), *Parsed.PackageName, *World->WorldComposition->GetWorldRoot()));
		}

		if (!bCreate)
		{
			FString AssetError;
			const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, AssetError);
			if (!AssetData.IsValid())
			{
				return FUnrealMCPResult::Error(TEXT("AssetNotFound"), AssetError.IsEmpty() ? TEXT("Map was not found") : AssetError);
			}
			if (AssetData.AssetClass != UWorld::StaticClass()->GetFName())
			{
				return FUnrealMCPResult::Error(TEXT("WrongAssetType"), FString::Printf(TEXT("'%s' is not a World"), *Path));
			}
			if (World->WorldComposition->DoesTileExists(FName(*Parsed.PackageName)))
			{
				return FUnrealMCPResult::Error(TEXT("StreamingExists"), FString::Printf(TEXT("'%s' is already in this world"), *Parsed.PackageName));
			}

			World->WorldComposition->Rescan();
			RefreshCompositionBrowser(World);
			if (!World->WorldComposition->DoesTileExists(FName(*Parsed.PackageName)))
			{
				return FUnrealMCPResult::Error(TEXT("TileNotInComposition"), FString::Printf(TEXT("'%s' is not a world composition tile"), *Parsed.PackageName));
			}

			FString Code;
			FString Error;
			const FWorldCompositionTile* Tile = FindCompositionTile(World, Parsed.PackageName, Code, Error);
			if (!Tile)
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
			TSharedPtr<FJsonObject> Payload = TileToJson(World, *Tile);
			Payload->SetBoolField(TEXT("created"), false);
			return FUnrealMCPResult::Ok(Payload);
		}

		if (bLocation)
		{
			if (!FMath::IsFinite(Location.X) || !FMath::IsFinite(Location.Y) || !FMath::IsFinite(Location.Z)
				|| FMath::Abs(Location.X) > MAX_int32 || FMath::Abs(Location.Y) > MAX_int32 || FMath::Abs(Location.Z) > MAX_int32)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("location is outside the integer tile position range"));
			}
		}
		if (FPackageName::DoesPackageExist(Parsed.PackageName) || FindPackage(nullptr, *Parsed.PackageName))
		{
			return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
		}
		FString ExistingError;
		const FAssetData Existing = FUnrealMCPUtils::FindAssetData(Path, ExistingError);
		if (Existing.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("AssetExists"), FString::Printf(TEXT("'%s' already exists"), *Parsed.PackageName));
		}
		if (World->WorldComposition->DoesTileExists(FName(*Parsed.PackageName)))
		{
			return FUnrealMCPResult::Error(TEXT("StreamingExists"), FString::Printf(TEXT("'%s' is already in this world"), *Parsed.PackageName));
		}

		UWorld* TempWorld = UWorld::CreateWorld(EWorldType::None, false);
		if (!TempWorld)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to create streaming level '%s'"), *Parsed.PackageName));
		}

		FWorldTileInfo TileInfo;
		TileInfo.Position = FIntVector(FMath::RoundToInt(Location.X), FMath::RoundToInt(Location.Y), FMath::RoundToInt(Location.Z));
		TempWorld->GetOutermost()->WorldTileInfo = MakeUnique<FWorldTileInfo>(TileInfo);

		const FString Filename = FPackageName::LongPackageNameToFilename(Parsed.PackageName, FPackageName::GetMapPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		const bool bSaved = UEditorLoadingAndSavingUtils::SaveMap(TempWorld, Parsed.PackageName);
		UPackage* SavedPackage = TempWorld->GetOutermost();
		const bool bNameMatches = SavedPackage && SavedPackage->GetName().Equals(Parsed.PackageName, ESearchCase::IgnoreCase);
		FString CheckoutError;
		const bool bCheckedOut = bSaved && bNameMatches && FUnrealMCPUtils::CheckoutPackage(SavedPackage, CheckoutError);
		TempWorld->DestroyWorld(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		if (!bSaved || !bNameMatches)
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to create streaming level '%s'"), *Parsed.PackageName));
		}

		World->WorldComposition->Rescan();
		RefreshCompositionBrowser(World);
		if (!bCheckedOut)
		{
			return FUnrealMCPResult::Error(
				TEXT("CheckoutFailed"),
				FString::Printf(TEXT("Map '%s' was saved but source control add failed: %s"), *Parsed.PackageName, *CheckoutError));
		}
		if (!World->WorldComposition->DoesTileExists(FName(*Parsed.PackageName)))
		{
			return FUnrealMCPResult::Error(
				TEXT("CreateFailed"),
				FString::Printf(TEXT("Streaming level '%s' was saved but was not found after rescan"), *Parsed.PackageName));
		}

		const FUnrealMCPResult LoadResult = LoadCompositionTile(World, Parsed.PackageName);
		if (!LoadResult.bOk)
		{
			return LoadResult;
		}

		ULevel* LoadedLevel = FindLoadedLevelByPackage(World, Parsed.PackageName);
		if (LoadedLevel && LoadedLevel->bIsVisible)
		{
			UEditorLevelUtils::MakeLevelCurrent(LoadedLevel);
			if (World->GetCurrentLevel() != LoadedLevel)
			{
				return FUnrealMCPResult::Error(TEXT("LevelLocked"), FString::Printf(TEXT("Level '%s' could not be made current"), *Parsed.PackageName));
			}
		}

		FString Code;
		FString Error;
		const FWorldCompositionTile* Tile = FindCompositionTile(World, Parsed.PackageName, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
		TSharedPtr<FJsonObject> Payload = TileToJson(World, *Tile);
		Payload->SetBoolField(TEXT("created"), true);
		return FUnrealMCPResult::Ok(Payload);
	}

	FUnrealMCPResult RemoveCompositionTile(UWorld* World, const FString& LevelPath){
		FString Code;
		FString Error;
		const FWorldCompositionTile* Tile = FindCompositionTile(World, LevelPath, Code, Error);
		if (!Tile)
		{
			return FUnrealMCPResult::Error(Code, Error);
		}

		const FString PackageName = Tile->PackageName.ToString();
		ULevel* LoadedLevel = FindLoadedLevelByPackage(World, PackageName);
		if (LoadedLevel && FLevelUtils::IsLevelLocked(LoadedLevel))
		{
			return FUnrealMCPResult::Error(TEXT("LevelLocked"), TEXT("The streaming level is locked"));
		}
		if (!UnloadLoadedCompositionLevel(World, LoadedLevel, PackageName, Error))
		{
			return FUnrealMCPResult::Error(TEXT("UnloadFailed"), Error);
		}

		FString AssetError;
		const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(PackageName, AssetError);
		if (!AssetData.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), AssetError.IsEmpty() ? TEXT("Map was not found") : AssetError);
		}
		UObject* Asset = AssetData.GetAsset();
		if (!Asset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), FString::Printf(TEXT("Map '%s' could not be loaded for delete"), *PackageName));
		}

		const FUnrealMCPResult DeleteResult = FUnrealMCPUtils::DeleteAssetObject(Asset);
		if (!DeleteResult.bOk)
		{
			return DeleteResult;
		}

		World->WorldComposition->Rescan();
		RefreshCompositionBrowser(World);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("package"), PackageName);
		Payload->SetBoolField(TEXT("removed"), true);
		return FUnrealMCPResult::Ok(Payload);
	}

	bool IsPersistentPackage(const UWorld* World, const FString& PackageName){
		const UPackage* Package = (World && World->PersistentLevel) ? World->PersistentLevel->GetOutermost() : nullptr;
		return Package && Package->GetName().Equals(PackageName, ESearchCase::IgnoreCase);
	}

	bool HasStreamingPackage(const UWorld* World, const FString& PackageName){
		if (!World || IsPersistentPackage(World, PackageName))
		{
			return IsPersistentPackage(World, PackageName);
		}
		for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (StreamingLevel && StreamingLevel->GetWorldAssetPackageName().Equals(PackageName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	UClass* ResolveStreamingClass(const FString& Name, FString& OutError){
		if (Name.IsEmpty() || Name.Equals(TEXT("always_loaded"), ESearchCase::IgnoreCase))
		{
			return ULevelStreamingAlwaysLoaded::StaticClass();
		}
		if (Name.Equals(TEXT("dynamic"), ESearchCase::IgnoreCase))
		{
			return ULevelStreamingDynamic::StaticClass();
		}
		OutError = TEXT("streaming must be always_loaded or dynamic");
		return nullptr;
	}

	ULevelStreaming* FindStreaming(UWorld* World, const FString& LevelPath, FString& OutCode, FString& OutError){
		if (!World)
		{
			OutCode = TEXT("NoEditorWorld");
			OutError = TEXT("No editor world is open");
			return nullptr;
		}
		if (LevelPath.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("level is required");
			return nullptr;
		}

		const FString PackageName = FUnrealMCPUtils::NormalizeLevelPackage(LevelPath);
		if (IsPersistentPackage(World, PackageName))
		{
			OutCode = TEXT("PersistentLevel");
			OutError = TEXT("The persistent level is not a streaming level");
			return nullptr;
		}

		TArray<ULevelStreaming*> Matches;
		for (ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (StreamingLevel && StreamingLevel->GetWorldAssetPackageName().Equals(PackageName, ESearchCase::IgnoreCase))
			{
				Matches.Add(StreamingLevel);
			}
		}
		if (Matches.Num() == 0 && !PackageName.Contains(TEXT("/")))
		{
			for (ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
			{
				if (!StreamingLevel)
				{
					continue;
				}
				const FString ShortName = FPackageName::GetShortName(StreamingLevel->GetWorldAssetPackageName());
				if (ShortName.Equals(PackageName, ESearchCase::IgnoreCase))
				{
					Matches.Add(StreamingLevel);
				}
			}
		}
		if (Matches.Num() == 0)
		{
			OutCode = TEXT("StreamingNotFound");
			OutError = FString::Printf(TEXT("Streaming level '%s' was not found"), *LevelPath);
			return nullptr;
		}
		if (Matches.Num() > 1)
		{
			OutCode = TEXT("StreamingAmbiguous");
			OutError = FString::Printf(TEXT("Streaming level '%s' matches more than one level"), *LevelPath);
			return nullptr;
		}
		return Matches[0];
	}

	bool IsEditorOnlyActor(const AActor* Actor){
		return !Actor || Actor->IsA(AWorldSettings::StaticClass()) || FActorEditorUtils::IsABuilderBrush(Actor);
	}

	bool LoadStreamingPackage(UWorld* World, ULevelStreaming* StreamingLevel, FString& OutError){
		const FName PackageName = StreamingLevel->GetWorldAssetPackageFName();
		ULevel::StreamedLevelsOwningWorld.Add(PackageName, World);
		UWorld::WorldTypePreLoadMap.FindOrAdd(PackageName) = World->WorldType;
		UPackage* Package = LoadPackage(nullptr, *PackageName.ToString(), LOAD_None);
		ULevel::StreamedLevelsOwningWorld.Remove(PackageName);
		UWorld::WorldTypePreLoadMap.Remove(PackageName);
		if (!Package)
		{
			OutError = FString::Printf(TEXT("Failed to load '%s'"), *PackageName.ToString());
			return false;
		}

		StreamingLevel->SetShouldBeVisibleInEditor(true);
		if (ULevelStreamingDynamic* DynamicLevel = Cast<ULevelStreamingDynamic>(StreamingLevel))
		{
			DynamicLevel->SetShouldBeLoaded(true);
			DynamicLevel->SetShouldBeVisible(true);
		}
		World->FlushLevelStreaming();
		if (!StreamingLevel->GetLoadedLevel())
		{
			OutError = FString::Printf(TEXT("Streaming level '%s' did not load"), *PackageName.ToString());
			return false;
		}
		return true;
	}

	void DeselectLevelActors(ULevel* Level){
		if (!GEditor || !Level)
		{
			return;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (IsValid(Actor))
			{
				GEditor->SelectActor(Actor, false, false, true);
			}
		}
		GEditor->NoteSelectionChange();
	}

	TArray<AActor*> DuplicateRoots(const TArray<AActor*>& Selected, const AActor* Source){
		TSet<const AActor*> SelectedSet;
		for (const AActor* Actor : Selected)
		{
			SelectedSet.Add(Actor);
		}

		TArray<AActor*> Roots;
		for (AActor* Actor : Selected)
		{
			if (!Actor || Actor == Source)
			{
				continue;
			}
			const AActor* ParentActor = Actor->GetAttachParentActor();
			if (!ParentActor || !SelectedSet.Contains(ParentActor))
			{
				Roots.Add(Actor);
			}
		}
		return Roots;
	}

	bool ReadTransformEdit(const TSharedPtr<FJsonObject>& Object, AActor* Actor, TransformEdit& OutEdit, bool bRequireAny, FString& OutError){
		OutEdit.Actor = Actor;
		OutEdit.Location = Actor->GetActorLocation();
		OutEdit.Rotation = Actor->GetActorRotation();
		OutEdit.Scale = Actor->GetActorScale3D();
		if (!FUnrealMCPUtils::ReadPartialVector(Object, TEXT("location"), OutEdit.Location, OutEdit.bLocation, OutError)
			|| !FUnrealMCPUtils::ReadPartialRotator(Object, TEXT("rotation"), OutEdit.Rotation, OutEdit.bRotation, OutError)
			|| !FUnrealMCPUtils::ReadPartialVector(Object, TEXT("scale"), OutEdit.Scale, OutEdit.bScale, OutError))
		{
			return false;
		}
		if (bRequireAny && !OutEdit.bLocation && !OutEdit.bRotation && !OutEdit.bScale)
		{
			OutError = TEXT("location, rotation, or scale is required");
			return false;
		}
		return true;
	}

	void ApplyTransformEdit(const TransformEdit& Edit){
		AActor* Actor = Edit.Actor;
		Actor->Modify();
		if (Edit.bLocation)
		{
			Actor->SetActorLocation(Edit.Location);
		}
		if (Edit.bRotation)
		{
			Actor->SetActorRotation(Edit.Rotation);
		}
		if (Edit.bScale)
		{
			Actor->SetActorScale3D(Edit.Scale);
		}
		Actor->PostEditMove(true);
	}

	FLevelEditorViewportClient* GetViewportClient(){
		return GCurrentLevelEditingViewportClient;
	}

	TSharedPtr<FJsonObject> ViewportToJson(const FLevelEditorViewportClient* Client){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Client ? Client->GetViewLocation() : FVector::ZeroVector));
		Json->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Client ? Client->GetViewRotation() : FRotator::ZeroRotator));
		Json->SetNumberField(TEXT("fov"), Client ? Client->ViewFOV : 0.0);
		Json->SetNumberField(TEXT("ortho_zoom"), Client ? Client->GetOrthoZoom() : 0.0);
		Json->SetBoolField(TEXT("ortho"), Client ? Client->IsOrtho() : false);
		return Json;
	}

	bool ActorAttachesTo(const AActor* Child, const AActor* Parent){
		for (const AActor* Cursor = Parent; Cursor; Cursor = Cursor->GetAttachParentActor())
		{
			if (Cursor == Child)
			{
				return true;
			}
		}
		return false;
	}

	void SetLevelLock(ULevel* Level, bool bLocked){
		if (!Level || FLevelUtils::IsLevelLocked(Level) == bLocked)
		{
			return;
		}
		if (ULevelStreaming* StreamingLevel = FLevelUtils::FindStreamingLevel(Level))
		{
			const EObjectFlags CachedFlags = StreamingLevel->GetFlags();
			StreamingLevel->SetFlags(RF_Transactional);
			StreamingLevel->Modify();
			StreamingLevel->SetFlags(CachedFlags);
			StreamingLevel->bLocked = bLocked;
		}
		else
		{
			Level->Modify();
			Level->bLocked = bLocked;
		}
	}

	bool TileParentCycles(UWorld* World, const FName& TileName, const FString& ParentPackage){
		if (!World || !World->WorldComposition || ParentPackage.IsEmpty() || ParentPackage.Equals(TEXT("None"), ESearchCase::IgnoreCase))
		{
			return false;
		}
		if (TileName.ToString().Equals(ParentPackage, ESearchCase::IgnoreCase))
		{
			return true;
		}
		FName Cursor(*ParentPackage);
		TSet<FName> Seen;
		while (!Cursor.IsNone())
		{
			if (Seen.Contains(Cursor) || Cursor == TileName)
			{
				return true;
			}
			Seen.Add(Cursor);
			const FWorldTileInfo Info = World->WorldComposition->GetTileInfo(Cursor);
			if (Info.ParentTilePackageName.IsEmpty() || Info.ParentTilePackageName.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				break;
			}
			Cursor = FName(*Info.ParentTilePackageName);
		}
		return false;
	}

	bool FolderMatches(const FString& ActorFolder, const FString& Query, bool bRecursive){
		if (Query.IsEmpty())
		{
			return bRecursive || ActorFolder.IsEmpty();
		}
		if (ActorFolder.Equals(Query, ESearchCase::IgnoreCase))
		{
			return true;
		}
		return bRecursive && ActorFolder.StartsWith(Query + TEXT("/"), ESearchCase::IgnoreCase);
	}

	bool RejectImmovableActor(const AActor* Actor, FString& OutCode, FString& OutError){
		if (IsEditorOnlyActor(Actor))
		{
			OutCode = TEXT("ActorNotMovable");
			OutError = TEXT("World Settings and brush actors cannot be edited this way");
			return false;
		}
		if (Actor && FLevelUtils::IsLevelLocked(const_cast<AActor*>(Actor)))
		{
			OutCode = TEXT("LevelLocked");
			OutError = TEXT("The actor's level is locked");
			return false;
		}
		return true;
	}

	float AxisValue(const FVector& Value, int32 Axis){
		return Axis == 0 ? Value.X : (Axis == 1 ? Value.Y : Value.Z);
	}

	void SetAxisValue(FVector& Value, int32 Axis, float Component){
		if (Axis == 0)
		{
			Value.X = Component;
		}
		else if (Axis == 1)
		{
			Value.Y = Component;
		}
		else
		{
			Value.Z = Component;
		}
	}

	UNavigationSystemV1* GetNavigationSystem(UWorld* World){
		return World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	}

	bool ReadRequiredVector(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FVector& OutValue, FString& OutError){
		bool bPresent = false;
		if (!FUnrealMCPUtils::ReadPartialVector(Params, Key, OutValue, bPresent, OutError))
		{
			return false;
		}
		if (!bPresent)
		{
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}
		return true;
	}

	ULayersSubsystem* GetLayers(){
		return GEditor ? GEditor->GetEditorSubsystem<ULayersSubsystem>() : nullptr;
	}

	int32 LayerActorCount(ULayersSubsystem* Layers, const ULayer* Layer){
		if (!Layers || !Layer)
		{
			return 0;
		}
		return Layers->GetActorsFromLayer(Layer->LayerName).Num();
	}

	USplineComponent* FindSpline(const AActor* Actor, const FString& ComponentName, FString& OutError){
		if (!Actor)
		{
			OutError = TEXT("Actor is missing");
			return nullptr;
		}
		if (!ComponentName.IsEmpty())
		{
			UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(const_cast<AActor*>(Actor), ComponentName, OutError);
			USplineComponent* Spline = Cast<USplineComponent>(Component);
			if (!Spline)
			{
				OutError = Component ? TEXT("The component is not a spline") : OutError;
			}
			return Spline;
		}
		TInlineComponentArray<USplineComponent*> Splines;
		Actor->GetComponents(Splines);
		if (Splines.Num() == 0)
		{
			OutError = TEXT("The actor has no spline component");
			return nullptr;
		}
		return Splines[0];
	}

	UFoliageType* LoadFoliageType(const FString& Path, FString& OutCode, FString& OutError){
		if (Path.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("foliage_type is required");
			return nullptr;
		}
		const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, OutError);
		if (!AssetData.IsValid())
		{
			OutCode = TEXT("AssetNotFound");
			if (OutError.IsEmpty())
			{
				OutError = TEXT("Foliage type was not found");
			}
			return nullptr;
		}
		UFoliageType* FoliageType = Cast<UFoliageType>(AssetData.GetAsset());
		if (!FoliageType)
		{
			OutCode = TEXT("WrongAssetType");
			OutError = FString::Printf(TEXT("'%s' is not a Foliage Type"), *Path);
			return nullptr;
		}
		return FoliageType;
	}

	AInstancedFoliageActor* GetFoliageActor(UWorld* World, const FString& LevelPath, bool bCreate, FString& OutCode, FString& OutError){
		bool bLevelSpecified = false;
		ULevel* Level = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, OutError);
		if (bLevelSpecified && !Level)
		{
			OutCode = TEXT("LevelNotFound");
			return nullptr;
		}
		if (!Level)
		{
			Level = World->GetCurrentLevel() ? World->GetCurrentLevel() : World->PersistentLevel;
		}
		if (!Level)
		{
			OutCode = TEXT("NoEditorWorld");
			OutError = TEXT("The editor world has no current level");
			return nullptr;
		}
		if (bCreate && FLevelUtils::IsLevelLocked(Level))
		{
			OutCode = TEXT("LevelLocked");
			OutError = TEXT("The level is locked");
			return nullptr;
		}
		return AInstancedFoliageActor::GetInstancedFoliageActorForLevel(Level, bCreate);
	}

extern const int32 GMaxLandscapeEdge = 2048;

extern const int32 GMaxLandscapeSamples = 64;

	TSharedPtr<FJsonObject> TraceToJson(const UWorld* World, const FVector& Start, const FHitResult& Hit){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetBoolField(TEXT("hit"), Hit.bBlockingHit);
		if (!Hit.bBlockingHit)
		{
			return Json;
		}
		const AActor* Actor = Hit.GetActor();
		const UPrimitiveComponent* Component = Hit.GetComponent();
		const ULevel* Level = Actor ? Actor->GetLevel() : nullptr;
		const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
		Json->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Hit.Location));
		Json->SetObjectField(TEXT("normal"), FUnrealMCPUtils::VectorToJson(Hit.Normal));
		Json->SetNumberField(TEXT("distance"), FVector::Distance(Start, Hit.Location));
		Json->SetStringField(TEXT("actor"), Actor ? Actor->GetName() : FString());
		Json->SetStringField(TEXT("level"), Package ? Package->GetName() : FString());
		Json->SetStringField(TEXT("component"), Component ? Component->GetName() : FString());
		(void)World;
		return Json;
	}

	UPrimitiveComponent* FindPrimitive(AActor* Actor, const FString& ComponentName, FString& OutError){
		if (!ComponentName.IsEmpty())
		{
			UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, OutError);
			UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
			if (!Primitive)
			{
				OutError = Component ? TEXT("The component is not a primitive") : OutError;
			}
			return Primitive;
		}
		UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor ? Actor->GetRootComponent() : nullptr);
		if (!Root)
		{
			OutError = TEXT("The actor has no primitive root component");
		}
		return Root;
	}

	ALandscapeProxy* FindLandscape(UWorld* World, const FString& Name, const FString& Level, FString& OutCode, FString& OutError){
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(World, Name, Level, OutCode, OutError);
		ALandscapeProxy* Landscape = Cast<ALandscapeProxy>(Actor);
		if (Actor && !Landscape)
		{
			OutCode = TEXT("LandscapeNotFound");
			OutError = FString::Printf(TEXT("'%s' is not a landscape"), *Name);
		}
		return Landscape;
	}

	bool ReadLandscapeRect(const TSharedPtr<FJsonObject>& Params, int32& OutX, int32& OutY, int32& OutWidth, int32& OutHeight, FString& OutError){
		double X = 0.0;
		double Y = 0.0;
		double Width = 0.0;
		double Height = 0.0;
		if (!Params.IsValid()
			|| !Params->TryGetNumberField(TEXT("x"), X)
			|| !Params->TryGetNumberField(TEXT("y"), Y)
			|| !Params->TryGetNumberField(TEXT("width"), Width)
			|| !Params->TryGetNumberField(TEXT("height"), Height))
		{
			OutError = TEXT("x, y, width, and height are required");
			return false;
		}
		if (Width < 1.0 || Height < 1.0 || FMath::Frac(X) != 0.0 || FMath::Frac(Y) != 0.0 || FMath::Frac(Width) != 0.0 || FMath::Frac(Height) != 0.0)
		{
			OutError = TEXT("x, y, width, and height must be integers and the size must be positive");
			return false;
		}
		if (Width > GMaxLandscapeEdge || Height > GMaxLandscapeEdge)
		{
			OutError = FString::Printf(TEXT("width and height are limited to %d"), GMaxLandscapeEdge);
			return false;
		}
		OutX = static_cast<int32>(X);
		OutY = static_cast<int32>(Y);
		OutWidth = static_cast<int32>(Width);
		OutHeight = static_cast<int32>(Height);
		return true;
	}

	TSharedPtr<FJsonObject> LandscapeToJson(const ALandscapeProxy* Landscape){
		TSharedPtr<FJsonObject> Json = ActorToJson(Landscape);
		ULandscapeInfo* Info = Landscape ? Landscape->GetLandscapeInfo() : nullptr;
		int32 MinX = 0;
		int32 MinY = 0;
		int32 MaxX = 0;
		int32 MaxY = 0;
		const bool bExtent = Info && Info->GetLandscapeExtent(MinX, MinY, MaxX, MaxY);
		TSharedPtr<FJsonObject> Resolution = MakeShared<FJsonObject>();
		Resolution->SetNumberField(TEXT("x"), bExtent ? MaxX - MinX + 1 : 0);
		Resolution->SetNumberField(TEXT("y"), bExtent ? MaxY - MinY + 1 : 0);
		Json->SetObjectField(TEXT("resolution"), Resolution);
		Json->SetNumberField(TEXT("component_count"), Landscape ? Landscape->LandscapeComponents.Num() : 0);
		Json->SetStringField(TEXT("material"), Landscape && Landscape->LandscapeMaterial ? Landscape->LandscapeMaterial->GetPathName() : FString());
		return Json;
	}

	TArray<ULandscapeSplineControlPoint*>& LandscapeControlPoints(ULandscapeSplinesComponent* Component){
		FArrayProperty* Property = FindFProperty<FArrayProperty>(ULandscapeSplinesComponent::StaticClass(), TEXT("ControlPoints"));
		check(Property);
		return *Property->ContainerPtrToValuePtr<TArray<ULandscapeSplineControlPoint*>>(Component);
	}

	TArray<ULandscapeSplineSegment*>& LandscapeSegments(ULandscapeSplinesComponent* Component){
		FArrayProperty* Property = FindFProperty<FArrayProperty>(ULandscapeSplinesComponent::StaticClass(), TEXT("Segments"));
		check(Property);
		return *Property->ContainerPtrToValuePtr<TArray<ULandscapeSplineSegment*>>(Component);
	}

	FTransform LandscapeSplineTransform(const ALandscapeProxy* Landscape, const ULandscapeSplinesComponent* Splines){
		if (!Landscape || !Splines)
		{
			return FTransform::Identity;
		}
		return Landscape->LandscapeActorToWorld().GetRelativeTransform(Splines->GetComponentTransform());
	}

	TSharedPtr<FJsonObject> LandscapeSplinePointToJson(const ALandscapeProxy* Landscape, const ULandscapeSplineControlPoint* Point, int32 Index){
		const ULandscapeSplinesComponent* Splines = Landscape ? Landscape->SplineComponent : nullptr;
		const FVector WorldLocation = LandscapeSplineTransform(Landscape, Splines).InverseTransformPosition(Point ? Point->Location : FVector::ZeroVector);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(WorldLocation));
		Json->SetNumberField(TEXT("width"), Point ? Point->Width : 0.0f);
		Json->SetStringField(TEXT("layer"), Point ? Point->LayerName.ToString() : FString());
		return Json;
	}

	void ConnectLandscapeSplinePoints(ULandscapeSplinesComponent* Splines, ULandscapeSplineControlPoint* Start, ULandscapeSplineControlPoint* End, const FName& LayerName){
		ULandscapeSplineSegment* NewSegment = NewObject<ULandscapeSplineSegment>(Splines, NAME_None, RF_Transactional);
		LandscapeSegments(Splines).Add(NewSegment);
		NewSegment->Connections[0].ControlPoint = Start;
		NewSegment->Connections[1].ControlPoint = End;
		NewSegment->Connections[0].SocketName = Start->GetBestConnectionTo(End->Location);
		NewSegment->Connections[1].SocketName = End->GetBestConnectionTo(Start->Location);
		FVector StartLocation = FVector::ZeroVector;
		FRotator StartRotation = FRotator::ZeroRotator;
		FVector EndLocation = FVector::ZeroVector;
		FRotator EndRotation = FRotator::ZeroRotator;
		Start->GetConnectionLocationAndRotation(NewSegment->Connections[0].SocketName, StartLocation, StartRotation);
		End->GetConnectionLocationAndRotation(NewSegment->Connections[1].SocketName, EndLocation, EndRotation);
		NewSegment->Connections[0].TangentLen = (EndLocation - StartLocation).Size();
		NewSegment->Connections[1].TangentLen = NewSegment->Connections[0].TangentLen;
		NewSegment->AutoFlipTangents();
		NewSegment->LayerName = LayerName;
		Start->ConnectedSegments.Add(FLandscapeSplineConnection(NewSegment, 0));
		End->ConnectedSegments.Add(FLandscapeSplineConnection(NewSegment, 1));
		Start->AutoCalcRotation();
		End->AutoCalcRotation();
	}

	ULandscapeSplinesComponent* EnsureLandscapeSplines(ALandscapeProxy* Landscape){
		if (!Landscape)
		{
			return nullptr;
		}
		if (!Landscape->SplineComponent)
		{
			FVector Scale = FVector::OneVector;
			if (const USceneComponent* Root = Landscape->GetRootComponent())
			{
				const FVector Relative = Root->GetRelativeScale3D();
				Scale = FVector(
					FMath::IsNearlyZero(Relative.X) ? 1.0f : 1.0f / Relative.X,
					FMath::IsNearlyZero(Relative.Y) ? 1.0f : 1.0f / Relative.Y,
					FMath::IsNearlyZero(Relative.Z) ? 1.0f : 1.0f / Relative.Z);
			}
			Landscape->CreateSplineComponent(Scale);
		}
		return Landscape->SplineComponent;
	}

	void RefreshLandscapeSplines(ULandscapeSplinesComponent* Splines){
		if (!Splines)
		{
			return;
		}
		Splines->RebuildAllSplines(false);
		if (!Splines->IsRegistered())
		{
			Splines->RegisterComponent();
		}
		else
		{
			Splines->MarkRenderStateDirty();
		}
	}

	void UpdateStreamingLevelNames(ALevelStreamingVolume* Volume){
		if (!Volume)
		{
			return;
		}
		Volume->StreamingLevelNames.Reset();
		UWorld* OwningWorld = Volume->GetWorld();
		if (!OwningWorld)
		{
			return;
		}
		for (ULevelStreaming* LevelStreaming : OwningWorld->GetStreamingLevels())
		{
			if (LevelStreaming && LevelStreaming->EditorStreamingVolumes.Find(Volume) != INDEX_NONE)
			{
				Volume->StreamingLevelNames.Add(LevelStreaming->GetWorldAssetPackageFName());
			}
		}
	}

	TSharedPtr<FJsonObject> StreamingVolumeToJson(const ALevelStreamingVolume* Volume){
		TSharedPtr<FJsonObject> Json = ActorToJson(Volume);
		TArray<TSharedPtr<FJsonValue>> Names;
		if (Volume)
		{
			for (const FName& Name : Volume->StreamingLevelNames)
			{
				Names.Add(MakeShared<FJsonValueString>(Name.ToString()));
			}
		}
		Json->SetArrayField(TEXT("streaming_levels"), Names);
		return Json;
	}

	FString MobilityName(EComponentMobility::Type Mobility){
		switch (Mobility)
		{
		case EComponentMobility::Movable:
			return TEXT("movable");
		case EComponentMobility::Stationary:
			return TEXT("stationary");
		case EComponentMobility::Static:
		default:
			return TEXT("static");
		}
	}

	bool ParseMobility(const FString& Name, EComponentMobility::Type& OutMobility){
		if (Name.Equals(TEXT("static"), ESearchCase::IgnoreCase)) { OutMobility = EComponentMobility::Static; return true; }
		if (Name.Equals(TEXT("stationary"), ESearchCase::IgnoreCase)) { OutMobility = EComponentMobility::Stationary; return true; }
		if (Name.Equals(TEXT("movable"), ESearchCase::IgnoreCase)) { OutMobility = EComponentMobility::Movable; return true; }
		return false;
	}

	USceneComponent* FindSceneComponent(AActor* Actor, const FString& ComponentName, FString& OutCode, FString& OutError){
		if (ComponentName.IsEmpty())
		{
			USceneComponent* Root = Actor ? Actor->GetRootComponent() : nullptr;
			if (!Root)
			{
				OutCode = TEXT("MobilityUnavailable");
				OutError = TEXT("The actor has no scene root component");
			}
			return Root;
		}
		UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, OutError);
		USceneComponent* Scene = Cast<USceneComponent>(Component);
		if (!Scene)
		{
			OutCode = Component ? TEXT("MobilityUnavailable") : TEXT("ComponentNotFound");
			OutError = Component ? TEXT("The component is not a scene component") : OutError;
		}
		return Scene;
	}

	bool ReadBookmarkIndex(const TSharedPtr<FJsonObject>& Params, int32& OutIndex, FString& OutError){
		double Index = 0.0;
		if (!Params.IsValid() || !Params->TryGetNumberField(TEXT("index"), Index) || FMath::Frac(Index) != 0.0 || Index < 0.0 || Index > 9.0)
		{
			OutError = TEXT("index must be an integer from 0 to 9");
			return false;
		}
		OutIndex = static_cast<int32>(Index);
		return true;
	}

	TSharedPtr<FJsonObject> BookmarkToJson(int32 Index, const UBookMark* Bookmark){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Bookmark ? Bookmark->Location : FVector::ZeroVector));
		Json->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Bookmark ? Bookmark->Rotation : FRotator::ZeroRotator));
		return Json;
	}

	void CollectAttachedActors(AActor* Actor, TArray<AActor*>& OutActors){
		if (!Actor || OutActors.Contains(Actor))
		{
			return;
		}
		OutActors.Add(Actor);
		TArray<AActor*> Children;
		Actor->GetAttachedActors(Children);
		for (AActor* Child : Children)
		{
			CollectAttachedActors(Child, OutActors);
		}
	}

	TSharedPtr<FJsonObject> OriginToJson(const FIntVector& Origin){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), Origin.X);
		Json->SetNumberField(TEXT("y"), Origin.Y);
		Json->SetNumberField(TEXT("z"), Origin.Z);
		return Json;
	}

	bool ReadOrigin(const TSharedPtr<FJsonObject>& Params, FIntVector& OutOrigin, FString& OutError){
		const TSharedPtr<FJsonObject> Origin = FUnrealMCPUtils::GetObjectParam(Params, TEXT("origin"));
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;
		if (!Origin.IsValid()
			|| !Origin->TryGetNumberField(TEXT("x"), X)
			|| !Origin->TryGetNumberField(TEXT("y"), Y)
			|| !Origin->TryGetNumberField(TEXT("z"), Z)
			|| FMath::Frac(X) != 0.0
			|| FMath::Frac(Y) != 0.0
			|| FMath::Frac(Z) != 0.0
			|| X < static_cast<double>(MIN_int32)
			|| X > static_cast<double>(MAX_int32)
			|| Y < static_cast<double>(MIN_int32)
			|| Y > static_cast<double>(MAX_int32)
			|| Z < static_cast<double>(MIN_int32)
			|| Z > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("origin requires integer x, y, and z in centimeters");
			return false;
		}
		OutOrigin = FIntVector(static_cast<int32>(X), static_cast<int32>(Y), static_cast<int32>(Z));
		return true;
	}

	TSharedPtr<FJsonObject> Vector4ToJson(const FVector4& Value){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), Value.X);
		Json->SetNumberField(TEXT("y"), Value.Y);
		Json->SetNumberField(TEXT("z"), Value.Z);
		Json->SetNumberField(TEXT("w"), Value.W);
		return Json;
	}

	bool ReadVector4Field(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, bool& bPresent, FVector4& OutValue, FString& OutError){
		bPresent = false;
		const TSharedPtr<FJsonObject>* Child = nullptr;
		if (!Object.IsValid() || !Object->TryGetObjectField(Key, Child) || !Child || !Child->IsValid())
		{
			return true;
		}
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;
		double W = 1.0;
		if (!(*Child)->TryGetNumberField(TEXT("x"), X)
			|| !(*Child)->TryGetNumberField(TEXT("y"), Y)
			|| !(*Child)->TryGetNumberField(TEXT("z"), Z))
		{
			OutError = FString::Printf(TEXT("%s requires x, y, and z"), Key);
			return false;
		}
		(*Child)->TryGetNumberField(TEXT("w"), W);
		bPresent = true;
		OutValue = FVector4(X, Y, Z, W);
		return true;
	}

	TSharedPtr<FJsonObject> PostProcessToJson(const APostProcessVolume* Volume){
		TSharedPtr<FJsonObject> Json = ActorToJson(Volume);
		const FPostProcessSettings& Settings = Volume->Settings;
		Json->SetBoolField(TEXT("enabled"), Volume->bEnabled != 0);
		Json->SetBoolField(TEXT("unbound"), Volume->bUnbound != 0);
		Json->SetNumberField(TEXT("blend_weight"), Volume->BlendWeight);
		Json->SetNumberField(TEXT("priority"), Volume->Priority);

		TSharedPtr<FJsonObject> Exposure = MakeShared<FJsonObject>();
		Exposure->SetNumberField(TEXT("bias"), Settings.AutoExposureBias);
		Exposure->SetNumberField(TEXT("min_brightness"), Settings.AutoExposureMinBrightness);
		Exposure->SetNumberField(TEXT("max_brightness"), Settings.AutoExposureMaxBrightness);
		Exposure->SetBoolField(TEXT("override_bias"), Settings.bOverride_AutoExposureBias != 0);
		Exposure->SetBoolField(TEXT("override_min_brightness"), Settings.bOverride_AutoExposureMinBrightness != 0);
		Exposure->SetBoolField(TEXT("override_max_brightness"), Settings.bOverride_AutoExposureMaxBrightness != 0);
		Json->SetObjectField(TEXT("exposure"), Exposure);

		TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
		Color->SetObjectField(TEXT("saturation"), Vector4ToJson(Settings.ColorSaturation));
		Color->SetObjectField(TEXT("contrast"), Vector4ToJson(Settings.ColorContrast));
		Color->SetObjectField(TEXT("gain"), Vector4ToJson(Settings.ColorGain));
		Color->SetBoolField(TEXT("override_saturation"), Settings.bOverride_ColorSaturation != 0);
		Color->SetBoolField(TEXT("override_contrast"), Settings.bOverride_ColorContrast != 0);
		Color->SetBoolField(TEXT("override_gain"), Settings.bOverride_ColorGain != 0);
		Json->SetObjectField(TEXT("color"), Color);

		TSharedPtr<FJsonObject> DepthOfField = MakeShared<FJsonObject>();
		DepthOfField->SetNumberField(TEXT("focal_distance"), Settings.DepthOfFieldFocalDistance);
		DepthOfField->SetNumberField(TEXT("focal_region"), Settings.DepthOfFieldFocalRegion);
		DepthOfField->SetNumberField(TEXT("scale"), Settings.DepthOfFieldScale);
		DepthOfField->SetNumberField(TEXT("near_transition"), Settings.DepthOfFieldNearTransitionRegion);
		DepthOfField->SetNumberField(TEXT("far_transition"), Settings.DepthOfFieldFarTransitionRegion);
		DepthOfField->SetNumberField(TEXT("fstop"), Settings.DepthOfFieldFstop);
		DepthOfField->SetBoolField(TEXT("override_focal_distance"), Settings.bOverride_DepthOfFieldFocalDistance != 0);
		DepthOfField->SetBoolField(TEXT("override_focal_region"), Settings.bOverride_DepthOfFieldFocalRegion != 0);
		DepthOfField->SetBoolField(TEXT("override_scale"), Settings.bOverride_DepthOfFieldScale != 0);
		DepthOfField->SetBoolField(TEXT("override_near_transition"), Settings.bOverride_DepthOfFieldNearTransitionRegion != 0);
		DepthOfField->SetBoolField(TEXT("override_far_transition"), Settings.bOverride_DepthOfFieldFarTransitionRegion != 0);
		DepthOfField->SetBoolField(TEXT("override_fstop"), Settings.bOverride_DepthOfFieldFstop != 0);
		Json->SetObjectField(TEXT("dof"), DepthOfField);
		return Json;
	}

	TSharedPtr<FJsonObject> LevelBoundsToJson(const ALevelBounds* Bounds){
		TSharedPtr<FJsonObject> Json = ActorToJson(Bounds);
		const FBox Box = Bounds ? Bounds->GetComponentsBoundingBox(true) : FBox(EForceInit::ForceInit);
		const FVector Center = Box.IsValid ? Box.GetCenter() : FVector::ZeroVector;
		const FVector Extent = Box.IsValid ? Box.GetExtent() : FVector::ZeroVector;
		Json->SetObjectField(TEXT("center"), FUnrealMCPUtils::VectorToJson(Center));
		Json->SetObjectField(TEXT("extent"), FUnrealMCPUtils::VectorToJson(Extent));
		Json->SetBoolField(TEXT("auto_update"), Bounds && Bounds->bAutoUpdateBounds);
		Json->SetBoolField(TEXT("using_default"), Bounds && Bounds->IsUsingDefaultBounds());
		return Json;
	}

	bool ResolveLevelForBounds(UWorld* World, const TSharedPtr<FJsonObject>& Params, ULevel*& OutLevel, FString& OutError){
		const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
		bool bLevelSpecified = false;
		OutLevel = FUnrealMCPUtils::FindLoadedLevel(World, LevelPath, bLevelSpecified, OutError);
		if (bLevelSpecified && !OutLevel)
		{
			return false;
		}
		if (!OutLevel)
		{
			OutLevel = World->GetCurrentLevel() ? World->GetCurrentLevel() : World->PersistentLevel;
		}
		if (!OutLevel)
		{
			OutError = TEXT("No loaded level is available");
			return false;
		}
		return true;
	}

	UActorComponent* ResolveComponentFilter(
		const AActor* Actor, const FString& Filter, FString& OutCode, FString& OutError){
		if (Filter.IsEmpty())
		{
			return nullptr;
		}
		TArray<UActorComponent*> Components;
		FUnrealMCPUtils::CollectSortedComponents(Actor, Components);
		for (UActorComponent* Component : Components)
		{
			if (Component->GetName() == Filter)
			{
				return Component;
			}
		}
		for (UActorComponent* Component : Components)
		{
			if (Component->GetClass() && Component->GetClass()->GetName() == Filter)
			{
				return Component;
			}
		}
		OutCode = TEXT("ComponentNotFound");
		OutError = FString::Printf(TEXT("Component '%s' was not found on this actor"), *Filter);
		return nullptr;
	}

	FUnrealMCPResult LayerNotFound(ULayersSubsystem* Layers, const FString& Name){
		TArray<FString> LayerNames;
		if (Layers)
		{
			TArray<ULayer*> AllLayers;
			Layers->AddAllLayersTo(AllLayers);
			for (const ULayer* Layer : AllLayers)
			{
				if (Layer)
				{
					LayerNames.Add(Layer->LayerName.ToString());
				}
			}
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("LayerNotFound"),
			TEXT("layer"),
			Name,
			FString::Printf(TEXT("Layer '%s' was not found"), *Name),
			LayerNames);
	}
}

FUnrealMCPResult FUnrealMCPLevelHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_current"))
	{
		return HandleGetCurrent(Params);
	}
	if (Method == TEXT("list_actors"))
	{
		return HandleListActors(Params);
	}
	if (Method == TEXT("search_actors"))
	{
		return HandleSearchActors(Params);
	}
	if (Method == TEXT("search_actors_by_property"))
	{
		return HandleSearchActorsByProperty(Params);
	}
	if (Method == TEXT("get_object"))
	{
		return HandleGetObject(Params);
	}
	if (Method == TEXT("get_actor"))
	{
		return HandleGetActor(Params);
	}
	if (Method == TEXT("get_property"))
	{
		return HandleGetProperty(Params);
	}
	if (Method == TEXT("set_properties"))
	{
		return HandleSetProperties(Params);
	}
	if (Method == TEXT("set_transform"))
	{
		return HandleSetTransform(Params);
	}
	if (Method == TEXT("spawn_actor"))
	{
		return HandleSpawnActor(Params);
	}
	if (Method == TEXT("spawn_actors"))
	{
		return HandleSpawnActors(Params);
	}
	if (Method == TEXT("set_actors"))
	{
		return HandleSetActors(Params);
	}
	if (Method == TEXT("set_component_transform"))
	{
		return HandleSetComponentTransform(Params);
	}
	if (Method == TEXT("select_components"))
	{
		return HandleSelectComponents(Params);
	}
	if (Method == TEXT("get_summary"))
	{
		return HandleGetSummary(Params);
	}
	if (Method == TEXT("destroy_actor"))
	{
		return HandleDestroyActor(Params);
	}
	if (Method == TEXT("list_functions"))
	{
		return HandleListFunctions(Params);
	}
	if (Method == TEXT("call_function"))
	{
		return HandleCallFunction(Params);
	}
	if (Method == TEXT("call_function_many"))
	{
		return HandleCallFunctionMany(Params);
	}
	if (Method == TEXT("save"))
	{
		return HandleSave(Params);
	}
	if (Method == TEXT("open"))
	{
		return HandleOpen(Params);
	}
	if (Method == TEXT("create"))
	{
		return HandleCreate(Params);
	}
	if (Method == TEXT("set_actor"))
	{
		return HandleSetActor(Params);
	}
	if (Method == TEXT("rename_actor"))
	{
		return HandleRenameActor(Params);
	}
	if (Method == TEXT("get_selection"))
	{
		return HandleGetSelection(Params);
	}
	if (Method == TEXT("get_transform_report"))
	{
		return HandleGetTransformReport(Params);
	}
	if (Method == TEXT("capture_actor"))
	{
		return HandleCaptureActor(Params);
	}
	if (Method == TEXT("compare_actor"))
	{
		return HandleCompareActor(Params);
	}
	if (Method == TEXT("select"))
	{
		return HandleSelect(Params);
	}
	if (Method == TEXT("duplicate_actor"))
	{
		return HandleDuplicateActor(Params);
	}
	if (Method == TEXT("attach_actor"))
	{
		return HandleAttachActor(Params);
	}
	if (Method == TEXT("detach_actor"))
	{
		return HandleDetachActor(Params);
	}
	if (Method == TEXT("list_components"))
	{
		return HandleListComponents(Params);
	}
	if (Method == TEXT("list_sockets"))
	{
		return HandleListSockets(Params);
	}
	if (Method == TEXT("list_materials"))
	{
		return HandleListMaterials(Params);
	}
	if (Method == TEXT("add_component"))
	{
		return HandleAddComponent(Params);
	}
	if (Method == TEXT("remove_component"))
	{
		return HandleRemoveComponent(Params);
	}
	if (Method == TEXT("load_streaming"))
	{
		return HandleLoadStreaming(Params);
	}
	if (Method == TEXT("unload_streaming"))
	{
		return HandleUnloadStreaming(Params);
	}
	if (Method == TEXT("add_streaming"))
	{
		return HandleAddStreaming(Params);
	}
	if (Method == TEXT("remove_streaming"))
	{
		return HandleRemoveStreaming(Params);
	}
	if (Method == TEXT("repoint_streaming"))
	{
		return HandleRepointStreaming(Params);
	}
	if (Method == TEXT("set_current"))
	{
		return HandleSetCurrent(Params);
	}
	if (Method == TEXT("move_actors"))
	{
		return HandleMoveActors(Params);
	}
	if (Method == TEXT("get_viewport"))
	{
		return HandleGetViewport(Params);
	}
	if (Method == TEXT("set_viewport"))
	{
		return HandleSetViewport(Params);
	}
	if (Method == TEXT("focus_actors"))
	{
		return HandleFocusActors(Params);
	}
	if (Method == TEXT("set_transforms"))
	{
		return HandleSetTransforms(Params);
	}
	if (Method == TEXT("set_properties_many"))
	{
		return HandleSetPropertiesMany(Params);
	}
	if (Method == TEXT("set_level"))
	{
		return HandleSetLevel(Params);
	}
	if (Method == TEXT("list_folders"))
	{
		return HandleListFolders(Params);
	}
	if (Method == TEXT("select_folder"))
	{
		return HandleSelectFolder(Params);
	}
	if (Method == TEXT("group_actors"))
	{
		return HandleGroupActors(Params);
	}
	if (Method == TEXT("ungroup_actors"))
	{
		return HandleUngroupActors(Params);
	}
	if (Method == TEXT("snap_actors"))
	{
		return HandleSnapActors(Params);
	}
	if (Method == TEXT("align_actors"))
	{
		return HandleAlignActors(Params);
	}
	if (Method == TEXT("replace_actors"))
	{
		return HandleReplaceActors(Params);
	}
	if (Method == TEXT("get_world_settings"))
	{
		return HandleGetWorldSettings(Params);
	}
	if (Method == TEXT("set_world_settings"))
	{
		return HandleSetWorldSettings(Params);
	}
	if (Method == TEXT("build_navigation"))
	{
		return HandleBuildNavigation(Params);
	}
	if (Method == TEXT("cancel_navigation"))
	{
		return HandleCancelNavigation(Params);
	}
	if (Method == TEXT("get_navigation"))
	{
		return HandleGetNavigation(Params);
	}
	if (Method == TEXT("project_navigation"))
	{
		return HandleProjectNavigation(Params);
	}
	if (Method == TEXT("find_navigation_path"))
	{
		return HandleFindNavigationPath(Params);
	}
	if (Method == TEXT("list_layers"))
	{
		return HandleListLayers(Params);
	}
	if (Method == TEXT("set_layer"))
	{
		return HandleSetLayer(Params);
	}
	if (Method == TEXT("add_actors_to_layer"))
	{
		return HandleAddActorsToLayer(Params);
	}
	if (Method == TEXT("remove_actors_from_layer"))
	{
		return HandleRemoveActorsFromLayer(Params);
	}
	if (Method == TEXT("set_tags"))
	{
		return HandleSetTags(Params);
	}
	if (Method == TEXT("select_tag"))
	{
		return HandleSelectTag(Params);
	}
	if (Method == TEXT("destroy_actors"))
	{
		return HandleDestroyActors(Params);
	}
	if (Method == TEXT("get_undo"))
	{
		return HandleGetUndo(Params);
	}
	if (Method == TEXT("undo"))
	{
		return HandleUndo(Params);
	}
	if (Method == TEXT("redo"))
	{
		return HandleRedo(Params);
	}
	if (Method == TEXT("get_spline"))
	{
		return HandleGetSpline(Params);
	}
	if (Method == TEXT("set_spline"))
	{
		return HandleSetSpline(Params);
	}
	if (Method == TEXT("list_foliage"))
	{
		return HandleListFoliage(Params);
	}
	if (Method == TEXT("add_foliage"))
	{
		return HandleAddFoliage(Params);
	}
	if (Method == TEXT("remove_foliage"))
	{
		return HandleRemoveFoliage(Params);
	}
	if (Method == TEXT("build_lighting"))
	{
		return HandleBuildLighting(Params);
	}
	if (Method == TEXT("get_lighting"))
	{
		return HandleGetLighting(Params);
	}
	if (Method == TEXT("trace"))
	{
		return HandleTrace(Params);
	}
	if (Method == TEXT("trace_viewport"))
	{
		return HandleTraceViewport(Params);
	}
	if (Method == TEXT("set_mesh"))
	{
		return HandleSetMesh(Params);
	}
	if (Method == TEXT("set_material"))
	{
		return HandleSetMaterial(Params);
	}
	if (Method == TEXT("get_collision"))
	{
		return HandleGetCollision(Params);
	}
	if (Method == TEXT("set_collision"))
	{
		return HandleSetCollision(Params);
	}
	if (Method == TEXT("list_landscapes"))
	{
		return HandleListLandscapes(Params);
	}
	if (Method == TEXT("get_landscape_height"))
	{
		return HandleGetLandscapeHeight(Params);
	}
	if (Method == TEXT("set_landscape_height"))
	{
		return HandleSetLandscapeHeight(Params);
	}
	if (Method == TEXT("list_landscape_layers"))
	{
		return HandleListLandscapeLayers(Params);
	}
	if (Method == TEXT("set_landscape_layer"))
	{
		return HandleSetLandscapeLayer(Params);
	}
	if (Method == TEXT("set_landscape_grass"))
	{
		return HandleSetLandscapeGrass(Params);
	}
	if (Method == TEXT("list_hlod"))
	{
		return HandleListHLOD(Params);
	}
	if (Method == TEXT("build_hlod"))
	{
		return HandleBuildHLOD(Params);
	}
	if (Method == TEXT("build_hlod_all"))
	{
		return HandleBuildHLODAll(Params);
	}
	if (Method == TEXT("remove_hlod"))
	{
		return HandleRemoveHLOD(Params);
	}
	if (Method == TEXT("spawn_volume"))
	{
		return HandleSpawnVolume(Params);
	}
	if (Method == TEXT("list_landscape_splines"))
	{
		return HandleListLandscapeSplines(Params);
	}
	if (Method == TEXT("add_landscape_spline_point"))
	{
		return HandleAddLandscapeSplinePoint(Params);
	}
	if (Method == TEXT("set_landscape_spline_point"))
	{
		return HandleSetLandscapeSplinePoint(Params);
	}
	if (Method == TEXT("list_streaming_volumes"))
	{
		return HandleListStreamingVolumes(Params);
	}
	if (Method == TEXT("set_streaming_volumes"))
	{
		return HandleSetStreamingVolumes(Params);
	}
	if (Method == TEXT("get_mobility"))
	{
		return HandleGetMobility(Params);
	}
	if (Method == TEXT("set_mobility"))
	{
		return HandleSetMobility(Params);
	}
	if (Method == TEXT("get_pivot"))
	{
		return HandleGetPivot(Params);
	}
	if (Method == TEXT("set_pivot"))
	{
		return HandleSetPivot(Params);
	}
	if (Method == TEXT("merge_meshes"))
	{
		return HandleMergeMeshes(Params);
	}
	if (Method == TEXT("list_bookmarks"))
	{
		return HandleListBookmarks(Params);
	}
	if (Method == TEXT("goto_bookmark"))
	{
		return HandleGotoBookmark(Params);
	}
	if (Method == TEXT("save_bookmark"))
	{
		return HandleSaveBookmark(Params);
	}
	if (Method == TEXT("set_folder"))
	{
		return HandleSetFolder(Params);
	}
	if (Method == TEXT("get_world_origin"))
	{
		return HandleGetWorldOrigin(Params);
	}
	if (Method == TEXT("set_world_origin"))
	{
		return HandleSetWorldOrigin(Params);
	}
	if (Method == TEXT("get_post_process"))
	{
		return HandleGetPostProcess(Params);
	}
	if (Method == TEXT("set_post_process"))
	{
		return HandleSetPostProcess(Params);
	}
	if (Method == TEXT("get_level_bounds"))
	{
		return HandleGetLevelBounds(Params);
	}
	if (Method == TEXT("update_level_bounds"))
	{
		return HandleUpdateLevelBounds(Params);
	}
	if (Method == TEXT("capture"))
	{
		return HandleCapture(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}






