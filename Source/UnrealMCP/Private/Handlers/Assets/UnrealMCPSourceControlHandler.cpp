#include "Handlers/Assets/UnrealMCPSourceControlHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "HAL/PlatformTime.h"
#if UNREALMCP_WITH_PERFORCE_STATE
#include "PerforceSourceControlState.h"
#endif
#include "Engine/World.h"
#include "ISourceControlModule.h"
#include "ISourceControlOperation.h"
#include "ISourceControlProvider.h"
#include "ISourceControlRevision.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Utils/UnrealMCPUtils.h"

namespace _SourceControlHandler
{
	TSharedPtr<FJsonValue> MakeStringJson(const FString& Value)
	{
		return MakeShareable(new FJsonValueString(Value));
	}

	TSharedPtr<FJsonObject> MakePathError(const FString& Path, const FString& Message)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("path"), Path);
		Json->SetStringField(TEXT("error"), Message);
		return Json;
	}

	// 关闭正在编辑待 revert 资产的编辑器：带着打开的编辑器做 revert 后 ReloadPackage 会留下
	// REINST/DEADPACKAGE 残留（旧类清不掉），后续开关编辑器可能引发 tick use-after-free 崩溃
	TArray<FString> CloseEditorsForPackages(const TArray<UPackage*>& Packages)
	{
		TArray<FString> ClosedEditors;

		if (!GEditor)
		{
			return ClosedEditors;
		}

		UAssetEditorSubsystem* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AssetEditor)
		{
			return ClosedEditors;
		}

		TSet<UPackage*> PackageSet;
		for (UPackage* Package : Packages)
		{
			PackageSet.Add(Package);
		}

		TArray<UObject*> EditedAssets = AssetEditor->GetAllEditedAssets();
		for (UObject* Asset : EditedAssets)
		{
			if (!Asset || !Asset->GetOutermost() || !PackageSet.Contains(Asset->GetOutermost()))
			{
				continue;
			}
			const FString ObjectPath = Asset->GetPathName();
			if (AssetEditor->CloseAllEditorsForAsset(Asset) > 0)
			{
				ClosedEditors.AddUnique(ObjectPath);
			}
		}

		return ClosedEditors;
	}

	const int32 DefaultHistoryCount = 20;
	const int32 MaxHistoryCount = 100;
	const int32 MaxDependencySync = 50;
	const int32 MaxDependencyCandidates = 200;
	const int32 SyncBatchCount = 50;

	FString JoinResultErrors(const TArray<FText>& Errors);

	struct ResolvedPath
	{
		FString Requested;
		FString Filename;
		FString PackageName;
		FString Error;
		bool bOutsideProject = false;
		bool bIsDirectory = false;
	};

	bool IsUnderProject(const FString& InPath)
	{
		FString Path = InPath;
		FPaths::NormalizeFilename(Path);
		if (FPaths::IsRelative(Path))
		{
			Path = FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), Path);
		}
		else
		{
			Path = FPaths::ConvertRelativePathToFull(Path);
		}
		FPaths::NormalizeFilename(Path);
		FPaths::CollapseRelativeDirectories(Path);

		// ProjectDir may itself be relative depending on how the editor was launched.
		FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		FPaths::NormalizeFilename(ProjectDir);
		return FPaths::IsUnderDirectory(Path, ProjectDir);
	}

	void ResolvePath(const FString& InRequested, ResolvedPath& Out)
	{
		Out = ResolvedPath();
		Out.Requested = InRequested;

		FString Path = InRequested;
		Path.TrimStartAndEndInline();
		if (Path.IsEmpty())
		{
			Out.Error = TEXT("path is empty");
			return;
		}
		if (Path.EndsWith(TEXT("'")))
		{
			Path = FPackageName::ExportTextPathToObjectPath(Path);
			Path.TrimStartAndEndInline();
		}

		if (Path.StartsWith(TEXT("/")))
		{
			Path.RemoveFromEnd(TEXT(".uasset"));
			Path.RemoveFromEnd(TEXT(".umap"));

			FString PackageName = FPackageName::ObjectPathToPackageName(Path);
			if (PackageName.IsEmpty())
			{
				PackageName = Path;
			}
			while (PackageName.EndsWith(TEXT("/")))
			{
				PackageName.LeftChopInline(1, false);
			}
			if (!FPackageName::IsValidLongPackageName(PackageName, false))
			{
				Out.Error = TEXT("Could not resolve path to a source control filename");
				return;
			}

			FString Filename;
			if (FPackageName::DoesPackageExist(PackageName, nullptr, &Filename))
			{
				Filename = FPaths::ConvertRelativePathToFull(Filename);
				FPaths::NormalizeFilename(Filename);
				Out.Filename = Filename;
				Out.PackageName = PackageName;
				if (!IsUnderProject(Filename))
				{
					Out.bOutsideProject = true;
					Out.Error = TEXT("path is outside the project");
				}
				return;
			}

			FString Directory;
			if (FPackageName::TryConvertLongPackageNameToFilename(PackageName / TEXT(""), Directory) && FPaths::DirectoryExists(Directory))
			{
				Directory = FPaths::ConvertRelativePathToFull(Directory);
				FPaths::NormalizeFilename(Directory);
				if (!Directory.EndsWith(TEXT("/")))
				{
					Directory += TEXT("/");
				}
				Out.Filename = Directory;
				Out.PackageName = PackageName;
				Out.bIsDirectory = true;
				if (!IsUnderProject(Directory))
				{
					Out.bOutsideProject = true;
					Out.Error = TEXT("path is outside the project");
				}
				return;
			}

			UPackage* Package = FindPackage(nullptr, *PackageName);
			const FString Extension = (Package && Package->ContainsMap()) ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
			if (!FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, Extension))
			{
				Out.Error = TEXT("Could not resolve path to a source control filename");
				return;
			}
			Filename = FPaths::ConvertRelativePathToFull(Filename);
			FPaths::NormalizeFilename(Filename);
			Out.Filename = Filename;
			Out.PackageName = PackageName;
			if (!IsUnderProject(Filename))
			{
				Out.bOutsideProject = true;
				Out.Error = TEXT("path is outside the project");
			}
			return;
		}

		FString Filename = Path;
		FPaths::NormalizeFilename(Filename);
		if (FPaths::IsRelative(Filename))
		{
			// ProjectDir may itself be relative depending on how the editor was launched.
			Filename = FPaths::ConvertRelativePathToFull(
				FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), Filename);
		}
		else
		{
			Filename = FPaths::ConvertRelativePathToFull(Filename);
		}
		FPaths::NormalizeFilename(Filename);
		FPaths::CollapseRelativeDirectories(Filename);

		if (!IsUnderProject(Filename))
		{
			Out.bOutsideProject = true;
			Out.Error = TEXT("path is outside the project");
			Out.Filename = Filename;
			return;
		}

		if (FPaths::DirectoryExists(Filename))
		{
			if (!Filename.EndsWith(TEXT("/")))
			{
				Filename += TEXT("/");
			}
			Out.bIsDirectory = true;
		}
		Out.Filename = Filename;
		FString PackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(Filename, PackageName))
		{
			Out.PackageName = PackageName;
		}
	}

	void ResolveAll(const TArray<FString>& Paths, TArray<ResolvedPath>& OutResolved)
	{
		OutResolved.Reset();
		OutResolved.Reserve(Paths.Num());
		for (const FString& Path : Paths)
		{
			ResolvedPath Resolved;
			ResolvePath(Path, Resolved);
			OutResolved.Add(MoveTemp(Resolved));
		}
	}

	bool FindOutsideProject(const TArray<ResolvedPath>& Resolved, FString& OutError)
	{
		for (const ResolvedPath& Item : Resolved)
		{
			if (Item.bOutsideProject)
			{
				OutError = Item.Error.IsEmpty() ? TEXT("path is outside the project") : Item.Error;
				return true;
			}
		}
		return false;
	}

	void CopyState(const ISourceControlState& InState, FSourceControlState& OutState)
	{
		OutState.bIsValid = true;
		OutState.Filename = InState.GetFilename();
		OutState.bIsUnknown = InState.IsUnknown();
		OutState.bIsSourceControlled = InState.IsSourceControlled();
		OutState.bCanCheckIn = InState.CanCheckIn();
		OutState.bCanCheckOut = InState.CanCheckout();
		OutState.bIsCheckedOut = InState.IsCheckedOut();
		OutState.bIsCurrent = InState.IsCurrent();
		OutState.bIsAdded = InState.IsAdded();
		OutState.bIsDeleted = InState.IsDeleted();
		OutState.bIsIgnored = InState.IsIgnored();
		OutState.bCanEdit = InState.CanEdit();
		OutState.bCanDelete = InState.CanDelete();
		OutState.bCanAdd = InState.CanAdd();
		OutState.bIsConflicted = InState.IsConflicted();
		OutState.bCanRevert = InState.CanRevert();
		OutState.bIsModified = InState.IsModified();
		OutState.bIsCheckedOutOther = InState.IsCheckedOutOther(&OutState.CheckedOutOther);
	}

	void ReadCachedStates(const TArray<FString>& Filenames, TArray<FSourceControlState>& OutStates)
	{
		OutStates.Reset();
		OutStates.SetNum(Filenames.Num());
		if (Filenames.Num() == 0)
		{
			return;
		}

		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		TArray<FSourceControlStateRef> States;
		Provider.GetState(Filenames, States, EStateCacheUsage::Use);
		for (int32 Index = 0; Index < Filenames.Num(); ++Index)
		{
			FSourceControlState& Dest = OutStates[Index];
			Dest.Filename = Filenames[Index];
			if (States.IsValidIndex(Index))
			{
				CopyState(States[Index].Get(), Dest);
				if (Dest.Filename.IsEmpty())
				{
					Dest.Filename = Filenames[Index];
				}
			}
		}
	}

	bool QueryStates(const TArray<FString>& Filenames, bool bUpdateModified, TArray<FSourceControlState>& OutStates, FString& OutError)
	{
		OutStates.Reset();
		OutStates.SetNum(Filenames.Num());
		if (Filenames.Num() == 0)
		{
			return true;
		}

		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		const TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> UpdateStatus = ISourceControlOperation::Create<FUpdateStatus>();
		if (bUpdateModified)
		{
			UpdateStatus->SetUpdateModifiedState(true);
		}
		const ECommandResult::Type Result = Provider.Execute(UpdateStatus, Filenames, EConcurrency::Synchronous);
		ReadCachedStates(Filenames, OutStates);

		if (Result == ECommandResult::Succeeded)
		{
			return true;
		}

		for (const FSourceControlState& State : OutStates)
		{
			if (State.bIsValid)
			{
				return true;
			}
		}

		OutError = JoinResultErrors(UpdateStatus->GetResultInfo().ErrorMessages);
		if (OutError.IsEmpty())
		{
			OutError = USourceControlHelpers::LastErrorMsg().ToString();
		}
		if (OutError.IsEmpty())
		{
			OutError = TEXT("Could not query source control state");
		}
		return false;
	}

	FString ExecuteOnFiles(const TSharedRef<ISourceControlOperation, ESPMode::ThreadSafe>& Operation, const TArray<FString>& Filenames)
	{
		if (Filenames.Num() == 0)
		{
			return FString();
		}

		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		const ECommandResult::Type Result = Provider.Execute(Operation, Filenames, EConcurrency::Synchronous);
		if (Result == ECommandResult::Succeeded)
		{
			return FString();
		}

		FString Error = JoinResultErrors(Operation->GetResultInfo().ErrorMessages);
		if (Error.IsEmpty())
		{
			Error = USourceControlHelpers::LastErrorMsg().ToString();
		}
		if (Error.IsEmpty())
		{
			Error = TEXT("Source control command failed");
		}
		return Error;
	}

	FString SyncFiles(const TArray<FString>& Filenames, int32 Changelist, int32 BatchSize, TArray<FString>* OutFileErrors = nullptr)
	{
		FString Error;
		if (OutFileErrors)
		{
			OutFileErrors->Reset();
			OutFileErrors->SetNum(Filenames.Num());
		}
		if (Filenames.Num() == 0)
		{
			return Error;
		}
		if (BatchSize < 1)
		{
			BatchSize = Filenames.Num();
		}

		for (int32 Start = 0; Start < Filenames.Num(); Start += BatchSize)
		{
			TArray<FString> Batch;
			const int32 End = FMath::Min(Start + BatchSize, Filenames.Num());
			Batch.Reserve(End - Start);
			for (int32 Index = Start; Index < End; ++Index)
			{
				Batch.Add(Filenames[Index]);
			}

			const TSharedRef<FSync, ESPMode::ThreadSafe> SyncOp = ISourceControlOperation::Create<FSync>();
			if (Changelist > 0)
			{
				SyncOp->SetRevision(FString::FromInt(Changelist));
			}
			const FString BatchError = ExecuteOnFiles(SyncOp, Batch);
			if (OutFileErrors)
			{
				for (int32 Index = Start; Index < End; ++Index)
				{
					(*OutFileErrors)[Index] = BatchError;
				}
			}
			if (!BatchError.IsEmpty())
			{
				if (!Error.IsEmpty())
				{
					Error += TEXT("\n");
				}
				Error += BatchError;
			}
		}
		return Error;
	}

	FString CheckoutRejectReason(const FSourceControlState& State, bool bAddIfNew)
	{
		if (!State.bIsValid)
		{
			return TEXT("Could not query source control state");
		}
		if (State.bIsCheckedOutOther)
		{
			if (!State.CheckedOutOther.IsEmpty())
			{
				return FString::Printf(TEXT("Checked out by %s"), *State.CheckedOutOther);
			}
			return TEXT("Checked out by another user");
		}
		if (State.bIsSourceControlled && !State.bIsCurrent)
		{
			return TEXT("File is not at head revision");
		}
		if (!bAddIfNew && !State.bIsSourceControlled)
		{
			return TEXT("File is not under source control");
		}
		if (!State.bCanCheckOut && !(bAddIfNew && State.bCanAdd))
		{
			return bAddIfNew ? TEXT("File cannot be checked out or added") : TEXT("File cannot be checked out");
		}
		return TEXT("Checkout failed");
	}

	int32 ParseChangelistNumber(const FString& Message)
	{
		int32 End = Message.Len();
		while (End > 0 && !FChar::IsDigit(Message[End - 1]))
		{
			--End;
		}
		int32 Start = End;
		while (Start > 0 && FChar::IsDigit(Message[Start - 1]))
		{
			--Start;
		}
		if (Start >= End)
		{
			return 0;
		}
		return FCString::Atoi(*Message.Mid(Start, End - Start));
	}

	FString FirstArrayError(const TArray<TSharedPtr<FJsonValue>>& Failed, const TCHAR* Fallback)
	{
		if (Failed.Num() > 0)
		{
			const TSharedPtr<FJsonObject>* FirstFailed = nullptr;
			Failed[0]->TryGetObject(FirstFailed);
			if (FirstFailed && (*FirstFailed)->HasField(TEXT("error")))
			{
				return (*FirstFailed)->GetStringField(TEXT("error"));
			}
		}
		return Fallback;
	}

	void RememberAlias(
		const FString& Filename,
		const FString& Requested,
		TMap<FString, FString>& PrimaryRequestedByFilename,
		TMap<FString, TArray<FString>>& AliasPaths)
	{
		if (const FString* Primary = PrimaryRequestedByFilename.Find(Filename))
		{
			AliasPaths.FindOrAdd(*Primary).Add(Requested);
			return;
		}
		PrimaryRequestedByFilename.Add(Filename, Requested);
	}

	void ExpandAliases(TArray<TSharedPtr<FJsonValue>>& Items, const TMap<FString, TArray<FString>>& AliasPaths)
	{
		if (AliasPaths.Num() == 0 || Items.Num() == 0)
		{
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Extra;
		for (const TSharedPtr<FJsonValue>& Item : Items)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Item.IsValid() || !Item->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				continue;
			}
			const FString Path = (*Object)->GetStringField(TEXT("path"));
			const TArray<FString>* Aliases = AliasPaths.Find(Path);
			if (!Aliases)
			{
				continue;
			}
			for (const FString& Alias : *Aliases)
			{
				TSharedPtr<FJsonObject> Copy = MakeShared<FJsonObject>();
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
				{
					Copy->SetField(Pair.Key, Pair.Value);
				}
				Copy->SetStringField(TEXT("path"), Alias);
				Extra.Add(MakeShareable(new FJsonValueObject(Copy)));
			}
		}
		Items.Append(Extra);
	}

	bool CanSyncBeforeCheckout(const FSourceControlState& State)
	{
		return State.bIsValid
			&& State.bIsSourceControlled
			&& !State.bIsCurrent
			&& !State.bIsCheckedOut
			&& !State.bIsAdded
			&& !State.bIsModified
			&& !State.bIsConflicted
			&& !State.bIsCheckedOutOther;
	}

	bool CanSyncDependency(const FSourceControlState& State, int32 Changelist)
	{
		if (!State.bIsValid || State.bIsUnknown || !State.bIsSourceControlled)
		{
			return false;
		}
		if (State.bIsAdded || State.bIsCheckedOut || State.bIsModified || State.bIsConflicted)
		{
			return false;
		}
		if (Changelist == 0 && State.bIsCurrent)
		{
			return false;
		}
		return true;
	}

	FString DependencySkipReason(const FSourceControlState& State)
	{
		if (State.bIsAdded)
		{
			return TEXT("Marked for add");
		}
		if (State.bIsCheckedOut)
		{
			return TEXT("Checked out locally");
		}
		if (State.bIsModified)
		{
			return TEXT("Has local modifications");
		}
		if (State.bIsConflicted)
		{
			return TEXT("Conflicted");
		}
		return FString();
	}

	FString JoinResultErrors(const TArray<FText>& Errors)
	{
		FString Message;
		for (const FText& Error : Errors)
		{
			const FString Text = Error.ToString();
			if (Text.IsEmpty())
			{
				continue;
			}
			if (!Message.IsEmpty())
			{
				Message += TEXT("\n");
			}
			Message += Text;
		}
		return Message;
	}

	TSharedPtr<FJsonObject> RevisionToJson(const TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe>& Revision)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("revision"), Revision->GetRevision());
		Json->SetNumberField(TEXT("revision_number"), Revision->GetRevisionNumber());
		Json->SetNumberField(TEXT("changelist"), Revision->GetCheckInIdentifier());
		Json->SetStringField(TEXT("user"), Revision->GetUserName());
		Json->SetStringField(TEXT("client"), Revision->GetClientSpec());
		Json->SetStringField(TEXT("action"), Revision->GetAction());
		Json->SetStringField(TEXT("date"), Revision->GetDate().ToIso8601());
		Json->SetStringField(TEXT("description"), Revision->GetDescription());
		Json->SetNumberField(TEXT("file_size"), Revision->GetFileSize());

		const TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe> Branch = Revision->GetBranchSource();
		if (Branch.IsValid())
		{
			FString BranchRevision = Branch->GetRevision();
			if (BranchRevision.IsEmpty() && Branch->GetRevisionNumber() > 0)
			{
				BranchRevision = FString::FromInt(Branch->GetRevisionNumber());
			}

			TSharedPtr<FJsonObject> BranchJson = MakeShared<FJsonObject>();
			BranchJson->SetStringField(TEXT("filename"), Branch->GetFilename());
			BranchJson->SetStringField(TEXT("revision"), BranchRevision);
			Json->SetObjectField(TEXT("branch_from"), BranchJson);
		}
		return Json;
	}

	void AppendPerforceRevisions(const TSharedPtr<FJsonObject>& Json, const FString& Filename)
	{
		if (Filename.IsEmpty())
		{
			return;
		}

		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		if (Provider.GetName() != FName(TEXT("Perforce")))
		{
			return;
		}

#if UNREALMCP_WITH_PERFORCE_STATE
		const FSourceControlStatePtr State = Provider.GetState(Filename, EStateCacheUsage::Use);
		const TSharedPtr<FPerforceSourceControlState, ESPMode::ThreadSafe> PerforceState = StaticCastSharedPtr<FPerforceSourceControlState>(State);
		if (!PerforceState.IsValid())
		{
			return;
		}

		Json->SetNumberField(TEXT("have_revision"), PerforceState->LocalRevNumber);
		Json->SetNumberField(TEXT("head_revision"), PerforceState->DepotRevNumber);
		Json->SetNumberField(TEXT("head_changelist"), PerforceState->HeadChangeList);
#else
		(void)Json;
#endif
	}

	struct OpenedFilter
	{
		bool bActive = false;
		FString PackageRoot;
		FString DirectoryPrefix;
		FString ExactFilename;
	};

	bool TryResolveOpenedFilter(const FString& PathFilter, OpenedFilter& OutFilter, FString& OutError)
	{
		OutFilter = OpenedFilter();
		if (PathFilter.IsEmpty())
		{
			return true;
		}

		ResolvedPath Resolved;
		ResolvePath(PathFilter, Resolved);
		if (!Resolved.Error.IsEmpty())
		{
			OutError = Resolved.Error;
			return false;
		}

		OutFilter.bActive = true;
		OutFilter.PackageRoot = Resolved.PackageName;
		if (Resolved.bIsDirectory)
		{
			OutFilter.DirectoryPrefix = Resolved.Filename;
			if (!OutFilter.DirectoryPrefix.EndsWith(TEXT("/")))
			{
				OutFilter.DirectoryPrefix += TEXT("/");
			}
		}
		else
		{
			OutFilter.ExactFilename = Resolved.Filename;
			FPaths::NormalizeFilename(OutFilter.ExactFilename);
		}
		return true;
	}

	bool MatchesOpenedFilter(const FString& Filename, const OpenedFilter& Filter)
	{
		if (!Filter.bActive)
		{
			return true;
		}

		FString NormalizedFilename = Filename;
		FPaths::NormalizeFilename(NormalizedFilename);
		if (!Filter.ExactFilename.IsEmpty() && NormalizedFilename == Filter.ExactFilename)
		{
			return true;
		}

		if (!Filter.PackageRoot.IsEmpty())
		{
			FString PackageName;
			if (FPackageName::TryConvertFilenameToLongPackageName(Filename, PackageName))
			{
				if (PackageName == Filter.PackageRoot || PackageName.StartsWith(Filter.PackageRoot + TEXT("/")))
				{
					return true;
				}
			}
		}

		if (!Filter.DirectoryPrefix.IsEmpty() && NormalizedFilename.StartsWith(Filter.DirectoryPrefix))
		{
			return true;
		}
		return false;
	}

	TSharedPtr<FJsonObject> OpenedStateToJson(const FSourceControlStateRef& State)
	{
		const FString Filename = State->GetFilename();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("filename"), Filename);

		FString PackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(Filename, PackageName))
		{
			Json->SetStringField(TEXT("package"), PackageName);
		}
		else
		{
			Json->SetStringField(TEXT("package"), TEXT(""));
		}

		const TCHAR* Summary = TEXT("checked_out");
		if (State->IsAdded())
		{
			Summary = TEXT("added");
		}
		else if (State->IsDeleted())
		{
			Summary = TEXT("deleted");
		}
		Json->SetStringField(TEXT("summary"), Summary);
		const TCHAR* Action = TEXT("edit");
		if (State->IsAdded())
		{
			Action = TEXT("add");
		}
		else if (State->IsDeleted())
		{
			Action = TEXT("delete");
		}
		Json->SetStringField(TEXT("action"), Action);
		Json->SetBoolField(TEXT("is_checked_out"), State->IsCheckedOut());
		Json->SetBoolField(TEXT("is_added"), State->IsAdded());
		Json->SetBoolField(TEXT("is_deleted"), State->IsDeleted());
		return Json;
	}

	void CollectLoadedPackagesUnderDirectory(const FString& PackagePath, TArray<UPackage*>& OutLoadedPackages)
	{
		FString Root = PackagePath;
		Root.RemoveFromEnd(TEXT("/"));

		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		FARFilter Filter;
		Filter.bRecursivePaths = true;
		Filter.PackagePaths.Emplace(*Root);
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssets(Filter, Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (UPackage* Package = FindPackage(nullptr, *Asset.PackageName.ToString()))
			{
				OutLoadedPackages.AddUnique(Package);
			}
		}
	}

	void CollectPackageNamesUnderDirectory(const FString& PackagePath, TSet<FString>& OutPackageNames)
	{
		FString Root = PackagePath;
		Root.RemoveFromEnd(TEXT("/"));

		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		FARFilter Filter;
		Filter.bRecursivePaths = true;
		Filter.PackagePaths.Emplace(*Root);
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssets(Filter, Assets);
		for (const FAssetData& Asset : Assets)
		{
			OutPackageNames.Add(Asset.PackageName.ToString());
		}
	}

	void AddArrayCounts(
		const TSharedPtr<FJsonObject>& Payload,
		const TCHAR* Key,
		const TArray<TSharedPtr<FJsonValue>>& Values)
	{
		Payload->SetNumberField(FString(Key) + TEXT("_total"), Values.Num());
		Payload->SetNumberField(FString(Key) + TEXT("_count"), Values.Num());
		Payload->SetBoolField(FString(Key) + TEXT("_truncated"), false);
	}

	struct DependencyPlan
	{
		TArray<FString> Filenames;
		TArray<FString> PackageNames;
		TArray<TSharedPtr<FJsonValue>> Skipped;
		bool bTruncated = false;
		int32 ScannedPackages = 0;
		FString StoppedReason;
	};

	void PlanDependencies(
		const TSet<FString>& RootPackages,
		int32 Changelist,
		DependencyPlan& OutPlan,
		double Deadline = 0.0)
	{
		OutPlan = DependencyPlan();
		if (RootPackages.Num() == 0)
		{
			return;
		}

		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TSet<FString> Visited = RootPackages;
		TArray<FString> Queue = RootPackages.Array();
		TArray<FString> CandidateFiles;
		TArray<FString> CandidatePackages;

		for (int32 Index = 0; Index < Queue.Num() && CandidateFiles.Num() < MaxDependencyCandidates; ++Index)
		{
			if (Deadline > 0.0 && FPlatformTime::Seconds() > Deadline)
			{
				OutPlan.bTruncated = true;
				OutPlan.StoppedReason = TEXT("time");
				break;
			}
			++OutPlan.ScannedPackages;
			TArray<FName> Dependencies;
			AssetRegistry.GetDependencies(*Queue[Index], Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
			for (const FName& DependencyName : Dependencies)
			{
				const FString Dependency = DependencyName.ToString();
				if (Dependency.IsEmpty() || Visited.Contains(Dependency))
				{
					continue;
				}
				Visited.Add(Dependency);
				if (FPackageName::IsScriptPackage(Dependency) || !FPackageName::IsValidLongPackageName(Dependency, false))
				{
					continue;
				}
				Queue.Add(Dependency);

				FString Filename;
				if (!FPackageName::DoesPackageExist(Dependency, nullptr, &Filename))
				{
					continue;
				}
				Filename = FPaths::ConvertRelativePathToFull(Filename);
				FPaths::NormalizeFilename(Filename);
				if (!IsUnderProject(Filename))
				{
					continue;
				}
				if (CandidateFiles.Num() >= MaxDependencyCandidates)
				{
					OutPlan.bTruncated = true;
					OutPlan.StoppedReason = TEXT("candidates");
					break;
				}
				CandidateFiles.Add(Filename);
				CandidatePackages.Add(Dependency);
			}
			if (OutPlan.bTruncated)
			{
				break;
			}
		}

		FSourceControlState EmptyState;
		for (int32 Start = 0; Start < CandidateFiles.Num(); Start += SyncBatchCount)
		{
			TArray<FString> BatchFiles;
			const int32 End = FMath::Min(Start + SyncBatchCount, CandidateFiles.Num());
			BatchFiles.Reserve(End - Start);
			for (int32 Index = Start; Index < End; ++Index)
			{
				BatchFiles.Add(CandidateFiles[Index]);
			}

			TArray<FSourceControlState> States;
			FString QueryError;
			const bool bQueried = QueryStates(BatchFiles, true, States, QueryError);
			for (int32 Offset = 0; Offset < BatchFiles.Num(); ++Offset)
			{
				const int32 Index = Start + Offset;
				const FSourceControlState& State = States.IsValidIndex(Offset) ? States[Offset] : EmptyState;
				if (!bQueried || !State.bIsValid)
				{
					TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
					Skipped->SetStringField(TEXT("path"), CandidatePackages[Index]);
					Skipped->SetStringField(TEXT("filename"), CandidateFiles[Index]);
					Skipped->SetStringField(TEXT("reason"), QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError);
					OutPlan.Skipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
					continue;
				}

				const FString SkipReason = DependencySkipReason(State);
				if (!SkipReason.IsEmpty())
				{
					TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
					Skipped->SetStringField(TEXT("path"), CandidatePackages[Index]);
					Skipped->SetStringField(TEXT("filename"), CandidateFiles[Index]);
					Skipped->SetStringField(TEXT("reason"), SkipReason);
					OutPlan.Skipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
					continue;
				}

				if (!CanSyncDependency(State, Changelist))
				{
					continue;
				}
				if (OutPlan.Filenames.Num() >= MaxDependencySync)
				{
					OutPlan.bTruncated = true;
					return;
				}
				OutPlan.Filenames.Add(CandidateFiles[Index]);
				OutPlan.PackageNames.Add(CandidatePackages[Index]);
			}
		}
	}
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_provider")) return HandleGetProvider(Params);
	if (Method == TEXT("get_status")) return HandleGetStatus(Params);
	if (Method == TEXT("get_opened")) return HandleGetOpened(Params);
	if (Method == TEXT("checkout")) return HandleCheckout(Params);
	if (Method == TEXT("revert")) return HandleRevert(Params);
	if (Method == TEXT("sync")) return HandleSync(Params);
	if (Method == TEXT("sync_directory")) return HandleSyncDirectory(Params);
	if (Method == TEXT("submit")) return HandleSubmit(Params);
	if (Method == TEXT("get_history")) return HandleGetHistory(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

bool FUnrealMCPSourceControlHandler::EnsureAvailable(FString& OutError)
{
	if (!USourceControlHelpers::IsEnabled())
	{
		OutError = TEXT("Source control is not enabled in the editor");
		return false;
	}
	if (!USourceControlHelpers::IsAvailable())
	{
		OutError = FString::Printf(
			TEXT("Source control provider '%s' is enabled but not available"),
			*USourceControlHelpers::CurrentProvider());
		return false;
	}
	return true;
}

TArray<FString> FUnrealMCPSourceControlHandler::CollectPaths(const TSharedPtr<FJsonObject>& Params, FString& OutError)
{
	TArray<FString> Paths = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("paths"));
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (!Path.IsEmpty())
	{
		Paths.Insert(Path, 0);
	}

	TArray<FString> Unique;
	for (FString& Item : Paths)
	{
		Item.TrimStartAndEndInline();
		if (!Item.IsEmpty())
		{
			Unique.AddUnique(Item);
		}
	}

	if (Unique.Num() == 0)
	{
		OutError = TEXT("path or paths is required");
	}
	else if (Unique.Num() > 500)
	{
		OutError = FString::Printf(
			TEXT("paths has %d entries; the limit is %d"), Unique.Num(), 500);
		return TArray<FString>();
	}
	return Unique;
}

TSharedPtr<FJsonObject> FUnrealMCPSourceControlHandler::ProviderToJson()
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("provider"), USourceControlHelpers::CurrentProvider());
	Json->SetBoolField(TEXT("enabled"), USourceControlHelpers::IsEnabled());
	Json->SetBoolField(TEXT("available"), USourceControlHelpers::IsAvailable());
	return Json;
}

