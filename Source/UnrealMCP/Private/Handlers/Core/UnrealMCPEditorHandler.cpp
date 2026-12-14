#include "Handlers/Core/UnrealMCPEditorHandler.h"

#include "CoreGlobals.h"
#include "Editor.h"
#include "EditorBuildUtils.h"
#include "Interfaces/IMainFrameModule.h"
#include "Modules/ModuleManager.h"
#include "PackagesDialog.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Utils/UnrealMCPUtils.h"

namespace _EditorHandler
{
	TSharedPtr<FJsonObject> MakeQuitPayload(
		bool bRequested,
		bool bAlreadyQuitting,
		bool bDiscardDirty,
		bool bDiscarded,
		const TArray<TSharedPtr<FJsonValue>>& DirtyJson,
		bool bPieActive)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetBoolField(TEXT("requested"), bRequested);
		Payload->SetBoolField(TEXT("already_quitting"), bAlreadyQuitting);
		Payload->SetBoolField(TEXT("discard_dirty"), bDiscardDirty);
		Payload->SetBoolField(TEXT("discarded"), bDiscarded);
		Payload->SetNumberField(TEXT("dirty_count"), DirtyJson.Num());
		Payload->SetArrayField(TEXT("dirty_packages"), DirtyJson);
		Payload->SetNumberField(TEXT("quits_in_ms"), 0);
		Payload->SetBoolField(TEXT("pie_active"), bPieActive);
		return Payload;
	}
}

FUnrealMCPResult FUnrealMCPEditorHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("quit"))
	{
		return HandleQuit(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPEditorHandler::HandleQuit(const TSharedPtr<FJsonObject>& Params) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("The editor is not available"));
	}

	TArray<TSharedPtr<FJsonValue>> NoDirty;
	if (IsEngineExitRequested())
	{
		return FUnrealMCPResult::Ok(_EditorHandler::MakeQuitPayload(false, true, false, false, NoDirty, false));
	}

	if (GEditor->IsLightingBuildCurrentlyRunning() || FEditorBuildUtils::IsBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(TEXT("LightingBuildInProgress"), TEXT("An editor build is currently running"));
	}
	if (GIsSavingPackage || IsLoading())
	{
		return FUnrealMCPResult::Error(TEXT("EditorBusy"), TEXT("The editor is saving or loading packages"));
	}

	const bool bDiscardDirty = FUnrealMCPUtils::GetBoolParam(Params, TEXT("discard_dirty"), false);
	TArray<UPackage*> DirtyPackages;
	FUnrealMCPUtils::CollectDirtyPackages(DirtyPackages);
	const TArray<TSharedPtr<FJsonValue>> DirtyJson = FUnrealMCPUtils::DirtyPackagesToJson(DirtyPackages);
	const bool bPieActive = FUnrealMCPUtils::IsPlayActive();

	if (DirtyPackages.Num() > 0 && !bDiscardDirty)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("count"), DirtyPackages.Num());
		Details->SetArrayField(TEXT("packages"), DirtyJson);
		return FUnrealMCPResult::Error(
			TEXT("DirtyPackages"),
			TEXT("The editor has unsaved packages; save them, or pass discard_dirty=true to discard them and quit"),
			Details);
	}

	bool bDiscarded = false;
	if (bDiscardDirty)
	{
		// Modifying a read-only asset opens the "Check Out Assets" window. Discarding
		// changes means that dialog is moot, and leaving it open blocks the editor exit.
		if (FModuleManager::Get().IsModuleLoaded(TEXT("PackagesDialog")))
		{
			FPackagesDialogModule& DialogModule = FModuleManager::LoadModuleChecked<FPackagesDialogModule>(TEXT("PackagesDialog"));
			if (DialogModule.IsWindowInitialized())
			{
				DialogModule.RemovePackagesDialog();
			}
		}

		UE_LOG(LogUnrealMCP, Log, TEXT("editor.quit: clearing %d dirty package(s) for discard"), DirtyPackages.Num());
		for (UPackage* Package : DirtyPackages)
		{
			if (Package)
			{
				Package->ClearDirtyFlag();
			}
		}
		bDiscarded = DirtyPackages.Num() > 0;

		TArray<UPackage*> Remaining;
		FUnrealMCPUtils::CollectDirtyPackages(Remaining);
		if (Remaining.Num() > 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("count"), Remaining.Num());
			Details->SetArrayField(TEXT("packages"), FUnrealMCPUtils::DirtyPackagesToJson(Remaining));
			return FUnrealMCPResult::Error(
				TEXT("DiscardFailed"),
				TEXT("Some packages were dirtied again while discarding; nothing was quit"),
				Details);
		}

		// The editor can re-dirty packages while it shuts down, and the main frame prompts
		// to save from CanCloseEditor before the window closes. Clear them once more there
		// so discard_dirty also covers that late state.
		IMainFrameModule& MainFrame = FModuleManager::LoadModuleChecked<IMainFrameModule>(TEXT("MainFrame"));
		const TSharedPtr<bool> bArmed = MakeShared<bool>(true);
		MainFrame.RegisterCanCloseEditor(IMainFrameModule::FMainFrameCanCloseEditor::CreateLambda([bArmed]()
		{
			if (*bArmed)
			{
				*bArmed = false;
				TArray<UPackage*> LateDirty;
				FUnrealMCPUtils::CollectDirtyPackages(LateDirty);
				UE_LOG(LogUnrealMCP, Log, TEXT("editor.quit: CanCloseEditor hook sees %d dirty package(s)"), LateDirty.Num());
				for (UPackage* Package : LateDirty)
				{
					if (Package)
					{
						Package->ClearDirtyFlag();
					}
				}
			}
			return true;
		}));
	}

	// Allow another attempt after 10 seconds in case the main frame modal canceled the close.
	static double QuitRequestSeconds = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (QuitRequestSeconds > 0.0 && Now - QuitRequestSeconds < 10.0)
	{
		return FUnrealMCPResult::Ok(_EditorHandler::MakeQuitPayload(false, true, bDiscardDirty, bDiscarded, DirtyJson, bPieActive));
	}
	QuitRequestSeconds = Now;

	// Same path as the QUIT_EDITOR console command: it requests the exit and the response
	// is still sent before the engine loop tears down. A core ticker was tried here and did
	// not reliably fire once the shutdown began.
	GEditor->CloseEditor();

	return FUnrealMCPResult::Ok(_EditorHandler::MakeQuitPayload(true, false, bDiscardDirty, bDiscarded, DirtyJson, bPieActive));
}
