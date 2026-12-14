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
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/CircularThrobber.h"
#include "Components/ComboBoxString.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/ExpandableArea.h"
#include "Components/Image.h"
#include "Components/InputKeySelector.h"
#include "Components/InvalidationBox.h"
#include "Components/ListView.h"
#include "Components/ListViewBase.h"
#include "CommonAnimatedSwitcher.h"
#include "CommonVisibilitySwitcher.h"
#include "Components/MenuAnchor.h"
#include "Widgets/Input/SMenuAnchor.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
#include "Components/ProgressBar.h"
#include "Components/RetainerBox.h"
#include "Components/SafeZone.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/Throbber.h"
#include "Components/TreeView.h"
#include "Components/WidgetSwitcher.h"
#include "Components/MeshComponent.h"
#include "Components/PanelWidget.h"
#include "Components/PrimitiveComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/NativeWidgetHost.h"
#include "Components/TextBlock.h"
#include "Components/Viewport.h"
#include "Components/Widget.h"
#include "Components/WidgetComponent.h"
#include "Engine/Selection.h"
#include "Engine/DataTable.h"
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
#include "Utils/UnrealMCPWidgetCaps.h"

namespace _PieHandler
{
bool ReadNumber(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Key,
	double& OutValue,
	bool& bOutPresent,
	FString& OutError)
{
	bOutPresent = false;
	if (!Object.IsValid() || !Object->HasField(Key))
	{
		return true;
	}
	if (!Object->TryGetNumberField(Key, OutValue) || !FMath::IsFinite(OutValue))
	{
		OutError = FString::Printf(TEXT("%s must be a finite number"), Key);
		return false;
	}
	bOutPresent = true;
	return true;
}

bool ReadBool(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Key,
	bool& bOutValue,
	bool& bOutPresent,
	FString& OutError)
{
	bOutPresent = false;
	if (!Object.IsValid() || !Object->HasField(Key))
	{
		return true;
	}
	if (!Object->TryGetBoolField(Key, bOutValue))
	{
		OutError = FString::Printf(TEXT("%s must be a bool"), Key);
		return false;
	}
	bOutPresent = true;
	return true;
}

TWeakObjectPtr<ACameraActor> FocusCamera;

TWeakObjectPtr<AActor> PreviousViewTarget;

const TCHAR* WorldTypeToString(EPlaySessionWorldType WorldType){
		return WorldType == EPlaySessionWorldType::SimulateInEditor ? TEXT("simulate") : TEXT("play");
	}

const TCHAR* DestinationToString(const FRequestPlaySessionParams& Params){
		if (Params.SessionDestination == EPlaySessionDestinationType::NewProcess)
		{
			return TEXT("new_process");
		}
		if (Params.SessionDestination == EPlaySessionDestinationType::Launcher)
		{
			return TEXT("launcher");
		}
		if (Params.DestinationSlateViewport.IsSet())
		{
			return TEXT("viewport");
		}
		return TEXT("new_window");
	}

const TCHAR* NetModeToString(ENetMode NetMode){
		switch (NetMode)
		{
		case NM_DedicatedServer:
			return TEXT("dedicated_server");
		case NM_ListenServer:
			return TEXT("listen_server");
		case NM_Client:
			return TEXT("client");
		default:
			return TEXT("standalone");
		}
	}

const TCHAR* PlayNetModeToString(EPlayNetMode NetMode){
		switch (NetMode)
		{
		case PIE_ListenServer:
			return TEXT("listen_server");
		case PIE_Client:
			return TEXT("client");
		default:
			return TEXT("standalone");
		}
	}

const TCHAR* PropertyCode(const FString& Error, const TCHAR* Fallback){
		if (Error.Contains(TEXT("not editable")))
		{
			return TEXT("PropertyNotEditable");
		}
		if (Error.Contains(TEXT("ambiguous")) || Error.Contains(TEXT("cannot be null")))
		{
			return TEXT("InvalidRequest");
		}
		if (Error.Contains(TEXT("not found")))
		{
			return TEXT("PropertyNotFound");
		}
		return Fallback;
	}

bool CopyCurrentRequest(FRequestPlaySessionParams& OutParams){
		if (!GEditor)
		{
			return false;
		}
		if (GEditor->IsPlayingSessionInEditor())
		{
			const TOptional<FPlayInEditorSessionInfo> Info = GEditor->GetPlayInEditorSessionInfo();
			if (Info.IsSet())
			{
				OutParams = Info->OriginalRequestParams;
				return true;
			}
		}
		if (GEditor->IsPlaySessionRequestQueued())
		{
			const TOptional<FRequestPlaySessionParams> Request = GEditor->GetPlaySessionRequest();
			if (Request.IsSet())
			{
				OutParams = Request.GetValue();
				return true;
			}
		}
		return false;
	}

TSharedPtr<IAssetViewport> FindActiveViewport(){
		if (!FModuleManager::Get().IsModuleLoaded(TEXT("LevelEditor")))
		{
			return nullptr;
		}
		FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
		const TSharedPtr<IAssetViewport> Viewport = LevelEditorModule.GetFirstActiveViewport();
		if (!Viewport.IsValid() || !FSlateApplication::IsInitialized())
		{
			return nullptr;
		}
		if (!FSlateApplication::Get().FindWidgetWindow(Viewport->AsWidget()).IsValid())
		{
			return nullptr;
		}
		return Viewport;
	}

void SetDebugPause(bool bPause){
		if (!GEngine)
		{
			return;
		}
		const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
		for (int32 Index = 0; Index < Contexts.Num(); ++Index)
		{
			UWorld* World = Contexts[Index].World();
			if (World && World->IsPlayInEditor())
			{
				World->bDebugPauseExecution = bPause;
				if (!bPause)
				{
					World->bDebugFrameStepExecution = false;
				}
			}
		}
	}

FUnrealMCPResult RejectIfBuildRunning(){
		if (!GEditor)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
		}
		if (GEditor->bIsCompiling)
		{
			return FUnrealMCPResult::Error(TEXT("EditorCompiling"), TEXT("The editor is compiling"));
		}
		if (GEditor->IsLightingBuildCurrentlyRunning() || FEditorBuildUtils::IsBuildCurrentlyRunning())
		{
			return FUnrealMCPResult::Error(TEXT("LightingBuildInProgress"), TEXT("An editor build is currently running"));
		}
		return FUnrealMCPResult::Ok();
	}

TSharedPtr<FJsonObject> WorldToJson(const FWorldContext& Context, const UWorld* PlayWorld){
		UWorld* World = Context.World();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const UPackage* Package = nullptr;
		if (World)
		{
			Package = World->PersistentLevel ? World->PersistentLevel->GetOutermost() : World->GetOutermost();
		}
		Json->SetStringField(TEXT("name"), World ? World->GetName() : FString());
		Json->SetStringField(TEXT("map"), Package ? Package->GetName() : FString());
		Json->SetStringField(TEXT("net_mode"), World ? NetModeToString(World->GetNetMode()) : TEXT("standalone"));
		Json->SetNumberField(TEXT("pie_instance"), Context.PIEInstance);
		Json->SetBoolField(TEXT("begun_play"), World && World->HasBegunPlay());
		Json->SetBoolField(TEXT("paused"), World && World->bDebugPauseExecution);
		Json->SetBoolField(TEXT("is_play_world"), World && World == PlayWorld);
		Json->SetNumberField(TEXT("time_seconds"), World ? World->GetTimeSeconds() : 0.0);
		return Json;
	}

TSharedPtr<FJsonObject> BuildStatus(){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		const bool bEditor = GEditor != nullptr;
		const bool bQueued = bEditor && GEditor->IsPlaySessionRequestQueued();
		const bool bSession = bEditor && GEditor->IsPlayingSessionInEditor();
		UWorld* PlayWorld = bEditor ? GEditor->PlayWorld : nullptr;
		const bool bActive = PlayWorld != nullptr;
		Payload->SetBoolField(TEXT("playing"), bEditor && GEditor->IsPlaySessionInProgress());
		Payload->SetBoolField(TEXT("queued"), bQueued);
		Payload->SetBoolField(TEXT("active"), bActive);
		Payload->SetBoolField(TEXT("simulating"), bEditor && GEditor->IsSimulateInEditorInProgress());
		Payload->SetBoolField(TEXT("paused"), bActive && PlayWorld->bDebugPauseExecution);
		Payload->SetBoolField(TEXT("end_requested"), bEditor && GEditor->ShouldEndPlayMap());
		Payload->SetNumberField(TEXT("time_seconds"), bActive ? PlayWorld->GetTimeSeconds() : 0.0);
		Payload->SetBoolField(TEXT("begun_play"), bActive && PlayWorld->HasBegunPlay());

		FString WorldType;
		FString Destination;
		int32 NumClients = 1;
		FString NetMode = TEXT("standalone");
		bool bOneProcess = true;
		int32 LoginPending = 0;
		FRequestPlaySessionParams Request;
		const ULevelEditorPlaySettings* Settings = nullptr;
		if (CopyCurrentRequest(Request))
		{
			WorldType = WorldTypeToString(Request.WorldType);
			Destination = DestinationToString(Request);
			Settings = Request.EditorPlaySettings;
		}
		if (!Settings)
		{
			Settings = GetDefault<ULevelEditorPlaySettings>();
		}
		if (Settings)
		{
			EPlayNetMode PlayNetMode = PIE_Standalone;
			Settings->GetPlayNetMode(PlayNetMode);
			NetMode = PlayNetModeToString(PlayNetMode);
			Settings->GetPlayNumberOfClients(NumClients);
			Settings->GetRunUnderOneProcess(bOneProcess);
		}
		if (bSession)
		{
			const TOptional<FPlayInEditorSessionInfo> Info = GEditor->GetPlayInEditorSessionInfo();
			if (Info.IsSet())
			{
				LoginPending = Info->NumOutstandingPIELogins;
			}
		}

		FString MapPackage;
		if (bEditor)
		{
			FString WorldError;
			if (const UWorld* EditorWorld = FUnrealMCPUtils::GetEditorWorld(WorldError))
			{
				const UPackage* Package = EditorWorld->PersistentLevel ? EditorWorld->PersistentLevel->GetOutermost() : nullptr;
				MapPackage = Package ? Package->GetName() : FString();
			}
		}

		Payload->SetStringField(TEXT("world_type"), WorldType);
		Payload->SetStringField(TEXT("destination"), Destination);
		Payload->SetStringField(TEXT("map"), MapPackage);
		Payload->SetStringField(TEXT("net_mode"), NetMode);
		Payload->SetNumberField(TEXT("num_clients"), NumClients);
		Payload->SetBoolField(TEXT("one_process"), bOneProcess);
		Payload->SetNumberField(TEXT("login_pending"), LoginPending);

		TArray<TSharedPtr<FJsonValue>> Worlds;
		if (GEngine)
		{
			const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
			for (int32 Index = 0; Index < Contexts.Num(); ++Index)
			{
				const FWorldContext& Context = Contexts[Index];
				UWorld* World = Context.World();
				if (World && World->IsPlayInEditor())
				{
					Worlds.Add(MakeShareable(new FJsonValueObject(WorldToJson(Context, PlayWorld))));
				}
			}
		}
		Payload->SetArrayField(TEXT("worlds"), Worlds);
		return Payload;
	}