FString FUnrealMCPSourceControlHandler::SummarizeState(const FSourceControlState& State)
{
	if (!State.bIsValid)
	{
		return TEXT("invalid");
	}
	if (State.bIsUnknown)
	{
		return TEXT("unknown");
	}
	if (State.bIsIgnored)
	{
		return TEXT("ignored");
	}
	if (State.bIsConflicted)
	{
		return TEXT("conflicted");
	}
	if (State.bIsDeleted)
	{
		return TEXT("deleted");
	}
	if (State.bIsCheckedOutOther)
	{
		return TEXT("checked_out_other");
	}
	if (State.bIsAdded)
	{
		return TEXT("added");
	}
	if (State.bIsCheckedOut)
	{
		return State.bIsModified ? TEXT("checked_out_modified") : TEXT("checked_out");
	}
	if (!State.bIsSourceControlled)
	{
		return State.bCanAdd ? TEXT("not_controlled") : TEXT("not_in_depot");
	}
	if (!State.bIsCurrent)
	{
		return TEXT("not_current");
	}
	if (State.bIsModified)
	{
		return TEXT("modified");
	}
	return TEXT("synced");
}

TSharedPtr<FJsonObject> FUnrealMCPSourceControlHandler::StateToJson(const FString& RequestedPath, const FSourceControlState& State)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("path"), RequestedPath);
	Json->SetStringField(TEXT("filename"), State.Filename);
	Json->SetStringField(TEXT("summary"), SummarizeState(State));
	Json->SetBoolField(TEXT("is_valid"), State.bIsValid);
	Json->SetBoolField(TEXT("is_unknown"), State.bIsUnknown);
	Json->SetBoolField(TEXT("is_source_controlled"), State.bIsSourceControlled);
	Json->SetBoolField(TEXT("is_checked_out"), State.bIsCheckedOut);
	Json->SetBoolField(TEXT("is_checked_out_other"), State.bIsCheckedOutOther);
	Json->SetStringField(TEXT("checked_out_other"), State.CheckedOutOther);
	Json->SetBoolField(TEXT("is_current"), State.bIsCurrent);
	Json->SetBoolField(TEXT("is_added"), State.bIsAdded);
	Json->SetBoolField(TEXT("is_deleted"), State.bIsDeleted);
	Json->SetBoolField(TEXT("is_ignored"), State.bIsIgnored);
	Json->SetBoolField(TEXT("is_modified"), State.bIsModified);
	Json->SetBoolField(TEXT("is_conflicted"), State.bIsConflicted);
	Json->SetBoolField(TEXT("can_edit"), State.bCanEdit);
	Json->SetBoolField(TEXT("can_add"), State.bCanAdd);
	Json->SetBoolField(TEXT("can_delete"), State.bCanDelete);
	Json->SetBoolField(TEXT("can_check_out"), State.bCanCheckOut);
	Json->SetBoolField(TEXT("can_check_in"), State.bCanCheckIn);
	Json->SetBoolField(TEXT("can_revert"), State.bCanRevert);
	_SourceControlHandler::AppendPerforceRevisions(Json, State.Filename);
	return Json;
}

