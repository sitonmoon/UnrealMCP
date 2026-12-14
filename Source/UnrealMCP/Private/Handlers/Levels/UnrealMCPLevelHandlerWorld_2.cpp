// Level audit and world-build methods split out of UnrealMCPLevelHandlerWorld.cpp.

#include "Handlers/Levels/UnrealMCPLevelHandler.h"
#include "Handlers/Levels/UnrealMCPLevelHandlerShared.h"

#include "Misc/App.h"

namespace _LevelHandlerWorld2
{
	const TArray<FString>& LevelSummaryFields()
	{
		static const TArray<FString> Fields = {
			TEXT("package"),
			TEXT("name"),
			TEXT("is_current"),
			TEXT("is_visible"),
			TEXT("is_locked"),
			TEXT("is_dirty"),
			TEXT("actor_count"),
			TEXT("component_count"),
			TEXT("bounds"),
			TEXT("has_level_script"),
			TEXT("level_script"),
			TEXT("package_size"),
			TEXT("class_counts"),
		};
		return Fields;
	}

	TArray<TSharedPtr<FJsonValue>> StringArray(const TArray<FString>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (const FString& Value : Values)
		{
			Rows.Add(MakeShareable(new FJsonValueString(Value)));
		}
		return Rows;
	}

	struct FClassCount
	{
		FString ClassName;
		int32 Count = 0;
	};

	struct FLevelSummary
	{
		FString Package;
		FString Name;
		bool bCurrent = false;
		bool bVisible = true;
		bool bLocked = false;
		bool bDirty = false;
		int32 ActorCount = 0;
		int32 ComponentCount = 0;
		bool bBoundsValid = false;
		FVector BoundsCenter = FVector::ZeroVector;
		FVector BoundsExtent = FVector::ZeroVector;
		bool bHasLevelScript = false;
		FString LevelScript;
		int64 PackageSize = 0;
		TMap<FString, int32> ClassCounts;
	};
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleGetSummary(const TSharedPtr<FJsonObject>& Params) const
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