extern const int32 DefaultActorLimit = 50;

extern const int32 MaxActorLimit = 500;

int32 InstanceOf(const UWorld* World){
		return FUnrealMCPUtils::PieInstanceOf(World);
	}

void SetInstance(const TSharedPtr<FJsonObject>& Json, int32 Instance){
		if (Json.IsValid() && Instance != INDEX_NONE)
		{
			Json->SetNumberField(TEXT("pie_instance"), Instance);
		}
	}

FUnrealMCPResult ResolvePlayWorld(const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutInstance){
		// Shared with the gas namespace; the definition lives in UnrealMCPUtilsLevel.inl.
		return FUnrealMCPUtils::ResolvePlayWorld(Params, OutWorld, OutInstance);
	}

FUnrealMCPResult ReadPlayerIndex(const TSharedPtr<FJsonObject>& Params, int32& OutIndex){
		bool bPresent = false;
		OutIndex = 0;
		FString Error;
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("player_index"), bPresent, OutIndex, Error))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("player_index"));
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error, Details);
		}
		if (OutIndex < 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("player_index"));
			Details->SetNumberField(TEXT("got"), OutIndex);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("player_index must be >= 0"), Details);
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

TSharedPtr<FJsonObject> ActorToJson(
		const AActor* Actor, const FUnrealMCPJsonFieldSet* Fields){
	return FUnrealMCPUtils::ActorToJson(Actor, Fields, true);
}

const TArray<FString>& ActorFieldNames(){
	static const TArray<FString> Names = []()
	{
		TArray<FString> Result = FUnrealMCPUtils::ActorFieldNames();
		Result.Insert(TEXT("editor_name"), 1);
		return Result;
	}();
	return Names;
}

TSharedPtr<FJsonObject> ComponentToJson(const AActor* Actor, const UActorComponent* Component){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const USceneComponent* SceneComponent = Cast<USceneComponent>(Component);
		const USceneComponent* ParentComponent = SceneComponent ? SceneComponent->GetAttachParent() : nullptr;
		const bool bSameOwner = ParentComponent && Actor && ParentComponent->GetOwner() == Actor;
		Json->SetStringField(TEXT("name"), Component ? Component->GetName() : FString());
		Json->SetStringField(TEXT("class"), Component && Component->GetClass() ? Component->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("parent"), bSameOwner ? ParentComponent->GetName() : FString());
		Json->SetBoolField(TEXT("is_root"), Actor && Component && Actor->GetRootComponent() == Component);
		Json->SetBoolField(TEXT("is_scene"), SceneComponent != nullptr);
		return Json;
	}

TSharedPtr<FJsonObject> ObjectSummary(const UObject* Object){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Object ? Object->GetName() : FString());
		Json->SetStringField(TEXT("class"), Object && Object->GetClass() ? Object->GetClass()->GetPathName() : FString());
		return Json;
	}

UObject* ResolveTarget(UWorld* World, const TSharedPtr<FJsonObject>& Params, AActor*& OutActor, FString& OutCode, FString& OutError){
		OutActor = FUnrealMCPUtils::FindActorByIdentity(
			World,
			FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
			FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
			OutCode,
			OutError);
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

void SortedComponents(AActor* Actor, TArray<UActorComponent*>& OutComponents){
		OutComponents.Reset();
		if (!Actor)
		{
			return;
		}
		Actor->GetComponents(OutComponents);
		OutComponents.Sort(
			[](const UActorComponent& A, const UActorComponent& B)
			{
				return A.GetName().Compare(B.GetName()) < 0;
			});
	}

UActorComponent* ResolveComponentFilter(
		AActor* Actor, const FString& Filter, FString& OutCode, FString& OutError){
		if (Filter.IsEmpty())
		{
			return nullptr;
		}
		TArray<UActorComponent*> Components;
		SortedComponents(Actor, Components);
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

UPrimitiveComponent* FindPrimitive(
		AActor* Actor, const FString& ComponentName, FString& OutError){
		if (!ComponentName.IsEmpty())
		{
			UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, OutError);
			UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
			if (!Primitive && Component)
			{
				OutError = TEXT("The component is not a primitive");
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

ACameraActor* FindSpawnedCamera(UWorld* World){
		if (!World)
		{
			return nullptr;
		}
		if (ACameraActor* Camera = FocusCamera.Get())
		{
			if (Camera->GetWorld() == World && IsValid(Camera))
			{
				return Camera;
			}
		}
		return nullptr;
	}

const TCHAR* WidgetVisibilityName(ESlateVisibility Visibility){
		switch (Visibility)
		{
		case ESlateVisibility::Visible:
			return TEXT("visible");
		case ESlateVisibility::Collapsed:
			return TEXT("collapsed");
		case ESlateVisibility::Hidden:
			return TEXT("hidden");
		case ESlateVisibility::HitTestInvisible:
			return TEXT("hit_test_invisible");
		case ESlateVisibility::SelfHitTestInvisible:
			return TEXT("self_hit_test_invisible");
		default:
			return TEXT("unknown");
		}
	}

void CollectPlayWidgets(UWorld* World, int32 MaxWidgets, TArray<UUserWidget*>& OutWidgets, bool& bOutTruncated){
		bOutTruncated = false;
		for (TObjectIterator<UUserWidget> It; It; ++It)
		{
			UUserWidget* Widget = *It;
			if (!Widget || Widget->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				continue;
			}
			if (!World || Widget->GetWorld() != World)
			{
				continue;
			}
			if (OutWidgets.Num() >= MaxWidgets)
			{
				bOutTruncated = true;
				break;
			}
			OutWidgets.Add(Widget);
		}
		OutWidgets.Sort([](const UUserWidget& Left, const UUserWidget& Right)
		{
			return Left.GetFName().LexicalLess(Right.GetFName());
		});
	}

const TCHAR* SlateVisibilityName(EVisibility Visibility){
		if (Visibility == EVisibility::Visible)
		{
			return TEXT("visible");
		}
		if (Visibility == EVisibility::Collapsed)
		{
			return TEXT("collapsed");
		}
		if (Visibility == EVisibility::Hidden)
		{
			return TEXT("hidden");
		}
		if (Visibility == EVisibility::HitTestInvisible)
		{
			return TEXT("hit_test_invisible");
		}
		if (Visibility == EVisibility::SelfHitTestInvisible)
		{
			return TEXT("self_hit_test_invisible");
		}
		return TEXT("unknown");
	}

bool GetViewportSlateWidget(UWorld* World, TSharedPtr<SViewport>& OutWidget, FGeometry& OutGeometry){
		UGameViewportClient* ViewportClient = World ? World->GetGameViewport() : nullptr;
		if (!ViewportClient)
		{
			return false;
		}
		OutWidget = ViewportClient->GetGameViewportWidget();
		if (!OutWidget.IsValid())
		{
			return false;
		}
		OutGeometry = OutWidget->GetCachedGeometry();
		const FVector2D LocalSize = OutGeometry.GetLocalSize();
		return LocalSize.X > 0.0 && LocalSize.Y > 0.0;
	}

bool GetViewportSize(UWorld* World, FVector2D& OutSize){
		TSharedPtr<SViewport> ViewportWidget;
		FGeometry ViewportGeometry;
		if (!GetViewportSlateWidget(World, ViewportWidget, ViewportGeometry))
		{
			return false;
		}
		OutSize = ViewportGeometry.GetLocalSize();
		return true;
	}

bool ResolvePlayerController(
		UWorld* World,
		const TSharedPtr<FJsonObject>& Params,
		APlayerController*& OutController,
		FString& OutError){
		const int32 PlayerIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("player_index"), 0);
		OutController = UGameplayStatics::GetPlayerController(World, PlayerIndex);
		if (!OutController)
		{
			OutError = FString::Printf(TEXT("No player controller for player_index %d"), PlayerIndex);
			return false;
		}
		return true;
	}

void CollectSlateWidgetMap(
		UWorld* World,
		int32 MaxWidgets,
		TMap<const SWidget*, UWidget*>& OutMap){
		TArray<UUserWidget*> Widgets;
		bool bScanTruncated = false;
		CollectPlayWidgets(World, MaxWidgets, Widgets, bScanTruncated);
		for (UUserWidget* UserWidget : Widgets)
		{
			if (!UserWidget || !UserWidget->WidgetTree)
			{
				continue;
			}
			UserWidget->WidgetTree->ForEachWidgetAndDescendants([&OutMap](UWidget* Widget)
			{
				if (!Widget)
				{
					return;
				}
				const TSharedPtr<SWidget> Cached = Widget->GetCachedWidget();
				if (Cached.IsValid())
				{
					OutMap.Add(Cached.Get(), Widget);
				}
			});
		}
	}

TSharedPtr<FJsonObject> SlateWidgetRow(
		const SWidget& SlateWidget,
		const TMap<const SWidget*, UWidget*>& Map){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		const UWidget* const* Found = Map.Find(&SlateWidget);
		if (Found && *Found)
		{
			const UWidget* Widget = *Found;
			const FString ClassName = Widget->GetClass() ? Widget->GetClass()->GetName() : FString();
			const FString ControlKind = ControlKindName(Widget);
			Row->SetStringField(TEXT("kind"), TEXT("umg"));
			Row->SetStringField(TEXT("name"), Widget->GetName());
			Row->SetStringField(TEXT("class"), ClassName);
			Row->SetStringField(TEXT("path"), Widget->GetPathName());
			Row->SetStringField(TEXT("visibility"), WidgetVisibilityName(Widget->GetVisibility()));
			Row->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
			Row->SetStringField(TEXT("control_kind"), ControlKind);
			Row->SetBoolField(
				TEXT("hit_testable"),
				Widget->GetIsEnabled()
					&& Widget->GetVisibility() != ESlateVisibility::Collapsed
					&& Widget->GetVisibility() != ESlateVisibility::Hidden);
			Row->SetBoolField(
				TEXT("interactive"),
				ControlKind == TEXT("button") || ControlKind == TEXT("checkbox")
					|| ControlKind == TEXT("slider") || ControlKind == TEXT("combobox")
					|| ControlKind == TEXT("spinbox") || ControlKind == TEXT("editabletext")
					|| ControlKind == TEXT("multiline") || ControlKind == TEXT("multiline_text")
					|| ControlKind == TEXT("listview") || ControlKind == TEXT("treeview")
					|| ControlKind == TEXT("scrollbox") || ControlKind == TEXT("switcher")
					|| ControlKind == TEXT("input_key_selector")
					|| ControlKind == TEXT("expandable_area")
					|| ControlKind == TEXT("menu_anchor")
					|| ClassName.Contains(TEXT("Button")));
			return Row;
		}
		const FString TypeName = SlateWidget.GetTypeAsString();
		Row->SetStringField(TEXT("kind"), TEXT("slate"));
		Row->SetStringField(TEXT("name"), TypeName);
		Row->SetStringField(TEXT("class"), TypeName);
		Row->SetStringField(TEXT("visibility"), SlateVisibilityName(SlateWidget.GetVisibility()));
		Row->SetBoolField(TEXT("is_enabled"), SlateWidget.IsEnabled());
		Row->SetStringField(TEXT("control_kind"), TEXT("slate"));
		Row->SetBoolField(TEXT("hit_testable"), SlateWidget.IsEnabled());
		Row->SetBoolField(TEXT("interactive"), TypeName.Contains(TEXT("Button")));
		return Row;
	}

bool FindPlayWidget(
		UWorld* World,
		const FString& Name,
		UUserWidget*& OutWidget,
		FUnrealMCPResult& OutError){
		TArray<UUserWidget*> Widgets;
		bool bScanTruncated = false;
		CollectPlayWidgets(World, 2000, Widgets, bScanTruncated);
		for (UUserWidget* Candidate : Widgets)
		{
			if (Candidate->GetName() == Name)
			{
				OutWidget = Candidate;
				return true;
			}
		}
		for (UUserWidget* Candidate : Widgets)
		{
			if (Candidate->GetPathName() == Name)
			{
				OutWidget = Candidate;
				return true;
			}
		}
		TArray<FString> Candidates;
		for (const UUserWidget* Candidate : Widgets)
		{
			Candidates.Add(Candidate->GetName());
		}
		OutError = FUnrealMCPResult::Error(
			TEXT("WidgetNotFound"),
			FString::Printf(TEXT("No play-world widget named '%s'"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("widget"), Name, FUnrealMCPUtils::SuggestNameMatches(Candidates, Name, 5)));
		return false;
	}

void CollectButtons(UWidget* Root, int32 MaxButtons, TArray<UWidget*>& OutButtons){
		if (!Root || OutButtons.Num() >= MaxButtons)
		{
			return;
		}
		const FString Kind = _WidgetCaps::ControlKindFor(Root);
		if (Kind == TEXT("button") || Kind == TEXT("common_button"))
		{
			OutButtons.Add(Root);
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Root))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				CollectButtons(Panel->GetChildAt(Index), MaxButtons, OutButtons);
			}
		}
		if (UUserWidget* Nested = Cast<UUserWidget>(Root))
		{
			if (Nested->WidgetTree && Nested->WidgetTree->RootWidget && Nested->WidgetTree->RootWidget != Root)
			{
				CollectButtons(Nested->WidgetTree->RootWidget, MaxButtons, OutButtons);
			}
		}
	}

FString ControlKindName(const UWidget* Widget){
		return _WidgetCaps::ControlKindFor(Widget);
	}

bool ControlMatches(const UWidget* Widget, const FString& Kind){
		if (!Widget)
		{
			return false;
		}
		if (Kind == TEXT("any"))
		{
			return true;
		}
		if (Kind == TEXT("listview"))
		{
			return Cast<UListView>(Widget) != nullptr;
		}
		if (Kind == TEXT("treeview"))
		{
			return Cast<UTreeView>(Widget) != nullptr;
		}
		if (Kind == TEXT("common_switcher"))
		{
			const UClass* WidgetClass = Widget->GetClass();
			return WidgetClass
				&& (WidgetClass->IsChildOf(UCommonAnimatedSwitcher::StaticClass())
					|| WidgetClass->IsChildOf(UCommonVisibilitySwitcher::StaticClass()));
		}
		const FString Actual = ControlKindName(Widget);
		if (Kind == TEXT("auto"))
		{
			return Actual == TEXT("button") || Actual == TEXT("checkbox")
				|| Actual == TEXT("slider") || Actual == TEXT("common_button")
				|| Cast<UListView>(Widget) != nullptr;
		}
		return Actual == Kind;
	}

void CollectControls(
		UWidget* Root, const FString& Kind, int32 MaxControls, TArray<UWidget*>& OutControls){
		if (!Root || OutControls.Num() >= MaxControls)
		{
			return;
		}
		if (ControlMatches(Root, Kind))
		{
			OutControls.Add(Root);
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Root))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				CollectControls(Panel->GetChildAt(Index), Kind, MaxControls, OutControls);
			}
		}
		if (UUserWidget* Nested = Cast<UUserWidget>(Root))
		{
			if (Nested->WidgetTree && Nested->WidgetTree->RootWidget && Nested->WidgetTree->RootWidget != Root)
			{
				CollectControls(
					Nested->WidgetTree->RootWidget, Kind, MaxControls, OutControls);
			}
		}
	}