UPackage* FUnrealMCPSourceControlHandler::GetEditorWorldPackage()
{
	if (!GEditor)
	{
		return nullptr;
	}
	if (UWorld* EditorWorld = GEditor->GetEditorWorldContext().World())
	{
		return EditorWorld->GetOutermost();
	}
	return nullptr;
}

UPackage* FUnrealMCPSourceControlHandler::FindLoadedPackageForPath(const FString& PathOrFilename)
{
	if (PathOrFilename.IsEmpty())
	{
		return nullptr;
	}

	FString PackageName;
	if (FPackageName::TryConvertFilenameToLongPackageName(PathOrFilename, PackageName))
	{
		if (UPackage* Package = FindPackage(nullptr, *PackageName))
		{
			return Package;
		}
	}

	const FString ObjectPackageName = FPackageName::ObjectPathToPackageName(PathOrFilename);
	if (!ObjectPackageName.IsEmpty())
	{
		if (UPackage* Package = FindPackage(nullptr, *ObjectPackageName))
		{
			return Package;
		}
	}

	return FindPackage(nullptr, *PathOrFilename);
}

void FUnrealMCPSourceControlHandler::CollectLoadedPackagesForPaths(const TArray<FString>& Paths, TArray<UPackage*>& OutLoadedPackages)
{
	for (const FString& Path : Paths)
	{
		if (UPackage* Package = FindLoadedPackageForPath(Path))
		{
			OutLoadedPackages.AddUnique(Package);
		}
	}
}

