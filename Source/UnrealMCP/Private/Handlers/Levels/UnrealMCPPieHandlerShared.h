// Shared declarations for _PieHandler. Definitions live in UnrealMCPPieHandler.cpp.
#pragma once

#include "Handlers/Levels/UnrealMCPPieHandler.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Templates/Function.h"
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

class UWidgetComponent;

namespace _PieHandler
{
	bool ReadNumber(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		double& OutValue,
		bool& bOutPresent,
		FString& OutError);

	bool ReadBool(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		bool& bOutValue,
		bool& bOutPresent,
		FString& OutError);

extern TWeakObjectPtr<ACameraActor> FocusCamera;

extern TWeakObjectPtr<AActor> PreviousViewTarget;

	const TCHAR* WorldTypeToString(EPlaySessionWorldType WorldType);

	const TCHAR* DestinationToString(const FRequestPlaySessionParams& Params);

	const TCHAR* NetModeToString(ENetMode NetMode);

	const TCHAR* PlayNetModeToString(EPlayNetMode NetMode);

	const TCHAR* PropertyCode(const FString& Error, const TCHAR* Fallback);

	bool CopyCurrentRequest(FRequestPlaySessionParams& OutParams);

	TSharedPtr<IAssetViewport> FindActiveViewport();

	void SetDebugPause(bool bPause);

	FUnrealMCPResult RejectIfBuildRunning();

	TSharedPtr<FJsonObject> WorldToJson(const FWorldContext& Context, const UWorld* PlayWorld);

	TSharedPtr<FJsonObject> BuildStatus();

extern const int32 DefaultActorLimit;

extern const int32 MaxActorLimit;

	int32 InstanceOf(const UWorld* World);

	void SetInstance(const TSharedPtr<FJsonObject>& Json, int32 Instance);

	FUnrealMCPResult ResolvePlayWorld(const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutInstance);

	FUnrealMCPResult ReadPlayerIndex(const TSharedPtr<FJsonObject>& Params, int32& OutIndex);

	TSharedPtr<FJsonObject> ActorToJson(
		const AActor* Actor, const FUnrealMCPJsonFieldSet* Fields = nullptr);

	const TArray<FString>& ActorFieldNames();

	TSharedPtr<FJsonObject> ComponentToJson(const AActor* Actor, const UActorComponent* Component);

	TSharedPtr<FJsonObject> ObjectSummary(const UObject* Object);

	UObject* ResolveTarget(UWorld* World, const TSharedPtr<FJsonObject>& Params, AActor*& OutActor, FString& OutCode, FString& OutError);

	void SortedComponents(AActor* Actor, TArray<UActorComponent*>& OutComponents);

	UActorComponent* ResolveComponentFilter(
		AActor* Actor, const FString& Filter, FString& OutCode, FString& OutError);

	UPrimitiveComponent* FindPrimitive(
		AActor* Actor, const FString& ComponentName, FString& OutError);

	ACameraActor* FindSpawnedCamera(UWorld* World);

	const TCHAR* WidgetVisibilityName(ESlateVisibility Visibility);

	void CollectPlayWidgets(UWorld* World, int32 MaxWidgets, TArray<UUserWidget*>& OutWidgets, bool& bOutTruncated);

	int32 CountWidgets(UUserWidget* Widget);

	struct FWidgetWalkBudget
	{
		int32 MaxDepth = 16;
		int32 MaxWidgets = 2000;
	};

	// Visits panels and nested UUserWidget instances. Owner is the nearest nested
	// UserWidget instance name (empty at the root tree). Returning false stops the walk.
	bool WalkWidgets(
		UWidget* Start,
		const FWidgetWalkBudget& Budget,
		TFunctionRef<bool(UWidget*, UWidget*, int32, const FString&)> Visitor,
		bool& bOutTruncated,
		bool& bOutDepthTruncated,
		FString& OutStopReason);

	void CollectWidgetTree(
		UWidget* Widget,
		const FString& Parent,
		int32 Depth,
		int32 MaxRows,
		TArray<TSharedPtr<FJsonValue>>& Rows,
		bool& bOutTruncated,
		UWorld* GeometryWorld,
		int32 MaxDepth,
		bool& bOutDepthTruncated);

	TSharedPtr<FJsonObject> WidgetGeometryToJson(UWorld* World, UWidget* Widget);

	TSharedPtr<FJsonObject> WidgetComponentToJson(UWidget* Widget);

	TSharedPtr<FJsonObject> WidgetFocusToJson(UWorld* World, UWidget* Widget);

	TSharedPtr<FJsonObject> WidgetNavigationToJson(UWidget* Widget);

	TSharedPtr<FJsonObject> ListViewToJson(
		UWorld* World,
		UWidget* Widget,
		int32 Offset,
		int32 Limit,
		int32 MaxEntries,
		bool bIncludeGeometry,
		bool& bOutTruncated);

	void CollectTexts(
		UWidget* Widget,
		TArray<TSharedPtr<FJsonValue>>& Rows,
		int32& OutTotal,
		int32 MaxRows,
		bool& bOutTruncated,
		int32 MaxDepth,
		bool& bOutDepthTruncated);