TSharedPtr<FJsonObject> BrushToJson(const FSlateBrush& Brush){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		FString DrawAs = TEXT("none");
		switch (Brush.DrawAs)
		{
		case ESlateBrushDrawType::Image: DrawAs = TEXT("image"); break;
		case ESlateBrushDrawType::Box: DrawAs = TEXT("box"); break;
		case ESlateBrushDrawType::Border: DrawAs = TEXT("border"); break;
		default: break;
		}
		Json->SetStringField(TEXT("draw_as"), DrawAs);
		UObject* Resource = Brush.GetResourceObject();
		Json->SetStringField(TEXT("resource"), Resource ? Resource->GetPathName() : FString());
		Json->SetStringField(
			TEXT("resource_class"), Resource && Resource->GetClass() ? Resource->GetClass()->GetName() : FString());
		const FLinearColor Tint = Brush.TintColor.GetSpecifiedColor();
		TSharedPtr<FJsonObject> TintJson = MakeShared<FJsonObject>();
		TintJson->SetNumberField(TEXT("r"), Tint.R);
		TintJson->SetNumberField(TEXT("g"), Tint.G);
		TintJson->SetNumberField(TEXT("b"), Tint.B);
		TintJson->SetNumberField(TEXT("a"), Tint.A);
		Json->SetObjectField(TEXT("tint"), TintJson);
		TSharedPtr<FJsonObject> SizeJson = MakeShared<FJsonObject>();
		SizeJson->SetNumberField(TEXT("x"), Brush.ImageSize.X);
		SizeJson->SetNumberField(TEXT("y"), Brush.ImageSize.Y);
		Json->SetObjectField(TEXT("image_size"), SizeJson);
		TSharedPtr<FJsonObject> MarginJson = MakeShared<FJsonObject>();
		MarginJson->SetNumberField(TEXT("left"), Brush.Margin.Left);
		MarginJson->SetNumberField(TEXT("top"), Brush.Margin.Top);
		MarginJson->SetNumberField(TEXT("right"), Brush.Margin.Right);
		MarginJson->SetNumberField(TEXT("bottom"), Brush.Margin.Bottom);
		Json->SetObjectField(TEXT("margin"), MarginJson);
		return Json;
	}