void FUnrealMCPSourceControlHandler::PreparePackagesForRevert(const TArray<UPackage*>& LoadedPackages)
{
	for (UPackage* Package : LoadedPackages)
	{
		if (!Package)
		{
			continue;
		}

		// Detach the linkers of any loaded packages so that SCC can overwrite the files...
		if (!Package->IsFullyLoaded())
		{
			FlushAsyncLoading();
			Package->FullyLoad();
		}
		ResetLoaders(Package);
	}
}

void FUnrealMCPSourceControlHandler::ReloadAndUnloadPackagesAfterRevert(
	TArray<UPackage*> LoadedPackages,
	TArray<TSharedPtr<FJsonValue>>& OutReloaded,
	TArray<TSharedPtr<FJsonValue>>& OutUnloaded,
	TArray<TSharedPtr<FJsonValue>>& OutSkipped)
{
	UPackage* EditorWorldPackage = GetEditorWorldPackage();

	TArray<UPackage*> PackagesToUnload;
	LoadedPackages.RemoveAll([&](UPackage* InPackage) -> bool
	{
		if (!InPackage)
		{
			return true;
		}

		const FString PackageExtension = InPackage->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
		const FString PackageFilename = FPackageName::LongPackageNameToFilename(InPackage->GetName(), PackageExtension);
		if (FPaths::FileExists(PackageFilename))
		{
			return false;
		}

		if (EditorWorldPackage && InPackage == EditorWorldPackage)
		{
			TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
			Skipped->SetStringField(TEXT("package"), InPackage->GetName());
			Skipped->SetStringField(TEXT("reason"), TEXT("Current editor map was deleted by revert and was not unloaded. Reopen or change the level."));
			OutSkipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
			return true;
		}

		PackagesToUnload.Add(InPackage);
		return true;
	});

	TArray<UPackage*> PackagesToReload;
	TArray<FString> ReloadNames;
	for (UPackage* Package : LoadedPackages)
	{
		if (EditorWorldPackage && Package == EditorWorldPackage)
		{
			TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
			Skipped->SetStringField(TEXT("package"), Package->GetName());
			Skipped->SetStringField(TEXT("reason"), TEXT("Current editor map was not reloaded. Reopen the level to see reverted map data."));
			OutSkipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
			continue;
		}

		PackagesToReload.Add(Package);
		ReloadNames.Add(Package->GetName());
	}

	if (PackagesToReload.Num() > 0)
	{
		FText ReloadError;
		UPackageTools::ReloadPackages(PackagesToReload, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
		for (const FString& PackageName : ReloadNames)
		{
			OutReloaded.Add(_SourceControlHandler::MakeStringJson(PackageName));
		}
		if (!ReloadError.IsEmpty())
		{
			TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
			Skipped->SetStringField(TEXT("package"), TEXT(""));
			Skipped->SetStringField(TEXT("reason"), ReloadError.ToString());
			OutSkipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
		}
	}

	if (PackagesToUnload.Num() > 0)
	{
		TArray<FString> UnloadNames;
		for (UPackage* Package : PackagesToUnload)
		{
			if (Package)
			{
				UnloadNames.Add(Package->GetName());
			}
		}

		FText UnloadError;
		UPackageTools::UnloadPackages(PackagesToUnload, UnloadError);
		for (const FString& PackageName : UnloadNames)
		{
			OutUnloaded.Add(_SourceControlHandler::MakeStringJson(PackageName));
		}
		if (!UnloadError.IsEmpty())
		{
			TSharedPtr<FJsonObject> Skipped = MakeShared<FJsonObject>();
			Skipped->SetStringField(TEXT("package"), TEXT(""));
			Skipped->SetStringField(TEXT("reason"), UnloadError.ToString());
			OutSkipped.Add(MakeShareable(new FJsonValueObject(Skipped)));
		}
	}
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleGetProvider(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	return FUnrealMCPResult::Ok(ProviderToJson());
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleGetStatus(const TSharedPtr<FJsonObject>& Params) const
{
	FString PathError;
	const TArray<FString> Paths = CollectPaths(Params, PathError);
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PathError);
	}

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	TArray<_SourceControlHandler::ResolvedPath> Resolved;
	_SourceControlHandler::ResolveAll(Paths, Resolved);
	FString OutsideError;
	if (_SourceControlHandler::FindOutsideProject(Resolved, OutsideError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OutsideError);
	}

	TArray<FString> Filenames;
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 Total = Resolved.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	Filenames.Reserve(End - Start);
	for (int32 Index = Start; Index < End; ++Index)
	{
		const _SourceControlHandler::ResolvedPath& Item = Resolved[Index];
		if (Item.Error.IsEmpty() && !Item.bIsDirectory && !Item.Filename.IsEmpty())
		{
			Filenames.Add(Item.Filename);
		}
	}

	TArray<FSourceControlState> States;
	FString QueryError;
	const bool bQueried = _SourceControlHandler::QueryStates(Filenames, true, States, QueryError);
	TMap<FString, FSourceControlState> StateByFilename;
	if (bQueried)
	{
		for (int32 Index = 0; Index < Filenames.Num(); ++Index)
		{
			StateByFilename.Add(Filenames[Index], States[Index]);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Files;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const _SourceControlHandler::ResolvedPath& Item = Resolved[Index];
		if (!Item.Error.IsEmpty())
		{
			Files.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, Item.Error))));
			continue;
		}
		if (Item.bIsDirectory)
		{
			Files.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::MakePathError(Item.Requested, TEXT("Directories are not supported")))));
			continue;
		}

		const FSourceControlState* State = StateByFilename.Find(Item.Filename);
		if (!State || !State->bIsValid)
		{
			TSharedPtr<FJsonObject> Json = _SourceControlHandler::MakePathError(
				Item.Requested,
				QueryError.IsEmpty() ? TEXT("Could not query source control state") : QueryError);
			Json->SetStringField(TEXT("filename"), Item.Filename);
			Files.Add(MakeShareable(new FJsonValueObject(Json)));
			continue;
		}

		Files.Add(MakeShareable(new FJsonValueObject(StateToJson(Item.Requested, *State))));
	}

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetArrayField(TEXT("files"), Files);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Files.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleGetHistory(const TSharedPtr<FJsonObject>& Params) const
{
	FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	Path.TrimStartAndEndInline();
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	const bool bHasMaxCount = Params.IsValid() && Params->HasField(TEXT("max_count"));
	const bool bHasLimit = Params.IsValid() && Params->HasField(TEXT("limit"));
	if (bHasMaxCount && bHasLimit
		&& FUnrealMCPUtils::GetIntParam(Params, TEXT("max_count"), 0)
			!= FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), 0))
	{
		return FUnrealMCPResult::Error(
			TEXT("AmbiguousLimit"), TEXT("pass either max_count or limit, not both"));
	}
	const int32 RawLimit = bHasMaxCount
		? FUnrealMCPUtils::GetIntParam(Params, TEXT("max_count"), _SourceControlHandler::DefaultHistoryCount)
		: FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), _SourceControlHandler::DefaultHistoryCount);
	if (RawLimit < 1 || RawLimit > _SourceControlHandler::MaxHistoryCount)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			bHasMaxCount
				? FString::Printf(TEXT("max_count must be between 1 and %d"), _SourceControlHandler::MaxHistoryCount)
				: FString::Printf(TEXT("limit must be between 1 and %d"), _SourceControlHandler::MaxHistoryCount));
	}
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	const int32 Limit = RawLimit;

	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	_SourceControlHandler::ResolvedPath Resolved;
	_SourceControlHandler::ResolvePath(Path, Resolved);
	if (!Resolved.Error.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Resolved.Error);
	}
	if (Resolved.bIsDirectory)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Directories are not supported"));
	}
	if (Resolved.Filename.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Could not resolve path to a source control filename"));
	}

	ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
	const TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> UpdateStatus = ISourceControlOperation::Create<FUpdateStatus>();
	UpdateStatus->SetUpdateHistory(true);
	const ECommandResult::Type Result = Provider.Execute(UpdateStatus, Resolved.Filename, EConcurrency::Synchronous);
	if (Result != ECommandResult::Succeeded)
	{
		const FString Errors = _SourceControlHandler::JoinResultErrors(UpdateStatus->GetResultInfo().ErrorMessages);
		return FUnrealMCPResult::Error(
			TEXT("HistoryFailed"),
			Errors.IsEmpty() ? TEXT("Could not query file history") : Errors);
	}

	const FSourceControlStatePtr State = Provider.GetState(Resolved.Filename, EStateCacheUsage::Use);
	if (!State.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("HistoryFailed"), TEXT("Could not read file history"));
	}

	const int32 HistorySize = State->GetHistorySize();
	const int32 Start = FMath::Clamp(Offset, 0, HistorySize);
	const int32 FetchedCount = FMath::Min(HistorySize, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Revisions;
	Revisions.Reserve(FMath::Max(0, FetchedCount - Start));
	for (int32 Index = Start; Index < FetchedCount; ++Index)
	{
		const TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe> Revision = State->GetHistoryItem(Index);
		if (Revision.IsValid())
		{
			Revisions.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::RevisionToJson(Revision))));
		}
	}

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetStringField(TEXT("path"), Path);
	Payload->SetStringField(TEXT("filename"), Resolved.Filename);
	Payload->SetNumberField(TEXT("revision_count"), Revisions.Num());
	Payload->SetNumberField(TEXT("total"), HistorySize);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Revisions.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Revisions.Num() < HistorySize);
	Payload->SetArrayField(TEXT("revisions"), Revisions);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSourceControlHandler::HandleGetOpened(const TSharedPtr<FJsonObject>& Params) const
{
	FString AvailableError;
	if (!EnsureAvailable(AvailableError))
	{
		return FUnrealMCPResult::Error(TEXT("SourceControlUnavailable"), AvailableError);
	}

	FString PathFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	PathFilter.TrimStartAndEndInline();
	_SourceControlHandler::OpenedFilter OpenedFilterValue;
	FString FilterError;
	if (!_SourceControlHandler::TryResolveOpenedFilter(PathFilter, OpenedFilterValue, FilterError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FilterError);
	}

	ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
	const FDateTime Started = FDateTime::Now();
	const TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> UpdateStatus = ISourceControlOperation::Create<FUpdateStatus>();
	UpdateStatus->SetGetOpenedOnly(true);
	const ECommandResult::Type Result = Provider.Execute(UpdateStatus, EConcurrency::Synchronous);
	if (Result != ECommandResult::Succeeded)
	{
		const FString Errors = _SourceControlHandler::JoinResultErrors(UpdateStatus->GetResultInfo().ErrorMessages);
		return FUnrealMCPResult::Error(
			TEXT("OpenedFailed"),
			Errors.IsEmpty() ? TEXT("Could not list opened files") : Errors);
	}

	TArray<FSourceControlStateRef> States = Provider.GetCachedStateByPredicate([&](const FSourceControlStateRef& State)
	{
		if (State->GetTimeStamp() < Started)
		{
			return false;
		}
		if (!(State->IsCheckedOut() || State->IsAdded() || State->IsDeleted()))
		{
			return false;
		}
		return _SourceControlHandler::MatchesOpenedFilter(State->GetFilename(), OpenedFilterValue);
	});
	States.Sort([](const FSourceControlStateRef& A, const FSourceControlStateRef& B)
	{
		return A->GetFilename() < B->GetFilename();
	});

	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 End = Limit > 0 ? FMath::Min(States.Num(), Offset + Limit) : States.Num();

	TArray<TSharedPtr<FJsonValue>> Files;
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Files.Add(MakeShareable(new FJsonValueObject(_SourceControlHandler::OpenedStateToJson(States[Index]))));
	}

	TSharedPtr<FJsonObject> Payload = ProviderToJson();
	Payload->SetStringField(TEXT("path"), PathFilter);
	Payload->SetNumberField(TEXT("total"), States.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Files.Num());
	Payload->SetBoolField(TEXT("truncated"), End < States.Num());
	Payload->SetArrayField(TEXT("files"), Files);
	return FUnrealMCPResult::Ok(Payload);
}

#include "Handlers/Assets/UnrealMCPSourceControlHandlerTools.inl"