	int32 Offset = 0;
	int32 Limit = 0;
	const FUnrealMCPResult Page = _LevelHandler::ReadPage(
		Params, 50, 2000, TEXT("offset"), TEXT("limit"), Offset, Limit);
	if (!Page.bOk)
	{
		return Page;
	}
	const int32 TopClasses = FUnrealMCPUtils::GetIntParam(Params, TEXT("top_classes"), 20);
	if (TopClasses < 0 || TopClasses > 100)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("top_classes must be from 0 to 100"));
	}
	const bool bIncludeComponents =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_components"), false);
	const bool bIncludeBounds =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_bounds"), false);
	const bool bIncludeLevelClasses =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_level_classes"), false);
	const bool bIncludePackageSize =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_package_size"), false);
	int32 MaxActors = 200000;
	double MaxSeconds = 15.0;
	FUnrealMCPResult RangeError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_actors"), 200000, 1, 200000, MaxActors, RangeError)
		|| !FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 15.0, 0.1, 120.0, MaxSeconds, RangeError))
	{
		return RangeError;
	}

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(
		Params, TEXT("fields"), _LevelHandlerWorld2::LevelSummaryFields(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;
	TArray<_LevelHandlerWorld2::FLevelSummary> Summaries;
	TMap<FString, int32> ClassCounts;
	int32 ScannedActors = 0;
	int32 TotalActors = 0;
	FString StoppedReason;

	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (FilterLevel && Level != FilterLevel))
		{
			continue;
		}
		_LevelHandlerWorld2::FLevelSummary Summary;
		UPackage* Package = Level->GetOutermost();
		Summary.Package = Package ? Package->GetName() : FString();
		Summary.Name = FPackageName::GetShortName(Summary.Package);
		Summary.bCurrent = World->GetCurrentLevel() == Level;
		Summary.bVisible = FLevelUtils::IsLevelVisible(Level);
		Summary.bLocked = FLevelUtils::IsLevelLocked(Level);
		Summary.bDirty = Package && Package->IsDirty();
		if (const ULevelScriptBlueprint* LevelScript = Level->GetLevelScriptBlueprint(true))
		{
			Summary.bHasLevelScript = true;
			Summary.LevelScript = LevelScript->GetPathName();
		}
		if (bIncludePackageSize && Package)
		{
			FString PackageFilename;
			if (FPackageName::DoesPackageExist(
				Package->GetName(), nullptr, &PackageFilename))
			{
				Summary.PackageSize = IFileManager::Get().FileSize(*PackageFilename);
			}
		}
		FBox Bounds(ForceInit);

		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			if (ScannedActors >= MaxActors || FPlatformTime::Seconds() > Deadline)
			{
				StoppedReason = ScannedActors >= MaxActors ? TEXT("actors") : TEXT("time");
				break;
			}
			++ScannedActors;
			++TotalActors;
			++Summary.ActorCount;
			const FString ClassName = Actor->GetClass() ? Actor->GetClass()->GetName() : FString();
			int32& Count = ClassCounts.FindOrAdd(ClassName);
			++Count;
			int32& LevelCount = Summary.ClassCounts.FindOrAdd(ClassName);
			++LevelCount;
			if (bIncludeComponents)
			{
				Summary.ComponentCount += Actor->GetComponents().Num();
			}
			if (bIncludeBounds)
			{
				FVector Origin = FVector::ZeroVector;
				FVector Extent = FVector::ZeroVector;
				Actor->GetActorBounds(false, Origin, Extent);
				Bounds += FBox(Origin - Extent, Origin + Extent);
			}
		}
		if (Bounds.IsValid)
		{
			Summary.bBoundsValid = true;
			Summary.BoundsCenter = Bounds.GetCenter();
			Summary.BoundsExtent = Bounds.GetExtent();
		}
		Summaries.Add(Summary);
		if (!StoppedReason.IsEmpty())
		{
			break;
		}
	}

	Summaries.Sort([](
		const _LevelHandlerWorld2::FLevelSummary& Left,
		const _LevelHandlerWorld2::FLevelSummary& Right)
	{
		return Left.Package < Right.Package;
	});
	TArray<_LevelHandlerWorld2::FClassCount> Classes;
	Classes.Reserve(ClassCounts.Num());
	for (const TPair<FString, int32>& Pair : ClassCounts)
	{
		_LevelHandlerWorld2::FClassCount Row;
		Row.ClassName = Pair.Key;
		Row.Count = Pair.Value;
		Classes.Add(Row);
	}
	Classes.Sort([](
		const _LevelHandlerWorld2::FClassCount& Left,
		const _LevelHandlerWorld2::FClassCount& Right)
	{
		return Left.Count != Right.Count ? Left.Count > Right.Count : Left.ClassName < Right.ClassName;
	});
	const int32 ClassLimit = TopClasses == 0 ? 500 : TopClasses;

	const int32 Total = Summaries.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> LevelRows;
	LevelRows.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const _LevelHandlerWorld2::FLevelSummary& Summary = Summaries[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("package"), Summary.Package);
		Row->SetStringField(TEXT("name"), Summary.Name);
		Row->SetBoolField(TEXT("is_current"), Summary.bCurrent);
		Row->SetBoolField(TEXT("is_visible"), Summary.bVisible);
		Row->SetBoolField(TEXT("is_locked"), Summary.bLocked);
		Row->SetBoolField(TEXT("is_dirty"), Summary.bDirty);
		Row->SetNumberField(TEXT("actor_count"), Summary.ActorCount);
		Row->SetNumberField(TEXT("component_count"), Summary.ComponentCount);
		Row->SetBoolField(TEXT("has_level_script"), Summary.bHasLevelScript);
		if (Summary.bHasLevelScript)
		{
			Row->SetStringField(TEXT("level_script"), Summary.LevelScript);
		}
		Row->SetNumberField(TEXT("package_size"), Summary.PackageSize);
		if (bIncludeLevelClasses)
		{
			TArray<TPair<FString, int32>> LevelClasses;
			LevelClasses.Reserve(Summary.ClassCounts.Num());
			for (const TPair<FString, int32>& Pair : Summary.ClassCounts)
			{
				LevelClasses.Add(Pair);
			}
			LevelClasses.Sort([](const TPair<FString, int32>& Left, const TPair<FString, int32>& Right)
			{
				return Left.Value != Right.Value ? Left.Value > Right.Value : Left.Key < Right.Key;
			});
			TArray<TSharedPtr<FJsonValue>> LevelClassRows;
			for (int32 ClassIndex = 0;
				ClassIndex < LevelClasses.Num() && ClassIndex < ClassLimit;
				++ClassIndex)
			{
				TSharedPtr<FJsonObject> ClassRow = MakeShared<FJsonObject>();
				ClassRow->SetStringField(TEXT("class"), LevelClasses[ClassIndex].Key);
				ClassRow->SetNumberField(TEXT("count"), LevelClasses[ClassIndex].Value);
				LevelClassRows.Add(MakeShareable(new FJsonValueObject(ClassRow)));
			}
			Row->SetArrayField(TEXT("class_counts"), LevelClassRows);
			Row->SetNumberField(TEXT("class_counts_total"), LevelClasses.Num());
			Row->SetBoolField(
				TEXT("class_counts_truncated"), LevelClasses.Num() > LevelClassRows.Num());
		}
		if (Summary.bBoundsValid)
		{
			TSharedPtr<FJsonObject> Bounds = MakeShared<FJsonObject>();
			Bounds->SetObjectField(TEXT("center"), FUnrealMCPUtils::VectorToJson(Summary.BoundsCenter));
			Bounds->SetObjectField(TEXT("extent"), FUnrealMCPUtils::VectorToJson(Summary.BoundsExtent));
			Row->SetObjectField(TEXT("bounds"), Bounds);
		}
		LevelRows.Add(MakeShareable(new FJsonValueObject(
			Fields.bAll ? Row : FUnrealMCPUtils::ProjectObject(Row, Fields))));
	}

	TArray<TSharedPtr<FJsonValue>> ClassRows;
	for (int32 Index = 0; Index < Classes.Num() && Index < ClassLimit; ++Index)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("class"), Classes[Index].ClassName);
		Row->SetNumberField(TEXT("count"), Classes[Index].Count);
		ClassRows.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> SummaryPayload = MakeShared<FJsonObject>();
	SummaryPayload->SetStringField(
		TEXT("map_package"), World->GetOutermost() ? World->GetOutermost()->GetName() : FString());
	SummaryPayload->SetStringField(
		TEXT("current_level"),
		World->GetCurrentLevel() && World->GetCurrentLevel()->GetOutermost()
			? World->GetCurrentLevel()->GetOutermost()->GetName()
			: FString());
	SummaryPayload->SetBoolField(TEXT("world_composition"), World->WorldComposition != nullptr);
	SummaryPayload->SetArrayField(TEXT("levels"), LevelRows);
	SummaryPayload->SetNumberField(TEXT("levels_total"), Total);
	SummaryPayload->SetNumberField(TEXT("levels_offset"), Start);
	SummaryPayload->SetNumberField(TEXT("levels_limit"), Limit);
	SummaryPayload->SetNumberField(TEXT("levels_count"), LevelRows.Num());
	SummaryPayload->SetBoolField(TEXT("levels_truncated"), End < Total);
	SummaryPayload->SetArrayField(TEXT("class_counts"), ClassRows);
	SummaryPayload->SetNumberField(TEXT("classes_total"), Classes.Num());
	SummaryPayload->SetBoolField(TEXT("class_counts_truncated"), Classes.Num() > ClassRows.Num());
	SummaryPayload->SetNumberField(TEXT("actors_total"), TotalActors);
	SummaryPayload->SetNumberField(TEXT("actors_counted"), ScannedActors);
	SummaryPayload->SetNumberField(TEXT("scanned_actors"), ScannedActors);
	SummaryPayload->SetNumberField(TEXT("max_actors"), MaxActors);
	SummaryPayload->SetBoolField(TEXT("scan_truncated"), !StoppedReason.IsEmpty());
	SummaryPayload->SetBoolField(TEXT("total_exact"), StoppedReason.IsEmpty());
	SummaryPayload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	SummaryPayload->SetNumberField(TEXT("max_seconds"), MaxSeconds);
	SummaryPayload->SetNumberField(
		TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	SummaryPayload->SetBoolField(TEXT("include_components"), bIncludeComponents);
	SummaryPayload->SetBoolField(TEXT("include_bounds"), bIncludeBounds);
	SummaryPayload->SetBoolField(TEXT("include_level_classes"), bIncludeLevelClasses);
	SummaryPayload->SetBoolField(TEXT("include_package_size"), bIncludePackageSize);
	return FUnrealMCPResult::Ok(SummaryPayload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleBuildHLODAll(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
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
	AWorldSettings* Settings = World->GetWorldSettings();
	if (!Settings || !Settings->bEnableHierarchicalLODSystem)
	{
		return FUnrealMCPResult::Error(
			TEXT("HLODDisabled"),
			TEXT("World Settings has bEnableHierarchicalLODSystem off"));
	}
	TArray<FString> HiddenLevels;
	for (ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
	{
		if (StreamingLevel && !FLevelUtils::IsStreamingLevelVisibleInEditor(StreamingLevel))
		{
			HiddenLevels.Add(StreamingLevel->GetWorldAssetPackageName());
		}
	}
	if (HiddenLevels.Num() > 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetArrayField(
			TEXT("levels"), _LevelHandlerWorld2::StringArray(HiddenLevels));
		Details->SetStringField(
			TEXT("hint"), TEXT("Show hidden streaming levels before running the full HLOD build"));
		return FUnrealMCPResult::Error(
			TEXT("LevelHidden"),
			TEXT("Hidden streaming levels must be visible before the full HLOD build"),
			Details);
	}

	const double Started = FPlatformTime::Seconds();
	bool bCompleted = false;
	{
		TGuardValue<bool> Unattended(GIsRunningUnattendedScript, true);
		bCompleted = FEditorBuildUtils::EditorBuild(
			World, FBuildOptions::BuildHierarchicalLOD, false);
	}
	const double ElapsedMs = (FPlatformTime::Seconds() - Started) * 1000.0;

	TMap<int32, int32> LODCounts;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level)
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (const ALODActor* LODActor = Cast<ALODActor>(Actor))
			{
				int32& Count = LODCounts.FindOrAdd(LODActor->LODLevel);
				++Count;
			}
		}
	}
	TArray<TSharedPtr<FJsonValue>> LODRows;
	for (const TPair<int32, int32>& Pair : LODCounts)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("lod_level"), Pair.Key);
		Row->SetNumberField(TEXT("count"), Pair.Value);
		LODRows.Add(MakeShareable(new FJsonValueObject(Row)));
	}
	int32 ClusterCount = 0;
	for (const TPair<int32, int32>& Pair : LODCounts)
	{
		ClusterCount += Pair.Value;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("completed"), bCompleted);
	Payload->SetBoolField(TEXT("undo_cleared"), true);
	Payload->SetNumberField(TEXT("elapsed_ms"), ElapsedMs);
	Payload->SetNumberField(TEXT("clusters"), ClusterCount);
	Payload->SetArrayField(TEXT("hlod_levels"), LODRows);
	Payload->SetBoolField(TEXT("dirty"), true);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	if (!bCompleted)
	{
		return FUnrealMCPResult::Error(
			TEXT("HLODBuildFailed"), TEXT("The full HLOD build did not complete"), Payload);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleRepointStreaming(
	const TSharedPtr<FJsonObject>& Params) const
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
	const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
	const FString NewPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (LevelPath.IsEmpty() || NewPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("level and path are required"));
	}

	FString Code;
	FString Error;
	ULevelStreaming* StreamingLevel =
		_LevelHandler::FindStreaming(World, LevelPath, Code, Error);
	if (!StreamingLevel)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FString AssetError;
	TArray<FString> Suggestions;
	const FAssetData AssetData =
		FUnrealMCPUtils::FindAssetData(NewPath, AssetError, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			AssetError.IsEmpty() ? TEXT("The destination map was not found") : AssetError,
			FUnrealMCPUtils::AssetNotFoundDetails(NewPath, Suggestions));
	}
	if (AssetData.AssetClass != UWorld::StaticClass()->GetFName())
	{
		return FUnrealMCPResult::Error(
			TEXT("WrongAssetType"),
			FString::Printf(TEXT("'%s' is not a World"), *NewPath));
	}
	const FString PreviousPackage = StreamingLevel->GetWorldAssetPackageName();
	const FString NewPackage = AssetData.PackageName.ToString();
	if (PreviousPackage.Equals(NewPackage, ESearchCase::IgnoreCase))
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("previous"), PreviousPackage);
		Payload->SetStringField(TEXT("path"), NewPackage);
		Payload->SetStringField(TEXT("class"), StreamingLevel->GetClass()->GetPathName());
		Payload->SetBoolField(TEXT("changed"), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	FScopedTransaction Transaction(
		NSLOCTEXT("UnrealMCP", "RepointStreaming", "Repoint Streaming Level"));
	StreamingLevel->Modify();
	StreamingLevel->SetWorldAsset(
		TSoftObjectPtr<UWorld>(FSoftObjectPath(NewPackage)));
	if (World->PersistentLevel)
	{
		World->PersistentLevel->Modify();
		World->PersistentLevel->MarkPackageDirty();
	}
	_LevelHandler::RedrawEditorViewports();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("previous"), PreviousPackage);
	Payload->SetStringField(TEXT("path"), NewPackage);
	Payload->SetStringField(TEXT("class"), StreamingLevel->GetClass()->GetPathName());
	Payload->SetBoolField(TEXT("changed"), true);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleCancelNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Navigation)
	{
		return FUnrealMCPResult::Error(
			TEXT("NavigationUnavailable"), TEXT("The world has no navigation system"));
	}
	const bool bWasBuilding = UNavigationSystemV1::IsNavigationBeingBuilt(World);
	Navigation->CancelBuild();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("cancelled"), true);
	Payload->SetBoolField(TEXT("was_building"), bWasBuilding);
	Payload->SetBoolField(TEXT("building"), UNavigationSystemV1::IsNavigationBeingBuilt(World));
	return FUnrealMCPResult::Ok(Payload);
}