TSharedPtr<FJsonObject> ControlToJson(UWidget* Widget, int32 Index){
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (!Widget)
		{
			return Row;
		}
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetStringField(TEXT("name"), Widget->GetName());
		Row->SetStringField(
			TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
		Row->SetStringField(TEXT("kind"), ControlKindName(Widget));
		Row->SetStringField(TEXT("visibility"), WidgetVisibilityName(Widget->GetVisibility()));
		Row->SetBoolField(TEXT("is_enabled"), Widget->GetIsEnabled());
		Row->SetNumberField(TEXT("render_opacity"), Widget->GetRenderOpacity());
		if (const UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
		{
			Row->SetStringField(TEXT("text"), TextBlock->GetText().ToString());
		}
		else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
		{
			Row->SetStringField(TEXT("text"), RichText->GetText().ToString());
			UDataTable* StyleSet = nullptr;
			if (FObjectProperty* Property = FindFProperty<FObjectProperty>(
					URichTextBlock::StaticClass(), TEXT("TextStyleSet")))
			{
				StyleSet = Cast<UDataTable>(Property->GetPropertyValue_InContainer(RichText));
			}
			Row->SetStringField(
				TEXT("text_style_set"), StyleSet ? StyleSet->GetPathName() : FString());
		}
		else if (const UEditableText* EditableText = Cast<UEditableText>(Widget))
		{
			Row->SetStringField(TEXT("text"), EditableText->GetText().ToString());
			Row->SetStringField(TEXT("hint"), EditableText->HintText.ToString());
		}
		else if (const UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Widget))
		{
			Row->SetStringField(TEXT("text"), EditableBox->GetText().ToString());
			Row->SetStringField(TEXT("hint"), EditableBox->HintText.ToString());
		}
		else if (const UMultiLineEditableTextBox* MultiLine = Cast<UMultiLineEditableTextBox>(Widget))
		{
			Row->SetStringField(TEXT("text"), MultiLine->GetText().ToString());
			Row->SetStringField(TEXT("hint"), MultiLine->GetHintText().ToString());
		}
		else if (const UMultiLineEditableText* MultiLineText = Cast<UMultiLineEditableText>(Widget))
		{
			Row->SetStringField(TEXT("text"), MultiLineText->GetText().ToString());
			Row->SetStringField(TEXT("hint"), MultiLineText->GetHintText().ToString());
		}
		else if (const USpinBox* SpinBox = Cast<USpinBox>(Widget))
		{
			Row->SetNumberField(TEXT("value"), SpinBox->GetValue());
			Row->SetNumberField(TEXT("min_value"), SpinBox->GetMinValue());
			Row->SetNumberField(TEXT("max_value"), SpinBox->GetMaxValue());
			Row->SetNumberField(TEXT("min_slider_value"), SpinBox->GetMinSliderValue());
			Row->SetNumberField(TEXT("max_slider_value"), SpinBox->GetMaxSliderValue());
			Row->SetNumberField(TEXT("delta"), SpinBox->GetDelta());
		}
		else if (const UComboBoxString* Combo = Cast<UComboBoxString>(Widget))
		{
			Row->SetStringField(TEXT("selected_option"), Combo->GetSelectedOption());
			Row->SetNumberField(TEXT("option_count"), Combo->GetOptionCount());
			Row->SetBoolField(TEXT("is_open"), Combo->IsOpen());
			TArray<TSharedPtr<FJsonValue>> Options;
			for (int32 OptionIndex = 0;
				OptionIndex < Combo->GetOptionCount() && OptionIndex < 100;
				++OptionIndex)
			{
				Options.Add(MakeShared<FJsonValueString>(Combo->GetOptionAtIndex(OptionIndex)));
			}
			Row->SetArrayField(TEXT("options"), Options);
			Row->SetBoolField(TEXT("options_truncated"), Combo->GetOptionCount() > Options.Num());
		}
		else if (const UInputKeySelector* KeySelector = Cast<UInputKeySelector>(Widget))
		{
			TSharedPtr<FJsonObject> SelectedKey = MakeShared<FJsonObject>();
			SelectedKey->SetStringField(
				TEXT("key"), KeySelector->SelectedKey.Key.GetFName().ToString());
			SelectedKey->SetBoolField(TEXT("ctrl"), KeySelector->SelectedKey.bCtrl);
			SelectedKey->SetBoolField(TEXT("shift"), KeySelector->SelectedKey.bShift);
			SelectedKey->SetBoolField(TEXT("alt"), KeySelector->SelectedKey.bAlt);
			SelectedKey->SetBoolField(TEXT("cmd"), KeySelector->SelectedKey.bCmd);
			Row->SetObjectField(TEXT("selected_key"), SelectedKey);
		}
		else if (const UExpandableArea* Area = Cast<UExpandableArea>(Widget))
		{
			Row->SetBoolField(TEXT("is_expanded"), Area->GetIsExpanded());
		}
		else if (const UMenuAnchor* Anchor = Cast<UMenuAnchor>(Widget))
		{
			Row->SetBoolField(TEXT("is_open"), Anchor->IsOpen());
			Row->SetStringField(
				TEXT("menu_class"),
				Anchor->MenuClass ? Anchor->MenuClass->GetPathName() : FString());
			if (const UEnum* PlacementEnum = StaticEnum<EMenuPlacement>())
			{
				Row->SetStringField(
					TEXT("placement"),
					PlacementEnum->GetNameStringByValue(static_cast<int64>(Anchor->Placement.GetValue())));
			}
			if (Anchor->MenuClass)
			{
				Row->SetStringField(TEXT("popup_addressing"), TEXT("menu_class"));
				TArray<UUserWidget*> PlayWidgets;
				bool bTruncated = false;
				_PieHandler::CollectPlayWidgets(Widget->GetWorld(), 300, PlayWidgets, bTruncated);
				TArray<TSharedPtr<FJsonValue>> PopupWidgets;
				int32 PopupTotal = 0;
				for (UUserWidget* Candidate : PlayWidgets)
				{
					if (!Candidate || !Candidate->IsA(Anchor->MenuClass))
					{
						continue;
					}
					++PopupTotal;
					if (PopupWidgets.Num() >= 10)
					{
						continue;
					}
					TSharedPtr<FJsonObject> Popup = MakeShared<FJsonObject>();
					Popup->SetStringField(TEXT("name"), Candidate->GetName());
					Popup->SetStringField(
						TEXT("class"),
						Candidate->GetClass() ? Candidate->GetClass()->GetName() : FString());
					Popup->SetBoolField(TEXT("in_viewport"), Candidate->IsInViewport());
					Popup->SetStringField(
						TEXT("visibility"),
						_PieHandler::WidgetVisibilityName(Candidate->GetVisibility()));
					PopupWidgets.Add(MakeShareable(new FJsonValueObject(Popup)));
				}
				Row->SetArrayField(TEXT("popup_widgets"), PopupWidgets);
				Row->SetNumberField(TEXT("popup_widgets_total"), PopupTotal);
				Row->SetBoolField(TEXT("popup_widgets_truncated"), PopupTotal > PopupWidgets.Num());
			}
			else
			{
				Row->SetStringField(
					TEXT("popup_addressing"),
					Anchor->OnGetUserMenuContentEvent.IsBound() ? TEXT("delegate") : TEXT("unsupported"));
			}
		}
		else if (const UBackgroundBlur* Blur = Cast<UBackgroundBlur>(Widget))
		{
			Row->SetNumberField(TEXT("blur_strength"), Blur->BlurStrength);
		}
		else if (const UThrobber* Throbber = Cast<UThrobber>(Widget))
		{
			Row->SetNumberField(TEXT("number_of_pieces"), Throbber->NumberOfPieces);
		}
		else if (const UDynamicEntryBox* EntryBox = Cast<UDynamicEntryBox>(Widget))
		{
			Row->SetNumberField(TEXT("num_entries"), EntryBox->GetNumEntries());
			Row->SetStringField(
				TEXT("entry_widget_class"),
				EntryBox->GetEntryWidgetClass()
					? EntryBox->GetEntryWidgetClass()->GetPathName()
					: FString());
		}
		else if (const UScrollBox* Scroll = Cast<UScrollBox>(Widget))
		{
			Row->SetNumberField(TEXT("scroll_offset"), Scroll->GetScrollOffset());
			Row->SetNumberField(TEXT("scroll_offset_of_end"), Scroll->GetScrollOffsetOfEnd());
			Row->SetStringField(
				TEXT("scroll_bar_visibility"),
				_PieHandler::WidgetVisibilityName(Scroll->ScrollBarVisibility));
			Row->SetBoolField(TEXT("always_show_scrollbar"), Scroll->AlwaysShowScrollbar);
			Row->SetNumberField(TEXT("scrollbar_thickness"), Scroll->ScrollbarThickness.X);
		}
		else if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Widget))
		{
			Row->SetNumberField(TEXT("active_index"), Switcher->GetActiveWidgetIndex());
			Row->SetNumberField(TEXT("widget_count"), Switcher->GetNumWidgets());
			const UWidget* Active = Switcher->GetActiveWidget();
			Row->SetStringField(TEXT("active_widget"), Active ? Active->GetName() : FString());
			TArray<TSharedPtr<FJsonValue>> Pages;
			for (int32 PageIndex = 0;
				PageIndex < Switcher->GetNumWidgets() && PageIndex < 20;
				++PageIndex)
			{
				const UWidget* Page = Switcher->GetWidgetAtIndex(PageIndex);
				Pages.Add(MakeShared<FJsonValueString>(Page ? Page->GetName() : FString()));
			}
			Row->SetArrayField(TEXT("pages"), Pages);
			Row->SetBoolField(TEXT("pages_truncated"), Switcher->GetNumWidgets() > Pages.Num());
		}
		else if (const UCheckBox* CheckBox = Cast<UCheckBox>(Widget))
		{
			Row->SetBoolField(TEXT("checked"), CheckBox->IsChecked());
		}
		else if (const USlider* Slider = Cast<USlider>(Widget))
		{
			Row->SetNumberField(TEXT("value"), Slider->GetValue());
			Row->SetNumberField(TEXT("min_value"), Slider->MinValue);
			Row->SetNumberField(TEXT("max_value"), Slider->MaxValue);
		}
		else if (const UProgressBar* Progress = Cast<UProgressBar>(Widget))
		{
			Row->SetNumberField(TEXT("percent"), Progress->Percent);
		}
		else if (const UListView* List = Cast<UListView>(Widget))
		{
			Row->SetNumberField(TEXT("num_items"), List->GetNumItems());
			const UObject* Selected = List->GetSelectedItem();
			Row->SetStringField(TEXT("selected_item"), Selected ? Selected->GetName() : FString());
			Row->SetNumberField(
				TEXT("selected_index"), Selected ? List->GetListItems().IndexOfByKey(Selected) : -1);
		}
		else if (const UImage* Image = Cast<UImage>(Widget))
		{
			Row->SetObjectField(TEXT("image"), BrushToJson(Image->Brush));
		}
		else if (const UBorder* Border = Cast<UBorder>(Widget))
		{
			Row->SetObjectField(TEXT("border"), BrushToJson(Border->Background));
			TSharedPtr<FJsonObject> BorderPadding = MakeShared<FJsonObject>();
			BorderPadding->SetNumberField(TEXT("left"), Border->Padding.Left);
			BorderPadding->SetNumberField(TEXT("top"), Border->Padding.Top);
			BorderPadding->SetNumberField(TEXT("right"), Border->Padding.Right);
			BorderPadding->SetNumberField(TEXT("bottom"), Border->Padding.Bottom);
			Row->SetObjectField(TEXT("padding"), BorderPadding);
		}
		else if (const USizeBox* Size = Cast<USizeBox>(Widget))
		{
			Row->SetNumberField(TEXT("width_override"), Size->WidthOverride);
			Row->SetNumberField(TEXT("height_override"), Size->HeightOverride);
			Row->SetNumberField(TEXT("min_desired_width"), Size->MinDesiredWidth);
			Row->SetNumberField(TEXT("min_desired_height"), Size->MinDesiredHeight);
		}
		else if (const UScaleBox* Scale = Cast<UScaleBox>(Widget))
		{
			Row->SetNumberField(TEXT("user_specified_scale"), Scale->UserSpecifiedScale);
			Row->SetBoolField(TEXT("ignore_inherited_scale"), Scale->IgnoreInheritedScale);
		}
		else if (const USafeZone* Safe = Cast<USafeZone>(Widget))
		{
			Row->SetBoolField(TEXT("pad_left"), Safe->PadLeft);
			Row->SetBoolField(TEXT("pad_right"), Safe->PadRight);
			Row->SetBoolField(TEXT("pad_top"), Safe->PadTop);
			Row->SetBoolField(TEXT("pad_bottom"), Safe->PadBottom);
		}
		else if (const URetainerBox* Retainer = Cast<URetainerBox>(Widget))
		{
			TSharedPtr<FJsonValue> PhaseValue;
			FString PhaseError;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Retainer, TEXT("Phase"), PhaseValue, PhaseError) && PhaseValue.IsValid())
			{
				Row->SetNumberField(TEXT("phase"), PhaseValue->AsNumber());
			}
			TSharedPtr<FJsonValue> CountValue;
			if (FUnrealMCPUtils::EditablePropertyToJson(
					Retainer, TEXT("PhaseCount"), CountValue, PhaseError) && CountValue.IsValid())
			{
				Row->SetNumberField(TEXT("phase_count"), CountValue->AsNumber());
			}
		}
		else if (const UInvalidationBox* Invalidation = Cast<UInvalidationBox>(Widget))
		{
			Row->SetBoolField(TEXT("can_cache"), Invalidation->GetCanCache());
		}
		else if (const UCircularThrobber* Circular = Cast<UCircularThrobber>(Widget))
		{
			Row->SetNumberField(TEXT("number_of_pieces"), Circular->NumberOfPieces);
			Row->SetNumberField(TEXT("period"), Circular->Period);
			Row->SetNumberField(TEXT("radius"), Circular->Radius);
		}
		else if (const UViewport* Viewport = Cast<UViewport>(Widget))
		{
			Row->SetBoolField(TEXT("experimental"), true);
			Row->SetBoolField(TEXT("has_world"), Viewport->GetViewportWorld() != nullptr);
		}
		else if (Cast<UNativeWidgetHost>(Widget))
		{
			Row->SetStringField(TEXT("content_type"), TEXT("slate_widget"));
			Row->SetStringField(
				TEXT("unsupported_reason"),
				TEXT("NativeWidgetHost content is a TSharedRef<SWidget> and cannot be built from JSON."));
		}
		AppendCommonUiControlJson(const_cast<UWidget*>(Widget), Row);
		return Row;
	}