	const TCHAR* SlateVisibilityName(EVisibility Visibility);

	bool GetViewportSlateWidget(UWorld* World, TSharedPtr<SViewport>& OutWidget, FGeometry& OutGeometry);

	bool GetViewportSize(UWorld* World, FVector2D& OutSize);

	bool ResolvePlayerController(
		UWorld* World,
		const TSharedPtr<FJsonObject>& Params,
		APlayerController*& OutController,
		FString& OutError);

	void CollectSlateWidgetMap(
		UWorld* World,
		int32 MaxWidgets,
		TMap<const SWidget*, UWidget*>& OutMap);

	// Slate widgets without a UMG counterpart (viewport, panel primitives) fall back to type names.
	TSharedPtr<FJsonObject> SlateWidgetRow(
		const SWidget& SlateWidget,
		const TMap<const SWidget*, UWidget*>& Map);

	bool FindPlayWidget(
		UWorld* World,
		const FString& Name,
		UUserWidget*& OutWidget,
		FUnrealMCPResult& OutError);

	UWidget* ResolveWidgetTarget(
		UWorld* World,
		const FString& WidgetName,
		const FString& OwnerName,
		FUnrealMCPResult& OutError);

	UWidgetComponent* FindWidgetComponent(UWorld* World, UWidget* Widget);

	void CollectButtons(UWidget* Root, int32 MaxButtons, TArray<UWidget*>& OutButtons);

	FString ControlKindName(const UWidget* Widget);

	bool ControlMatches(const UWidget* Widget, const FString& Kind);

	void CollectControls(
		UWidget* Root, const FString& Kind, int32 MaxControls, TArray<UWidget*>& OutControls);

	void CollectControlWidgets(
		UWidget* Root,
		int32 MaxControls,
		TArray<UWidget*>& OutControls,
		int32 MaxDepth,
		bool& bOutTruncated,
		bool& bOutDepthTruncated);

	TSharedPtr<FJsonObject> ControlToJson(UWidget* Widget, int32 Index);

	// Widget geometry is reported in viewport pixels, the space pie.pointer and pie.hit_test consume.
	bool WidgetGeometryToViewport(
		UWorld* World,
		const FGeometry& WidgetGeometry,
		FVector2D& OutCenter,
		FVector2D& OutSize,
		bool& bOutOnScreen);

	bool LocatePointerPath(
		UWorld* World,
		const FVector2D& ViewportPos,
		int32 UserIndex,
		FWidgetPath& OutPath,
		FVector2D& OutSlatePos,
		FString& OutError);

	bool SendPointerEvent(
		const FWidgetPath& Path,
		const FVector2D& SlatePos,
		const FString& Type,
		const TSet<FKey>& PressedButtons,
		FKey EffectingButton,
		int32 UserIndex,
		bool bTouch,
		bool bTouchPressed,
		int32 TouchIndex,
		bool& bOutHandled);

	ESlateVisibility VisibilityFromName(const FString& Name);

	bool TryReadVector(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Field,
		const FVector& Default,
		FVector& OutValue,
		bool& bOutPresent);

	bool TryReadRotator(
		const TSharedPtr<FJsonObject>& Params,
		FRotator& OutValue,
		bool& bOutPresent);

	TSharedPtr<FJsonObject> CameraToJson(const APlayerController* Controller);

	FString NetModeName(ENetMode Mode);

	FString WidgetPath(const UWidget* Widget);

	UWidget* FindDescendantWidget(UUserWidget* Root, const FString& Requested, FUnrealMCPResult& OutError);

	bool ApplyRuntimeStyle(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& Style,
		TSharedPtr<FJsonObject>& OutReadback,
		TArray<TSharedPtr<FJsonValue>>& OutApplied,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails);

	bool ApplyRuntimeMaterialParameters(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& Params,
		TSharedPtr<FJsonObject>& OutReadback,
		TArray<TSharedPtr<FJsonValue>>& OutApplied,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails);

	bool ApplySlotWrite(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& SlotParams,
		TSharedPtr<FJsonObject>& Payload,
		TArray<FString>& Applied,
		FUnrealMCPResult& OutError);

	bool ApplyCommonUIWrite(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& CommonUiParams,
		TSharedPtr<FJsonObject>& Payload,
		TArray<FString>& Applied,
		TArray<FString>& Broadcasted,
		FUnrealMCPResult& OutError);

	void AppendCommonUiControlJson(UWidget* Widget, TSharedPtr<FJsonObject>& Row);

	TSharedPtr<FJsonObject> RuntimeMaterialParametersToJson(UWidget* Target, int32 MaxParameters);

	struct FPieCameraSnapshot
	{
		TWeakObjectPtr<AActor> ViewTarget;
		TWeakObjectPtr<UWorld> World;
		float Fov = 0.0f;
	};

extern TMap<int32, FPieCameraSnapshot> CameraSnapshots;
}