bool WidgetGeometryToViewport(
		UWorld* World,
		const FGeometry& WidgetGeometry,
		FVector2D& OutCenter,
		FVector2D& OutSize,
		bool& bOutOnScreen){
		TSharedPtr<SViewport> ViewportWidget;
		FGeometry ViewportGeometry;
		if (!GetViewportSlateWidget(World, ViewportWidget, ViewportGeometry))
		{
			return false;
		}
		const FVector2D AbsoluteCenter = WidgetGeometry.GetAbsolutePositionAtCoordinates(FVector2D(0.5f, 0.5f));
		OutCenter = ViewportGeometry.AbsoluteToLocal(AbsoluteCenter);
		OutSize = WidgetGeometry.GetLocalSize();
		const FVector2D ViewportSize = ViewportGeometry.GetLocalSize();
		bOutOnScreen = OutCenter.X >= 0.0 && OutCenter.Y >= 0.0 &&
			OutCenter.X <= ViewportSize.X && OutCenter.Y <= ViewportSize.Y;
		return true;
	}

bool LocatePointerPath(
		UWorld* World,
		const FVector2D& ViewportPos,
		int32 UserIndex,
		FWidgetPath& OutPath,
		FVector2D& OutSlatePos,
		FString& OutError){
		TSharedPtr<SViewport> ViewportWidget;
		FGeometry ViewportGeometry;
		if (!GetViewportSlateWidget(World, ViewportWidget, ViewportGeometry))
		{
			OutError = TEXT("Game viewport Slate widget is unavailable");
			return false;
		}
		const FVector2D ViewportSize = ViewportGeometry.GetLocalSize();
		if (ViewportPos.X < 0.0 || ViewportPos.Y < 0.0 || ViewportPos.X > ViewportSize.X || ViewportPos.Y > ViewportSize.Y)
		{
			OutError = FString::Printf(
				TEXT("(%.1f, %.1f) is outside the %.0fx%.0f viewport"),
				ViewportPos.X, ViewportPos.Y, ViewportSize.X, ViewportSize.Y);
			return false;
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSharedPtr<SWindow> Window = Slate.FindWidgetWindow(ViewportWidget.ToSharedRef());
		if (!Window.IsValid())
		{
			OutError = TEXT("Game viewport window was not found");
			return false;
		}
		OutSlatePos = ViewportGeometry.LocalToAbsolute(ViewportPos);
		// LocateWidgetInWindow is protected in 4.27; routing through LocateWindowUnderMouse with only
		// the game window keeps the hit-test independent of where the platform cursor happens to be.
		TArray<TSharedRef<SWindow>> Windows;
		Windows.Add(Window.ToSharedRef());
		OutPath = Slate.LocateWindowUnderMouse(OutSlatePos, Windows, false, UserIndex);
		if (OutPath.Widgets.Num() == 0)
		{
			OutError = FString::Printf(TEXT("No widget under (%.1f, %.1f)"), ViewportPos.X, ViewportPos.Y);
			return false;
		}
		return true;
	}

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
		bool& bOutHandled){
		FSlateApplication& Slate = FSlateApplication::Get();
		if (bTouch)
		{
			// Gameplay that binds InputTouch needs touch events, and Slate only converts mouse to touch on
			// machines with a digitizer, so touch input needs its own event. It is routed with
			// an explicit path because FSlateApplication::OnTouchStarted resolves the widget
			// path from the OS cursor instead of the injected position.
			if (Type == TEXT("down"))
			{
				const FPointerEvent TouchEvent(UserIndex, TouchIndex, SlatePos, SlatePos, 1.0f, true);
				bOutHandled = Slate.RoutePointerDownEvent(Path, TouchEvent).IsEventHandled();
			}
			else if (Type == TEXT("move"))
			{
				const FPointerEvent TouchEvent(UserIndex, TouchIndex, SlatePos, SlatePos, 1.0f, bTouchPressed);
				bOutHandled = Slate.RoutePointerMoveEvent(Path, TouchEvent, false);
			}
			else if (Type == TEXT("up"))
			{
				const FPointerEvent TouchEvent(UserIndex, TouchIndex, SlatePos, SlatePos, 0.0f, false);
				bOutHandled = Slate.RoutePointerUpEvent(Path, TouchEvent).IsEventHandled();
			}
			return bOutHandled;
		}
		const FPointerEvent Event(UserIndex, 0, SlatePos, SlatePos, PressedButtons, EffectingButton, 0.0f, FModifierKeysState());
		if (Type == TEXT("move"))
		{
			Slate.SetCursorPos(SlatePos);
			bOutHandled = Slate.RoutePointerMoveEvent(Path, Event, false);
			return true;
		}
		if (Type == TEXT("down"))
		{
			bOutHandled = Slate.RoutePointerDownEvent(Path, Event).IsEventHandled();
			return true;
		}
		if (Type == TEXT("up"))
		{
			bOutHandled = Slate.RoutePointerUpEvent(Path, Event).IsEventHandled();
			return true;
		}
		return false;
	}

TMap<int32, FPieCameraSnapshot> CameraSnapshots;

ESlateVisibility VisibilityFromName(const FString& Name){
		if (Name.Equals(TEXT("collapsed"), ESearchCase::IgnoreCase))
		{
			return ESlateVisibility::Collapsed;
		}
		if (Name.Equals(TEXT("hidden"), ESearchCase::IgnoreCase))
		{
			return ESlateVisibility::Hidden;
		}
		if (Name.Equals(TEXT("hit_test_invisible"), ESearchCase::IgnoreCase))
		{
			return ESlateVisibility::HitTestInvisible;
		}
		if (Name.Equals(TEXT("self_hit_test_invisible"), ESearchCase::IgnoreCase))
		{
			return ESlateVisibility::SelfHitTestInvisible;
		}
		return ESlateVisibility::Visible;
	}

bool TryReadVector(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Field,
		const FVector& Default,
		FVector& OutValue,
		bool& bOutPresent){
		bOutPresent = false;
		OutValue = Default;
		if (!Params.IsValid() || !Params->HasField(Field))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::GetObjectParam(Params, Field);
		if (!Json.IsValid())
		{
			return false;
		}
		bOutPresent = true;
		OutValue.X = FUnrealMCPUtils::GetNumberParam(Json, TEXT("x"), Default.X);
		OutValue.Y = FUnrealMCPUtils::GetNumberParam(Json, TEXT("y"), Default.Y);
		OutValue.Z = FUnrealMCPUtils::GetNumberParam(Json, TEXT("z"), Default.Z);
		return true;
	}

bool TryReadRotator(
		const TSharedPtr<FJsonObject>& Params,
		FRotator& OutValue,
		bool& bOutPresent){
		bOutPresent = false;
		OutValue = FRotator::ZeroRotator;
		if (!Params.IsValid() || !Params->HasField(TEXT("rotation")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::GetObjectParam(Params, TEXT("rotation"));
		if (!Json.IsValid())
		{
			return false;
		}
		bOutPresent = true;
		OutValue.Pitch = FUnrealMCPUtils::GetNumberParam(Json, TEXT("pitch"), 0.0);
		OutValue.Yaw = FUnrealMCPUtils::GetNumberParam(Json, TEXT("yaw"), 0.0);
		OutValue.Roll = FUnrealMCPUtils::GetNumberParam(Json, TEXT("roll"), 0.0);
		return true;
	}

TSharedPtr<FJsonObject> CameraToJson(const APlayerController* Controller){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Controller || !Controller->PlayerCameraManager)
		{
			return Json;
		}
		const APlayerCameraManager* Camera = Controller->PlayerCameraManager;
		const FVector Location = Camera->GetCameraLocation();
		const FRotator Rotation = Camera->GetCameraRotation();
		Json->SetNumberField(TEXT("x"), Location.X);
		Json->SetNumberField(TEXT("y"), Location.Y);
		Json->SetNumberField(TEXT("z"), Location.Z);
		Json->SetNumberField(TEXT("pitch"), Rotation.Pitch);
		Json->SetNumberField(TEXT("yaw"), Rotation.Yaw);
		Json->SetNumberField(TEXT("roll"), Rotation.Roll);
		Json->SetNumberField(TEXT("fov"), Camera->GetFOVAngle());
		return Json;
	}

FString NetModeName(ENetMode Mode){
		switch (Mode)
		{
		case NM_DedicatedServer: return TEXT("dedicated_server");
		case NM_ListenServer: return TEXT("listen_server");
		case NM_Client: return TEXT("client");
		case NM_Standalone:
		default: return TEXT("standalone");
		}
	}
}

FUnrealMCPResult FUnrealMCPPieHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_status")) return HandleGetStatus(Params);
	if (Method == TEXT("start")) return HandleStart(Params);
	if (Method == TEXT("stop")) return HandleStop(Params);
	if (Method == TEXT("pause")) return HandlePause(Params);
	if (Method == TEXT("resume")) return HandleResume(Params);
	if (Method == TEXT("list_actors")) return HandleListActors(Params);
	if (Method == TEXT("search_actors_by_property")) return HandleSearchActorsByProperty(Params);
	if (Method == TEXT("get_actor")) return HandleGetActor(Params);
	if (Method == TEXT("get_property")) return HandleGetProperty(Params);
	if (Method == TEXT("list_components")) return HandleListComponents(Params);
	if (Method == TEXT("list_functions")) return HandleListFunctions(Params);
	if (Method == TEXT("call_function")) return HandleCallFunction(Params);
	if (Method == TEXT("get_player")) return HandleGetPlayer(Params);
	if (Method == TEXT("console")) return HandleConsole(Params);
	if (Method == TEXT("capture")) return HandleCapture(Params);
	if (Method == TEXT("get_selection")) return HandleGetSelection(Params);
	if (Method == TEXT("get_transform_report")) return HandleGetTransformReport(Params);
	if (Method == TEXT("get_anim_info")) return HandleGetAnimInfo(Params);
	if (Method == TEXT("set_transform")) return HandleSetTransform(Params);
	if (Method == TEXT("set_property")) return HandleSetProperty(Params);
	if (Method == TEXT("list_bones")) return HandleListBones(Params);
	if (Method == TEXT("get_bone_transform")) return HandleGetBoneTransform(Params);
	if (Method == TEXT("focus_actor")) return HandleFocusActor(Params);
	if (Method == TEXT("get_entity_info")) return HandleGetEntityInfo(Params);
	if (Method == TEXT("list_widgets")) return HandleListWidgets(Params);
	if (Method == TEXT("get_widget")) return HandleGetWidget(Params);
	if (Method == TEXT("click_widget")) return HandleClickWidget(Params);
	if (Method == TEXT("hit_test")) return HandleHitTest(Params);
	if (Method == TEXT("pointer")) return HandlePointer(Params);
	if (Method == TEXT("project")) return HandleProject(Params);
	if (Method == TEXT("input_key")) return HandleInputKey(Params);
	if (Method == TEXT("input_axis")) return HandleInputAxis(Params);
	if (Method == TEXT("get_camera")) return HandleGetCamera(Params);
	if (Method == TEXT("trace")) return HandleTrace(Params);
	if (Method == TEXT("get_movement")) return HandleGetMovement(Params);
	if (Method == TEXT("get_collision")) return HandleGetCollision(Params);
	if (Method == TEXT("list_sockets")) return HandleListSockets(Params);
	if (Method == TEXT("list_materials")) return HandleListMaterials(Params);
	if (Method == TEXT("set_camera")) return HandleSetCamera(Params);
	if (Method == TEXT("get_world_state")) return HandleGetWorldState(Params);
	if (Method == TEXT("set_widget")) return HandleSetWidget(Params);
	if (Method == TEXT("drag_widget")) return HandleDragWidget(Params);
	if (Method == TEXT("widget_animation")) return HandleWidgetAnimation(Params);
	if (Method == TEXT("spawn_actor")) return HandleSpawnActor(Params);
	if (Method == TEXT("destroy_actor")) return HandleDestroyActor(Params);
	if (Method == TEXT("destroy_actors")) return HandleDestroyActors(Params);
	if (Method == TEXT("get_object")) return HandleGetObject(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetStatus(const TSharedPtr<FJsonObject>&) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}
	return FUnrealMCPResult::Ok(_PieHandler::BuildStatus());
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleStart(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult BuildResult = _PieHandler::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	FString WorldError;
	if (!FUnrealMCPUtils::GetEditorWorld(WorldError))
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), WorldError);
	}
	if (GEditor->ShouldEndPlayMap())
	{
		return FUnrealMCPResult::Error(TEXT("SessionEnding"), TEXT("A play session is already ending"));
	}
	if (GEditor->IsPlaySessionInProgress() || GEditor->PlayWorld)
	{
		return FUnrealMCPResult::Error(TEXT("AlreadyPlaying"), TEXT("Play In Editor or Simulate In Editor is already in progress"));
	}

	const FString Mode = FUnrealMCPUtils::GetStringParam(Params, TEXT("mode"), TEXT("play")).ToLower();
	const FString Destination = FUnrealMCPUtils::GetStringParam(Params, TEXT("destination"), TEXT("viewport")).ToLower();
	const FString Spawn = FUnrealMCPUtils::GetStringParam(Params, TEXT("spawn"), TEXT("player_start")).ToLower();
	const bool bSimulate = Mode == TEXT("simulate");
	if (!bSimulate && Mode != TEXT("play"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode must be play or simulate"));
	}
	if (Destination != TEXT("viewport") && Destination != TEXT("new_window"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("destination must be viewport or new_window"));
	}
	if (Spawn != TEXT("player_start") && Spawn != TEXT("camera"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("spawn must be player_start or camera"));
	}
	if (bSimulate && Destination == TEXT("new_window"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("simulate requires destination viewport"));
	}

	const TSharedPtr<IAssetViewport> Viewport = _PieHandler::FindActiveViewport();
	if (bSimulate && !Viewport.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Simulate requires an active level viewport"));
	}
	if (!bSimulate && Spawn == TEXT("camera") && !Viewport.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("spawn camera requires an active level viewport"));
	}

	const FString GameModeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("game_mode"));
	UClass* GameModeClass = nullptr;
	if (!GameModeName.IsEmpty())
	{
		FString ClassError;
		GameModeClass = FUnrealMCPUtils::ResolveClass(GameModeName, ClassError);
		if (!GameModeClass)
		{
			return FUnrealMCPUtils::ClassNotFoundError(GameModeName, ClassError);
		}
		if (!GameModeClass->IsChildOf(AGameModeBase::StaticClass()) || GameModeClass->HasAnyClassFlags(CLASS_Abstract))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is not an instantiable GameMode"), *GameModeName));
		}
	}

	FRequestPlaySessionParams SessionParams;
	SessionParams.WorldType = bSimulate ? EPlaySessionWorldType::SimulateInEditor : EPlaySessionWorldType::PlayInEditor;
	const bool bUseViewport = bSimulate || Destination == TEXT("viewport");
	if (bUseViewport && Viewport.IsValid())
	{
		SessionParams.DestinationSlateViewport = Viewport;
	}
	if (!bSimulate && Spawn == TEXT("camera"))
	{
		const FEditorViewportClient& Client = Viewport->GetAssetViewportClient();
		SessionParams.StartLocation = Client.GetViewLocation();
		SessionParams.StartRotation = Client.GetViewRotation();
	}
	if (GameModeClass)
	{
		SessionParams.GameModeOverride = GameModeClass;
	}

	GEditor->RequestPlaySession(SessionParams);

	TSharedPtr<FJsonObject> Payload = _PieHandler::BuildStatus();
	Payload->SetBoolField(TEXT("requested"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleStop(const TSharedPtr<FJsonObject>&) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}
	if (GEditor->PlayWorld)
	{
		GEditor->RequestEndPlayMap();
	}
	else if (GEditor->IsPlaySessionRequestQueued() && !GEditor->IsPlayingSessionInEditor())
	{
		GEditor->CancelRequestPlaySession();
	}
	else if (!GEditor->IsPlaySessionInProgress() && !GEditor->ShouldEndPlayMap())
	{
		return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play session is in progress"));
	}

	_PieHandler::FocusCamera.Reset();
	_PieHandler::PreviousViewTarget.Reset();
	const double StartSeconds = FPlatformTime::Seconds();
	bool bStillPlaying = true;
	while (FPlatformTime::Seconds() - StartSeconds < 1.0)
	{
		bStillPlaying = GEditor->PlayWorld != nullptr
			|| GEditor->IsPlayingSessionInEditor()
			|| GEditor->ShouldEndPlayMap();
		if (!bStillPlaying)
		{
			break;
		}
		FPlatformProcess::Sleep(0.02f);
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::BuildStatus();
	Payload->SetBoolField(TEXT("stopped"), !bStillPlaying);
	Payload->SetBoolField(TEXT("pending"), bStillPlaying);
	Payload->SetNumberField(TEXT("waited_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandlePause(const TSharedPtr<FJsonObject>&) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}
	if (!GEditor->PlayWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play session is active"));
	}
	if (GEditor->ShouldEndPlayMap())
	{
		return FUnrealMCPResult::Error(TEXT("SessionEnding"), TEXT("A play session is already ending"));
	}
	if (!GEditor->PlayWorld->bDebugPauseExecution)
	{
		_PieHandler::SetDebugPause(true);
		if (GEditor->GetPlayInEditorSessionInfo().IsSet())
		{
			GEditor->PlaySessionPaused();
		}
	}
	TSharedPtr<FJsonObject> Payload = _PieHandler::BuildStatus();
	Payload->SetBoolField(TEXT("paused"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleResume(const TSharedPtr<FJsonObject>&) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}
	if (!GEditor->PlayWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play session is active"));
	}
	if (GEditor->ShouldEndPlayMap())
	{
		return FUnrealMCPResult::Error(TEXT("SessionEnding"), TEXT("A play session is already ending"));
	}
	if (GEditor->PlayWorld->bDebugPauseExecution)
	{
		_PieHandler::SetDebugPause(false);
		if (GEditor->GetPlayInEditorSessionInfo().IsSet())
		{
			GEditor->PlaySessionResumed();
		}
	}
	TSharedPtr<FJsonObject> Payload = _PieHandler::BuildStatus();
	Payload->SetBoolField(TEXT("paused"), GEditor->PlayWorld && GEditor->PlayWorld->bDebugPauseExecution);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString LabelFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("label"));
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = _PieHandler::DefaultActorLimit;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), _PieHandler::DefaultActorLimit, 0, _PieHandler::MaxActorLimit, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0
		? _PieHandler::MaxActorLimit
		: FMath::Clamp(RawLimit, 1, _PieHandler::MaxActorLimit);
	const TArray<FString>& ActorFields = _PieHandler::ActorFieldNames();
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
		TArray<FString> Candidates;
		for (const ULevel* Level : World->GetLevels())
		{
			if (Level && Level->GetOutermost())
			{
				Candidates.Add(Level->GetOutermost()->GetName());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("LevelNotFound"),
			LevelError,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("level"),
				LevelPath,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, LevelPath, 5)));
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
		FString(),
		MaxActors,
		Started + MaxSeconds,
		Matched,
		Scanned,
		Stopped);
	if (bHasSpatial)
	{
		Matched.RemoveAll(
			[Near, Radius](const AActor* Actor)
			{
				return FVector::Dist(Actor->GetActorLocation(), Near) > Radius;
			});
		if (bNearest)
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
	}

	TArray<TSharedPtr<FJsonValue>> Actors;
	const int32 End = FMath::Min(Matched.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Row = _PieHandler::ActorToJson(Matched[Index], &Fields);
		if (bHasSpatial)
		{
			Row->SetNumberField(
				TEXT("distance"), FVector::Dist(Matched[Index]->GetActorLocation(), Near));
		}
		Actors.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetBoolField(TEXT("truncated"), Matched.Num() > End);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetNumberField(TEXT("scanned_actors"), Scanned);
	Payload->SetNumberField(TEXT("max_actors"), MaxActors);
	Payload->SetBoolField(TEXT("scan_truncated"), Stopped == TEXT("actors"));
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

FUnrealMCPResult FUnrealMCPPieHandler::HandleSearchActorsByProperty(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	return FUnrealMCPUtils::SearchActorsByProperty(World, Params, Instance);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetActor(const TSharedPtr<FJsonObject>& Params) const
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

	const bool bHasFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (bHasFields
		&& !FUnrealMCPUtils::ParseJsonFieldSet(
			Params, TEXT("fields"), _PieHandler::ActorFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor, bHasFields ? &Fields : nullptr);
	_PieHandler::SetInstance(Payload, Instance);
	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), false))
	{
		TSharedPtr<FJsonObject> Properties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(Actor, Properties, PropertyError))
		{
			return FUnrealMCPResult::Error(
				_PieHandler::PropertyCode(PropertyError, TEXT("InvalidRequest")), PropertyError);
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

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const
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
					? _PieHandler::PropertyCode(PathError, TEXT("PropertyNotFound"))
					: PathCode,
				PathError,
				PathDetails);
		}
	}
	else if (!FUnrealMCPUtils::EditablePropertyToJson(Target, PropertyName, Value, Error))
	{
		return FUnrealMCPResult::Error(
			_PieHandler::PropertyCode(Error, TEXT("PropertyNotFound")), Error);
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("property"), PropertyName);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	Payload->SetField(TEXT("value"), Value);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListComponents(const TSharedPtr<FJsonObject>& Params) const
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

	TInlineComponentArray<UActorComponent*> Components;
	Actor->GetComponents(Components);
	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	for (UActorComponent* Component : Components)
	{
		if (IsValid(Component))
		{
			ComponentValues.Add(MakeShareable(new FJsonValueObject(_PieHandler::ComponentToJson(Actor, Component))));
		}
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetArrayField(TEXT("components"), ComponentValues);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("components"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleListFunctions(const TSharedPtr<FJsonObject>& Params) const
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

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	if (!ComponentName.IsEmpty())
	{
		Payload->SetStringField(TEXT("component"), ComponentName);
	}
	Payload->SetArrayField(TEXT("functions"), FUnrealMCPUtils::ListCallableFunctions(Target));
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("functions"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleCallFunction(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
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
	UObject* Target = _PieHandler::ResolveTarget(World, Params, Actor, Code, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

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
		if (Code == TEXT("FunctionNotFound"))
		{
			return FUnrealMCPResult::Error(
				Code,
				Error,
				FUnrealMCPUtils::FunctionNotFoundDetails(FunctionName, Target->GetClass()->GetName(), Candidates));
		}
		return FUnrealMCPResult::Error(Code, Error, CallDetails);
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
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
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetPlayer(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const int32 PlayerIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("player_index"), 0);
	if (PlayerIndex < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("player_index must be zero or greater"));
	}

	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, PlayerIndex);
	if (!Controller)
	{
		TArray<FString> Candidates;
		const int32 PlayerCount = World->GetNumPlayerControllers();
		for (int32 Index = 0; Index < PlayerCount; ++Index)
		{
			Candidates.Add(FString::FromInt(Index));
		}
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("player"),
			FString::FromInt(PlayerIndex),
			Candidates);
		Details->SetNumberField(TEXT("player_count"), PlayerCount);
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			FString::Printf(TEXT("Player %d was not found"), PlayerIndex),
			Details);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("player_index"), PlayerIndex);
	Payload->SetObjectField(TEXT("controller"), _PieHandler::ObjectSummary(Controller));

	if (APawn* Pawn = Controller->GetPawn())
	{
		Payload->SetObjectField(TEXT("pawn"), _PieHandler::ActorToJson(Pawn));
	}
	else
	{
		Payload->SetField(TEXT("pawn"), MakeShared<FJsonValueNull>());
	}

	if (APlayerCameraManager* Camera = Controller->PlayerCameraManager)
	{
		Payload->SetObjectField(TEXT("camera"), _PieHandler::ObjectSummary(Camera));
	}
	else
	{
		Payload->SetField(TEXT("camera"), MakeShared<FJsonValueNull>());
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleInputKey(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString KeyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("key"));
	if (KeyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key is required"));
	}
	const FKey Key(*KeyName);
	if (!Key.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("UnknownKey"),
			FString::Printf(TEXT("'%s' is not a valid key name"), *KeyName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"),
				KeyName,
				{TEXT("SpaceBar"), TEXT("Enter"), TEXT("LeftMouseButton"), TEXT("Gamepad_FaceButton_Bottom")}));
	}

	const FString Event = FUnrealMCPUtils::GetStringParam(Params, TEXT("event"), TEXT("tap")).ToLower();
	if (Event != TEXT("press") && Event != TEXT("release") && Event != TEXT("tap"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("event must be press, release, or tap"));
	}
	const double Amount = FUnrealMCPUtils::GetNumberParam(Params, TEXT("amount"), 1.0);
	if (!FMath::IsFinite(Amount) || Amount < 0.0 || Amount > 1.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("amount must be from 0 to 1"));
	}
	const bool bGamepad = FUnrealMCPUtils::GetBoolParam(Params, TEXT("gamepad"), false);

	const int32 PlayerIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("player_index"), 0);
	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, PlayerIndex);
	if (!Controller)
	{
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			FString::Printf(TEXT("Player %d was not found"), PlayerIndex));
	}

	bool bPressed = false;
	bool bReleased = false;
	if (Event != TEXT("release"))
	{
		bPressed = Controller->InputKey(Key, IE_Pressed, static_cast<float>(Amount), bGamepad);
	}
	if (Event != TEXT("press"))
	{
		bReleased = Controller->InputKey(Key, IE_Released, static_cast<float>(Amount), bGamepad);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("player_index"), PlayerIndex);
	Payload->SetStringField(TEXT("key"), Key.GetFName().ToString());
	Payload->SetStringField(TEXT("event"), Event);
	Payload->SetNumberField(TEXT("amount"), Amount);
	Payload->SetBoolField(TEXT("gamepad"), bGamepad);
	Payload->SetBoolField(TEXT("handled"), bPressed || bReleased);
	Payload->SetBoolField(TEXT("pressed"), bPressed);
	Payload->SetBoolField(TEXT("released"), bReleased);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleInputAxis(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString KeyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("axis"));
	if (KeyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("axis is required"));
	}
	const FKey Key(*KeyName);
	if (!Key.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("UnknownKey"),
			FString::Printf(TEXT("'%s' is not a valid axis name"), *KeyName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("axis"),
				KeyName,
				{TEXT("MouseX"), TEXT("MouseY"), TEXT("Gamepad_LeftX"), TEXT("Gamepad_LeftY")}));
	}
	if (!Key.IsAxis1D() && !Key.IsAxis2D() && !Key.IsAxis3D())
	{
		return FUnrealMCPResult::Error(
			TEXT("NotAxisKey"),
			FString::Printf(TEXT("'%s' is not an axis key"), *KeyName));
	}
	const double Value = FUnrealMCPUtils::GetNumberParam(Params, TEXT("value"));
	if (!FMath::IsFinite(Value))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value must be a finite number"));
	}
	const double DeltaTime = FUnrealMCPUtils::GetNumberParam(Params, TEXT("delta_time"), 0.016);
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("delta_time must be greater than 0"));
	}
	const int32 NumSamples = FUnrealMCPUtils::GetIntParam(Params, TEXT("num_samples"), 1);
	if (NumSamples < 1)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("num_samples must be at least 1"));
	}
	const bool bGamepad = FUnrealMCPUtils::GetBoolParam(Params, TEXT("gamepad"), false);

	const int32 PlayerIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("player_index"), 0);
	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, PlayerIndex);
	if (!Controller)
	{
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			FString::Printf(TEXT("Player %d was not found"), PlayerIndex));
	}

	const bool bHandled = Controller->InputAxis(
		Key,
		static_cast<float>(Value),
		static_cast<float>(DeltaTime),
		NumSamples,
		bGamepad);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("player_index"), PlayerIndex);
	Payload->SetStringField(TEXT("axis"), Key.GetFName().ToString());
	Payload->SetNumberField(TEXT("value"), Value);
	Payload->SetNumberField(TEXT("delta_time"), DeltaTime);
	Payload->SetNumberField(TEXT("num_samples"), NumSamples);
	Payload->SetBoolField(TEXT("gamepad"), bGamepad);
	Payload->SetBoolField(TEXT("handled"), bHandled);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetCamera(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const int32 PlayerIndex = FUnrealMCPUtils::GetIntParam(Params, TEXT("player_index"), 0);
	APlayerController* Controller = UGameplayStatics::GetPlayerController(World, PlayerIndex);
	if (!Controller)
	{
		return FUnrealMCPResult::Error(
			TEXT("PlayerNotFound"),
			FString::Printf(TEXT("Player %d was not found"), PlayerIndex));
	}
	APlayerCameraManager* Camera = Controller->PlayerCameraManager;
	if (!Camera)
	{
		return FUnrealMCPResult::Error(
			TEXT("CameraNotFound"),
			FString::Printf(TEXT("Player %d has no camera manager"), PlayerIndex));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetNumberField(TEXT("player_index"), PlayerIndex);
	Payload->SetObjectField(TEXT("camera"), _PieHandler::ObjectSummary(Camera));
	Payload->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Camera->GetCameraLocation()));
	Payload->SetObjectField(TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Camera->GetCameraRotation()));
	Payload->SetNumberField(TEXT("fov"), Camera->GetFOVAngle());
	Payload->SetNumberField(TEXT("aspect_ratio"), Camera->GetCameraCachePOV().AspectRatio);
	if (AActor* ViewTarget = Camera->GetViewTarget())
	{
		Payload->SetObjectField(TEXT("view_target"), _PieHandler::ObjectSummary(ViewTarget));
	}
	else
	{
		Payload->SetField(TEXT("view_target"), MakeShared<FJsonValueNull>());
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleConsole(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const FString Command = FUnrealMCPUtils::GetStringParam(Params, TEXT("command"));
	if (Command.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("command is required"));
	}

	FStringOutputDevice Output;
	if (!IConsoleManager::Get().ProcessUserConsoleInput(*Command, Output, World))
	{
		return FUnrealMCPResult::Error(TEXT("CommandNotFound"), FString::Printf(TEXT("Console command was not recognized: %s"), *Command));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("command"), Command);
	Payload->SetStringField(TEXT("output"), Output);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleCapture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	int32 MaxEdge = 2048;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	UGameViewportClient* GameViewport = World->GetGameViewport();
	if (!GameViewport || !GameViewport->Viewport)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Play world has no viewport"));
	}

	// Capture the viewport widget through Slate so the composited picture (scene plus UMG and other Slate content) is returned.
	FSceneViewport* SceneViewport = static_cast<FSceneViewport*>(GameViewport->Viewport);
	const TSharedPtr<SWidget> ViewportWidget = SceneViewport->GetWidget().Pin();
	if (!ViewportWidget.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Play viewport has no Slate widget"));
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
	const FString WidgetOwnerName =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("widget_owner"));
	if (!WidgetName.IsEmpty())
	{
		double Padding = 8.0;
		FUnrealMCPResult PaddingError;
		if (!FUnrealMCPUtils::ReadNumberRange(
				Params, TEXT("padding"), 8.0, 0.0, 1024.0, Padding, PaddingError))
		{
			return PaddingError;
		}
		FUnrealMCPResult ResolveError;
		UWidget* Target =
			_PieHandler::ResolveWidgetTarget(World, WidgetName, WidgetOwnerName, ResolveError);
		if (!Target)
		{
			return ResolveError;
		}
		UWidgetComponent* Component = _PieHandler::FindWidgetComponent(World, Target);
		if (Component && Component->GetWidgetSpace() == EWidgetSpace::World)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("space"), TEXT("world"));
			Details->SetStringField(TEXT("widget_component"), Component->GetName());
			return FUnrealMCPResult::Error(
				TEXT("NotInViewport"),
				TEXT("World-space WidgetComponent content is not in the viewport"),
				Details);
		}
		if (!Target->GetCachedWidget().IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("NotInViewport"), TEXT("The widget has no Slate widget"));
		}
		const FGeometry& ViewportGeometry = ViewportWidget->GetCachedGeometry();
		const FGeometry& TargetGeometry = Target->GetCachedGeometry();
		const FVector2D TopLeft = ViewportGeometry.AbsoluteToLocal(
			TargetGeometry.GetAbsolutePositionAtCoordinates(FVector2D(0.0f, 0.0f)));
		const FVector2D BottomRight = ViewportGeometry.AbsoluteToLocal(
			TargetGeometry.GetAbsolutePositionAtCoordinates(FVector2D(1.0f, 1.0f)));
		const FVector2D ViewportLocal = ViewportGeometry.GetLocalSize();
		FIntRect Crop;
		Crop.Min.X = FMath::RoundToInt(FMath::Min(TopLeft.X, BottomRight.X) - Padding);
		Crop.Min.Y = FMath::RoundToInt(FMath::Min(TopLeft.Y, BottomRight.Y) - Padding);
		Crop.Max.X = FMath::RoundToInt(FMath::Max(TopLeft.X, BottomRight.X) + Padding);
		Crop.Max.Y = FMath::RoundToInt(FMath::Max(TopLeft.Y, BottomRight.Y) + Padding);
		const FIntRect Requested = Crop;
		Crop.Min.X = FMath::Clamp(Crop.Min.X, 0, FMath::RoundToInt(ViewportLocal.X));
		Crop.Min.Y = FMath::Clamp(Crop.Min.Y, 0, FMath::RoundToInt(ViewportLocal.Y));
		Crop.Max.X = FMath::Clamp(Crop.Max.X, 0, FMath::RoundToInt(ViewportLocal.X));
		Crop.Max.Y = FMath::Clamp(Crop.Max.Y, 0, FMath::RoundToInt(ViewportLocal.Y));
		if (Crop.Width() < 1 || Crop.Height() < 1)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("widget"), Target->GetName());
			return FUnrealMCPResult::Error(
				TEXT("WidgetOffscreen"), TEXT("The widget is outside the viewport"), Details);
		}
		FUnrealMCPResult Result = FUnrealMCPUtils::CaptureWidgetCrop(
			ViewportWidget.ToSharedRef(), Crop, MaxEdge);
		if (Result.bOk && Result.Payload.IsValid())
		{
			_PieHandler::SetInstance(Result.Payload, Instance);
			Result.Payload->SetStringField(TEXT("widget"), Target->GetName());
			Result.Payload->SetStringField(
				TEXT("widget_class"),
				Target->GetClass() ? Target->GetClass()->GetName() : FString());
			Result.Payload->SetStringField(TEXT("widget_owner"), WidgetOwnerName);
			TSharedPtr<FJsonObject> CropJson = MakeShared<FJsonObject>();
			CropJson->SetNumberField(TEXT("left"), Crop.Min.X);
			CropJson->SetNumberField(TEXT("top"), Crop.Min.Y);
			CropJson->SetNumberField(TEXT("right"), Crop.Max.X);
			CropJson->SetNumberField(TEXT("bottom"), Crop.Max.Y);
			CropJson->SetNumberField(TEXT("width"), Crop.Width());
			CropJson->SetNumberField(TEXT("height"), Crop.Height());
			CropJson->SetBoolField(
				TEXT("clamped"),
				Crop.Min.X != Requested.Min.X || Crop.Min.Y != Requested.Min.Y
					|| Crop.Max.X != Requested.Max.X || Crop.Max.Y != Requested.Max.Y);
			Result.Payload->SetObjectField(TEXT("crop"), CropJson);
		}
		return Result;
	}

	FUnrealMCPResult Result = FUnrealMCPUtils::CaptureWidget(ViewportWidget.ToSharedRef(), MaxEdge);
	if (Result.bOk)
	{
		_PieHandler::SetInstance(Result.Payload, Instance);
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetSelection(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 Instance = INDEX_NONE;
	const FUnrealMCPResult WorldResult = _PieHandler::ResolvePlayWorld(Params, World, Instance);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 0;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 0, 0, 500, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0 ? 500 : RawLimit;
	TArray<AActor*> Matched;
	if (GEditor)
	{
		for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
		{
			if (AActor* Actor = Cast<AActor>(*It))
			{
				if (IsValid(Actor) && Actor->GetWorld() == World)
				{
					Matched.Add(Actor);
				}
			}
		}
	}
	Matched.Sort([](const AActor& Left, const AActor& Right)
	{
		return Left.GetName().Compare(Right.GetName()) < 0;
	});

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _PieHandler::ActorFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}
	const int32 Start = FMath::Min(Offset, Matched.Num());
	const int32 End = Limit > 0 ? FMath::Min(Matched.Num(), Start + Limit) : Matched.Num();
	TArray<TSharedPtr<FJsonValue>> Actors;
	Actors.Reserve(End - Start);
	for (int32 Index = Start; Index < End; ++Index)
	{
		Actors.Add(MakeShareable(new FJsonValueObject(_PieHandler::ActorToJson(Matched[Index], &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetStringField(TEXT("world"), TEXT("pie"));
	Payload->SetArrayField(TEXT("actors"), Actors);
	Payload->SetNumberField(TEXT("total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Actors.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Matched.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetTransformReport(const TSharedPtr<FJsonObject>& Params) const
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
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleGetAnimInfo(const TSharedPtr<FJsonObject>& Params) const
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

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	Payload->SetObjectField(TEXT("animation"), FUnrealMCPUtils::AnimInfoToJson(Mesh));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPieHandler::HandleSetTransform(const TSharedPtr<FJsonObject>& Params) const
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

	if (bLocation || bRotation)
	{
		Actor->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (bScale)
	{
		Actor->SetActorScale3D(Scale);
	}

	TSharedPtr<FJsonObject> Payload = _PieHandler::ActorToJson(Actor);
	_PieHandler::SetInstance(Payload, Instance);
	return FUnrealMCPResult::Ok(Payload);
}
