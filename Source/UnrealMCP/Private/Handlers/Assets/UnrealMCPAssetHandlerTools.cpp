// Methods split out of UnrealMCPAssetHandler.cpp as an independent translation unit.
#include "Handlers/Assets/UnrealMCPAssetHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetViewUtils.h"
#include "CollectionManagerModule.h"
#include "ICollectionManager.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "EditorBuildUtils.h"
#include "Engine/Engine.h"
#include "Engine/Blueprint.h"
#include "Engine/DataTable.h"
#include "Engine/Level.h"
#include "LevelSequence.h"
#include "Engine/UserDefinedEnum.h"
#include "Engine/UserDefinedStruct.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "Factories/Factory.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Engine/LevelStreaming.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/World.h"
#include "ISourceControlState.h"
#include "IContentBrowserSingleton.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "SourceControlOperations.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Assets/UnrealMCPAssetHandlerShared.h"

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSearch(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"), TEXT("/Game"));
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString QueryFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("query"));
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	if (Limit == 0)
	{
		Limit = 1;
	}
	const bool bRecursive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("recursive"), true);
	bool bFilterRedirector = false;
	bool bRedirectorValue = false;
	if (Params.IsValid() && Params->HasField(TEXT("redirector")))
	{
		bRedirectorValue = FUnrealMCPUtils::GetBoolParam(Params, TEXT("redirector"), false);
		bFilterRedirector = true;
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), FUnrealMCPUtils::GetAssetDataFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	FARFilter Filter;
	Filter.bRecursivePaths = bRecursive;
	Filter.bRecursiveClasses = true;

	FString PackagePath = Path;
	PackagePath.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (!PackagePath.StartsWith(TEXT("/")))
	{
		PackagePath = TEXT("/Game/") + PackagePath;
	}
	if (PackagePath.Contains(TEXT(".")))
	{
		PackagePath = FPackageName::GetLongPackagePath(PackagePath);
	}
	Filter.PackagePaths.Add(*PackagePath);

	if (!ClassName.IsEmpty())
	{
		FString ClassError;
		if (UClass* Class = FUnrealMCPUtils::ResolveClass(ClassName, ClassError))
		{
			Filter.ClassNames.Add(Class->GetFName());
		}
		else
		{
			Filter.ClassNames.Add(*ClassName);
		}
	}

	if (Params.IsValid() && Params->HasField(TEXT("tags")))
	{
		const TSharedPtr<FJsonObject> Tags = FUnrealMCPUtils::GetObjectParam(Params, TEXT("tags"));
		if (!Tags.IsValid())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tags must be an object of strings"));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Tags->Values)
		{
			FString TagValue;
			if (!Pair.Value.IsValid() || !Pair.Value->TryGetString(TagValue))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("Tag '%s' must be a string"), *Pair.Key));
			}
			Filter.TagsAndValues.Add(FName(*Pair.Key), TOptional<FString>(TagValue));
		}
	}

	TArray<FAssetData> Assets;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.GetAssets(Filter, Assets);

	const double ScanStartSeconds = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 30.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double DeadlineSeconds = ScanStartSeconds + MaxSeconds;
	int32 ScannedAssets = 0;
	FString StoppedReason;

	TArray<FAssetData> Matched;
	Matched.Reserve(Assets.Num());
	const auto MatchesQuery = [&QueryFilter](const FString& Value)
	{
		if (QueryFilter.Contains(TEXT("*")) || QueryFilter.Contains(TEXT("?")))
		{
			return Value.MatchesWildcard(QueryFilter);
		}
		return Value.Contains(QueryFilter, ESearchCase::IgnoreCase);
	};
	for (const FAssetData& Asset : Assets)
	{
		++ScannedAssets;
		if ((ScannedAssets & 0x3F) == 0)
		{
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				StoppedReason = TEXT("cancelled");
				break;
			}
			if (FPlatformTime::Seconds() > DeadlineSeconds)
			{
				StoppedReason = TEXT("time");
				break;
			}
		}
		if (bFilterRedirector && (Asset.AssetClass == TEXT("ObjectRedirector")) != bRedirectorValue)
		{
			continue;
		}
		if (!QueryFilter.IsEmpty())
		{
			if (!MatchesQuery(Asset.AssetName.ToString()) && !MatchesQuery(Asset.PackageName.ToString()))
			{
				continue;
			}
		}
		if (!NameFilter.IsEmpty())
		{
			const FString AssetName = Asset.AssetName.ToString();
			if (NameFilter.Contains(TEXT("*")) || NameFilter.Contains(TEXT("?")))
			{
				if (!AssetName.MatchesWildcard(NameFilter))
				{
					continue;
				}
			}
			else if (!AssetName.Contains(NameFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
		}
		Matched.Add(Asset);
	}

	Matched.Sort([](const FAssetData& Left, const FAssetData& Right)
	{
		return Left.ObjectPath.LexicalLess(Right.ObjectPath);
	});

	TArray<TSharedPtr<FJsonValue>> JsonAssets;
	const int32 End = FMath::Min(Matched.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		JsonAssets.Add(MakeShareable(new FJsonValueObject(FUnrealMCPUtils::AssetDataToJson(Matched[Index], false, &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), JsonAssets.Num());
	Payload->SetBoolField(TEXT("truncated"), Matched.Num() > End || !StoppedReason.IsEmpty());
	Payload->SetArrayField(TEXT("assets"), JsonAssets);
	Payload->SetNumberField(TEXT("scanned_assets"), ScannedAssets);
	Payload->SetBoolField(TEXT("scan_truncated"), !StoppedReason.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), StoppedReason.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"),
		(FPlatformTime::Seconds() - ScanStartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleExists(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	IAssetRegistry& Registry = _AssetHandler::GetAssetRegistry();
	FAssetData AssetData;
	if (!Parsed.RawAssetName.IsEmpty() && Parsed.RawAssetName != Parsed.AssetName)
	{
		AssetData = Registry.GetAssetByObjectPath(*(Parsed.PackageName + TEXT(".") + Parsed.RawAssetName));
	}
	if (!AssetData.IsValid())
	{
		AssetData = Registry.GetAssetByObjectPath(*Parsed.ObjectPath);
	}
	const bool bExists = AssetData.IsValid() || FPackageName::DoesPackageExist(Parsed.PackageName);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("exists"), bExists);
	Payload->SetStringField(TEXT("object_path"), AssetData.IsValid() ? AssetData.ObjectPath.ToString() : Parsed.ObjectPath);
	Payload->SetStringField(TEXT("package_name"), Parsed.PackageName);
	Payload->SetStringField(TEXT("class"), AssetData.IsValid() ? AssetData.AssetClass.ToString() : FString());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	FString Error;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	const bool bIncludeTags = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_tags"), false);
	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::AssetDataToJson(AssetData, bIncludeTags);
	const bool bRedirector = AssetData.AssetClass == TEXT("ObjectRedirector");
	Payload->SetBoolField(TEXT("redirector"), bRedirector);
	if (bRedirector)
	{
		// Read the registry tag first; loading a redirector can pull in its destination asset.
		FString DestinationPath;
		FString DestinationClass;
		FString DestinationText;
		if (AssetData.GetTagValue(FName(TEXT("DestinationObject")), DestinationText))
		{
			FString ClassName;
			FString ObjectPath;
			if (FPackageName::ParseExportTextPath(DestinationText, &ClassName, &ObjectPath))
			{
				DestinationPath = ObjectPath;
				DestinationClass = ClassName;
			}
		}
		if (DestinationPath.IsEmpty())
		{
			if (UObject* Asset = AssetData.GetAsset())
			{
				if (UObjectRedirector* Redirector = Cast<UObjectRedirector>(Asset))
				{
					if (Redirector->DestinationObject)
					{
						DestinationPath = Redirector->DestinationObject->GetPathName();
						DestinationClass = Redirector->DestinationObject->GetClass()->GetName();
					}
				}
			}
		}
		if (UClass* Class = AssetData.GetClass())
		{
			Payload->SetStringField(TEXT("native_class"), Class->GetPathName());
			if (Class->GetSuperClass())
			{
				Payload->SetStringField(TEXT("super_class"), Class->GetSuperClass()->GetPathName());
			}
		}
		Payload->SetStringField(TEXT("redirector_destination"), DestinationPath);
		Payload->SetStringField(TEXT("redirector_destination_class"), DestinationClass);
		Payload->SetStringField(TEXT("resolved_object_path"), DestinationPath);
		Payload->SetStringField(TEXT("resolved_class"), DestinationClass);
	}
	else if (UObject* Asset = AssetData.GetAsset())
	{
		Payload->SetStringField(TEXT("native_class"), Asset->GetClass()->GetPathName());
		if (UClass* Class = Cast<UClass>(Asset))
		{
			if (Class->GetSuperClass())
			{
				Payload->SetStringField(TEXT("super_class"), Class->GetSuperClass()->GetPathName());
			}
		}
		else if (Asset->GetClass()->GetSuperClass())
		{
			Payload->SetStringField(TEXT("super_class"), Asset->GetClass()->GetSuperClass()->GetPathName());
		}
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleLocate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const bool bOpenEditor = FUnrealMCPUtils::GetBoolParam(Params, TEXT("open_editor"), false);

	FString Error;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	TArray<FAssetData> Assets;
	Assets.Add(AssetData);
	ContentBrowserModule.Get().SyncBrowserToAssets(Assets, false, true);

	bool bOpened = false;
	if (bOpenEditor)
	{
		if (UObject* Asset = AssetData.GetAsset())
		{
			if (GEditor)
			{
				if (UAssetEditorSubsystem* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
				{
					bOpened = AssetEditor->OpenEditorForAsset(Asset);
				}
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::AssetDataToJson(AssetData, false);
	Payload->SetBoolField(TEXT("synced_content_browser"), true);
	Payload->SetBoolField(TEXT("opened_editor"), bOpened);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetReferences(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString Direction = FUnrealMCPUtils::GetStringParam(Params, TEXT("direction"), TEXT("both")).ToLower();
	const FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"), TEXT("all")).ToLower();
	int32 MaxDepth = 1;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 1, 1, 8, MaxDepth, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	if (Limit == 0)
	{
		Limit = 1;
	}
	double MaxSeconds = 5.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.1, 30.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 MaxNodes = 20000;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 20000, 1, 200000, MaxNodes, ParamReadError2))
	{
		return ParamReadError2;
	}
	const double ScanStartSeconds = FPlatformTime::Seconds();
	const double ScanDeadline = ScanStartSeconds + MaxSeconds;

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _AssetHandler::ReferenceFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	FString Error;
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	UE::AssetRegistry::EDependencyQuery QueryFlags = UE::AssetRegistry::EDependencyQuery::NoRequirements;
	if (Kind == TEXT("hard"))
	{
		QueryFlags = UE::AssetRegistry::EDependencyQuery::Hard;
	}
	else if (Kind == TEXT("soft"))
	{
		QueryFlags = UE::AssetRegistry::EDependencyQuery::Soft;
	}

	const FName RootPackage = AssetData.PackageName;
	auto ItemsToJson = [Offset, Limit, &Fields](const TArray<_AssetHandler::ReferenceItem>& Items) -> TArray<TSharedPtr<FJsonValue>>
	{
		TArray<TSharedPtr<FJsonValue>> Results;
		const int32 End = FMath::Min(Items.Num(), Offset + Limit);
		for (int32 Index = Offset; Index < End; ++Index)
		{
			const _AssetHandler::ReferenceItem& Item = Items[Index];
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			if (Fields.Matches(TEXT("package_name")))
			{
				Json->SetStringField(TEXT("package_name"), Item.PackageName.ToString());
			}
			if (Fields.Matches(TEXT("object_path")))
			{
				Json->SetStringField(TEXT("object_path"), Item.ObjectPath);
			}
			if (Fields.Matches(TEXT("class")))
			{
				Json->SetStringField(TEXT("class"), Item.ClassName);
			}
			if (Fields.Matches(TEXT("depth")))
			{
				Json->SetNumberField(TEXT("depth"), Item.Depth);
			}
			if (Fields.Matches(TEXT("hard")))
			{
				Json->SetBoolField(TEXT("hard"), Item.bHard);
			}
			if (Fields.Matches(TEXT("soft")))
			{
				Json->SetBoolField(TEXT("soft"), !Item.bHard);
			}
			if (Fields.Matches(TEXT("game")))
			{
				Json->SetBoolField(TEXT("game"), Item.bGame);
			}
			Results.Add(MakeShareable(new FJsonValueObject(Json)));
		}
		return Results;
	};

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("package_name"), RootPackage.ToString());
	Payload->SetStringField(TEXT("object_path"), AssetData.ObjectPath.ToString());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	int32 ScannedPackages = 0;
	FString StoppedReason;
	bool bScanTruncated = false;
	auto AddReferenceSet = [&Payload, &ItemsToJson, Offset, Limit, &ScannedPackages, &StoppedReason, &bScanTruncated](
		const TCHAR* Key,
		const TArray<_AssetHandler::ReferenceItem>& Items,
		const _AssetHandler::ReferenceScan& Scan)
	{
		Payload->SetArrayField(Key, ItemsToJson(Items));
		Payload->SetNumberField(FString(Key) + TEXT("_total"), Items.Num());
		Payload->SetNumberField(FString(Key) + TEXT("_count"), FMath::Max(0, FMath::Min(Items.Num() - Offset, Limit)));
		Payload->SetBoolField(FString(Key) + TEXT("_truncated"), Items.Num() > Offset + Limit);
		Payload->SetBoolField(FString(Key) + TEXT("_scan_truncated"), !Scan.StoppedReason.IsEmpty());
		ScannedPackages += Scan.ScannedPackages;
		if (StoppedReason.IsEmpty())
		{
			StoppedReason = Scan.StoppedReason;
		}
		bScanTruncated |= !Scan.StoppedReason.IsEmpty();
	};
	auto RunScan = [&](bool bInReferencers, const TCHAR* Key)
	{
		_AssetHandler::ReferenceScan Scan;
		Scan.Deadline = ScanDeadline;
		Scan.MaxNodes = MaxNodes;
		const TArray<_AssetHandler::ReferenceItem> Items =
			_AssetHandler::CollectReferences(RootPackage, bInReferencers, MaxDepth, QueryFlags, &Scan);
		AddReferenceSet(Key, Items, Scan);
	};
	if (Direction == TEXT("referencers") || Direction == TEXT("both"))
	{
		RunScan(true, TEXT("referencers"));
	}
	if (Direction == TEXT("dependencies") || Direction == TEXT("both"))
	{
		RunScan(false, TEXT("dependencies"));
	}
	Payload->SetNumberField(TEXT("scanned_packages"), ScannedPackages);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - ScanStartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetReferenceReport(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString Direction = FUnrealMCPUtils::GetStringParam(Params, TEXT("direction"), TEXT("referencers")).ToLower();
	if (Direction != TEXT("referencers") && Direction != TEXT("dependencies"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("direction must be referencers or dependencies"));
	}
	int32 MaxDepth = 1;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 1, 1, 3, MaxDepth, ParamReadError0))
	{
		return ParamReadError0;
	}
	const bool bIgnoreLabels = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_labels"), true);
	int32 Limit = 200;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 200, 0, 2000, Limit, LimitError))
	{
		return LimitError;
	}
	if (Limit == 0)
	{
		Limit = 1;
	}
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 BlockingOffset = 0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("blocking_offset"), 0, 0, MAX_int32, BlockingOffset, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 BlockingLimit = 50;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("blocking_limit"), 50, 1, 500, BlockingLimit, ParamReadError2))
	{
		return ParamReadError2;
	}
	double MaxSeconds = 5.0;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.1, 30.0, MaxSeconds, ParamReadError3))
	{
		return ParamReadError3;
	}
	int32 MaxNodes = 20000;
	FUnrealMCPResult ParamReadError4;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 20000, 1, 200000, MaxNodes, ParamReadError4))
	{
		return ParamReadError4;
	}
	const double ScanStartSeconds = FPlatformTime::Seconds();

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _AssetHandler::ReferenceReportFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	FString Error;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const bool bCheckMissing = FUnrealMCPUtils::GetBoolParam(
		Params, TEXT("check_missing"), false);
	int32 MissingLimit = 2000;
	FUnrealMCPResult MissingRangeError;
	if (!FUnrealMCPUtils::ReadIntRange(
		Params, TEXT("missing_limit"), 2000, 0, 20000, MissingLimit, MissingRangeError))
	{
		return MissingRangeError;
	}
	if (MissingLimit == 0)
	{
		MissingLimit = 20000;
	}
	const bool bReferencers = Direction == TEXT("referencers");
	_AssetHandler::ReferenceScan Scan;
	Scan.Deadline = ScanStartSeconds + MaxSeconds;
	Scan.MaxNodes = MaxNodes;
	const TArray<_AssetHandler::ReferenceItem> Items = _AssetHandler::CollectReferences(
		AssetData.PackageName,
		bReferencers,
		MaxDepth,
		UE::AssetRegistry::EDependencyQuery::NoRequirements,
		&Scan);

	int32 HardCount = 0;
	int32 SoftCount = 0;
	int32 LabelCount = 0;
	int32 RedirectorCount = 0;
	int32 EditorOnlyCount = 0;
	int32 BlockingCount = 0;
	int32 MissingCount = 0;
	int32 MissingChecked = 0;
	bool bMissingTruncated = false;
	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> BlockingPackages;
	TArray<TSharedPtr<FJsonValue>> MissingPackages;
	_AssetHandler::LabelCache LabelCache;

	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		const _AssetHandler::ReferenceItem& Item = Items[Index];
		const _AssetHandler::ReferenceClassification Classification =
			_AssetHandler::ClassifyReference(
				AssetData.PackageName,
				Item.PackageName,
				Item.bHard,
				bIgnoreLabels,
				&Item.AssetData,
				&LabelCache);
		if (Classification.Category == TEXT("hard"))
		{
			++HardCount;
		}
		else if (Classification.Category == TEXT("soft"))
		{
			++SoftCount;
		}
		else if (Classification.Category == TEXT("label_only"))
		{
			++LabelCount;
		}
		else if (Classification.Category == TEXT("redirector"))
		{
			++RedirectorCount;
		}
		else if (Classification.Category == TEXT("editor_only"))
		{
			++EditorOnlyCount;
		}
		if (Classification.bBlocking)
		{
			if (BlockingCount >= BlockingOffset && BlockingCount < BlockingOffset + BlockingLimit)
			{
				BlockingPackages.Add(MakeShareable(new FJsonValueString(Item.PackageName.ToString())));
			}
			++BlockingCount;
		}

		bool bExists = true;
		if (bCheckMissing)
		{
			if (MissingChecked >= MissingLimit)
			{
				bMissingTruncated = true;
			}
			else
			{
				++MissingChecked;
				const FString PackageName = Item.PackageName.ToString();
				// Native script modules have no .uasset on disk but are always available.
				bExists = PackageName.StartsWith(TEXT("/Script/"))
					|| FPackageName::DoesPackageExist(PackageName);
				if (!bExists)
				{
					++MissingCount;
					if (MissingPackages.Num() < 100)
					{
						MissingPackages.Add(
							MakeShareable(new FJsonValueString(Item.PackageName.ToString())));
					}
				}
			}
		}

		if (Index < Offset || Index >= Offset + Limit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("package_name")))
		{
			Row->SetStringField(TEXT("package_name"), Item.PackageName.ToString());
		}
		if (Fields.Matches(TEXT("object_path")))
		{
			Row->SetStringField(TEXT("object_path"), Item.ObjectPath);
		}
		if (Fields.Matches(TEXT("class")))
		{
			Row->SetStringField(TEXT("class"), Item.ClassName);
		}
		if (Fields.Matches(TEXT("depth")))
		{
			Row->SetNumberField(TEXT("depth"), Item.Depth);
		}
		if (Fields.Matches(TEXT("hard")))
		{
			Row->SetBoolField(TEXT("hard"), Item.bHard);
		}
		if (Fields.Matches(TEXT("soft")))
		{
			Row->SetBoolField(TEXT("soft"), !Item.bHard);
		}
		if (Fields.Matches(TEXT("game")))
		{
			Row->SetBoolField(TEXT("game"), Item.bGame);
		}
		if (Fields.Matches(TEXT("classification")))
		{
			Row->SetStringField(TEXT("classification"), Classification.Category);
		}
		if (Fields.Matches(TEXT("blocking")))
		{
			Row->SetBoolField(TEXT("blocking"), Classification.bBlocking);
		}
		if (bCheckMissing && Fields.Matches(TEXT("exists")))
		{
			Row->SetBoolField(TEXT("exists"), bExists);
		}
		if (!Classification.Scope.IsEmpty() && Fields.Matches(TEXT("scope")))
		{
			Row->SetStringField(TEXT("scope"), Classification.Scope);
		}
		if (!Classification.Label.IsEmpty() && Fields.Matches(TEXT("label")))
		{
			Row->SetStringField(TEXT("label"), Classification.Label);
			if (Fields.Matches(TEXT("runtime_label")))
			{
				Row->SetBoolField(TEXT("runtime_label"), Classification.bRuntimeLabel);
			}
			if (Fields.Matches(TEXT("recursive")))
			{
				Row->SetBoolField(TEXT("recursive"), Classification.bRecursive);
			}
		}
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetNumberField(TEXT("total"), Items.Num());
	Summary->SetNumberField(TEXT("blocking"), BlockingCount);
	Summary->SetNumberField(TEXT("hard"), HardCount);
	Summary->SetNumberField(TEXT("soft"), SoftCount);
	Summary->SetNumberField(TEXT("label_only"), LabelCount);
	Summary->SetNumberField(TEXT("redirector"), RedirectorCount);
	Summary->SetNumberField(TEXT("editor_only"), EditorOnlyCount);
	if (bCheckMissing)
	{
		Summary->SetNumberField(TEXT("missing"), MissingCount);
		Summary->SetNumberField(TEXT("missing_checked"), MissingChecked);
		Summary->SetBoolField(TEXT("missing_truncated"), bMissingTruncated);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), AssetData.ObjectPath.ToString());
	Payload->SetStringField(TEXT("package_name"), AssetData.PackageName.ToString());
	Payload->SetStringField(TEXT("class"), AssetData.AssetClass.ToString());
	Payload->SetStringField(TEXT("direction"), Direction);
	Payload->SetObjectField(TEXT("summary"), Summary);
	Payload->SetArrayField(TEXT("referencers"), Rows);
	Payload->SetArrayField(TEXT("blocking_packages"), BlockingPackages);
	Payload->SetBoolField(TEXT("check_missing"), bCheckMissing);
	if (bCheckMissing)
	{
		Payload->SetArrayField(TEXT("missing_packages"), MissingPackages);
		Payload->SetNumberField(TEXT("missing_count"), MissingCount);
		Payload->SetNumberField(TEXT("missing_checked"), MissingChecked);
		Payload->SetNumberField(TEXT("missing_limit"), MissingLimit);
		Payload->SetBoolField(TEXT("missing_truncated"), bMissingTruncated);
	}
	Payload->SetNumberField(TEXT("blocking_offset"), BlockingOffset);
	Payload->SetNumberField(TEXT("blocking_limit"), BlockingLimit);
	Payload->SetNumberField(TEXT("blocking_packages_total"), BlockingCount);
	Payload->SetNumberField(TEXT("blocking_packages_count"), BlockingPackages.Num());
	Payload->SetBoolField(TEXT("blocking_packages_truncated"), BlockingCount > BlockingOffset + BlockingLimit);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), Items.Num() > Offset + Limit);
	Payload->SetNumberField(TEXT("scanned_packages"), Scan.ScannedPackages);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetBoolField(TEXT("scan_truncated"), !Scan.StoppedReason.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Scan.StoppedReason.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Scan.StoppedReason);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - ScanStartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleGetDeletePlan(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	int32 MaxDepth = 1;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 1, 1, 3, MaxDepth, ParamReadError0))
	{
		return ParamReadError0;
	}
	const bool bIgnoreLabels = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_labels"), true);
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RawLimit = 100;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, 1000, RawLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RawLimit <= 0 ? 1000 : RawLimit;
	int32 BlockingOffset = Offset;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("blocking_offset"), Offset, 0, MAX_int32, BlockingOffset, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 BlockingLimit = Limit;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("blocking_limit"), Limit, 1, 1000, BlockingLimit, ParamReadError2))
	{
		return ParamReadError2;
	}
	int32 NonBlockingOffset = Offset;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("non_blocking_offset"), Offset, 0, MAX_int32, NonBlockingOffset, ParamReadError3))
	{
		return ParamReadError3;
	}
	int32 NonBlockingLimit = Limit;
	FUnrealMCPResult ParamReadError4;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("non_blocking_limit"), Limit, 1, 1000, NonBlockingLimit, ParamReadError4))
	{
		return ParamReadError4;
	}
	double MaxSeconds = 5.0;
	FUnrealMCPResult ParamReadError5;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 5.0, 0.1, 30.0, MaxSeconds, ParamReadError5))
	{
		return ParamReadError5;
	}
	int32 MaxNodes = 20000;
	FUnrealMCPResult ParamReadError6;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nodes"), 20000, 1, 200000, MaxNodes, ParamReadError6))
	{
		return ParamReadError6;
	}
	const double ScanStartSeconds = FPlatformTime::Seconds();

	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _AssetHandler::DeletePlanFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	FString Error;
	TArray<FString> Suggestions;
	const FAssetData AssetData = FUnrealMCPUtils::FindAssetData(Path, Error, Suggestions);
	if (!AssetData.IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"), Error, FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const bool bIsLevel = AssetData.AssetClass == UWorld::StaticClass()->GetFName();
	const bool bLevelInUse = bIsLevel && _AssetHandler::IsWorldPackageInUse(AssetData.PackageName);
	_AssetHandler::ReferenceScan Scan;
	Scan.Deadline = ScanStartSeconds + MaxSeconds;
	Scan.MaxNodes = MaxNodes;
	const TArray<_AssetHandler::ReferenceItem> Items = _AssetHandler::CollectReferences(
		AssetData.PackageName,
		true,
		MaxDepth,
		UE::AssetRegistry::EDependencyQuery::NoRequirements,
		&Scan);

	TArray<TSharedPtr<FJsonValue>> Blocking;
	TArray<TSharedPtr<FJsonValue>> NonBlocking;
	int32 BlockingTotal = 0;
	int32 NonBlockingTotal = 0;
	_AssetHandler::LabelCache LabelCache;
	for (const _AssetHandler::ReferenceItem& Item : Items)
	{
		const _AssetHandler::ReferenceClassification Classification =
			_AssetHandler::ClassifyReference(
				AssetData.PackageName,
				Item.PackageName,
				Item.bHard,
				bIgnoreLabels,
				&Item.AssetData,
				&LabelCache);
		const bool bBlocking = Classification.bBlocking;
		const int32 ListIndex = bBlocking ? BlockingTotal : NonBlockingTotal;
		if (bBlocking)
		{
			++BlockingTotal;
		}
		else
		{
			++NonBlockingTotal;
		}
		const int32 ListOffset = bBlocking ? BlockingOffset : NonBlockingOffset;
		const int32 ListLimit = bBlocking ? BlockingLimit : NonBlockingLimit;
		if (ListIndex < ListOffset || ListIndex >= ListOffset + ListLimit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("package_name")))
		{
			Row->SetStringField(TEXT("package_name"), Item.PackageName.ToString());
		}
		if (Fields.Matches(TEXT("class")))
		{
			Row->SetStringField(TEXT("class"), Item.ClassName);
		}
		if (Fields.Matches(TEXT("hard")))
		{
			Row->SetBoolField(TEXT("hard"), Item.bHard);
		}
		if (Fields.Matches(TEXT("classification")))
		{
			Row->SetStringField(TEXT("classification"), Classification.Category);
		}
		if (bBlocking)
		{
			Blocking.Add(MakeShareable(new FJsonValueObject(Row)));
		}
		else
		{
			NonBlocking.Add(MakeShareable(new FJsonValueObject(Row)));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Notes;
	Notes.Add(MakeShareable(new FJsonValueString(TEXT("Referencers come from the AssetRegistry; the editor's in-memory reference check may still return DeleteFailed."))));
	Notes.Add(MakeShareable(new FJsonValueString(TEXT("A non-blocking result does not authorize force delete."))));

	TSharedPtr<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetNumberField(TEXT("total"), Items.Num());
	Summary->SetNumberField(TEXT("blocking"), BlockingTotal);
	Summary->SetNumberField(TEXT("non_blocking"), NonBlockingTotal);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), AssetData.ObjectPath.ToString());
	Payload->SetStringField(TEXT("package_name"), AssetData.PackageName.ToString());
	Payload->SetStringField(TEXT("class"), AssetData.AssetClass.ToString());
	Payload->SetBoolField(TEXT("exists"), true);
	Payload->SetBoolField(TEXT("is_level"), bIsLevel);
	Payload->SetBoolField(TEXT("level_in_use"), bLevelInUse);
	Payload->SetBoolField(TEXT("can_delete_without_force"), BlockingTotal == 0 && !bLevelInUse);
	Payload->SetObjectField(TEXT("summary"), Summary);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetArrayField(TEXT("blocking"), Blocking);
	Payload->SetNumberField(TEXT("blocking_offset"), BlockingOffset);
	Payload->SetNumberField(TEXT("blocking_limit"), BlockingLimit);
	Payload->SetNumberField(TEXT("blocking_total"), BlockingTotal);
	Payload->SetNumberField(TEXT("blocking_count"), Blocking.Num());
	Payload->SetBoolField(TEXT("blocking_truncated"), BlockingTotal > BlockingOffset + BlockingLimit);
	Payload->SetArrayField(TEXT("non_blocking"), NonBlocking);
	Payload->SetNumberField(TEXT("non_blocking_offset"), NonBlockingOffset);
	Payload->SetNumberField(TEXT("non_blocking_limit"), NonBlockingLimit);
	Payload->SetNumberField(TEXT("non_blocking_total"), NonBlockingTotal);
	Payload->SetNumberField(TEXT("non_blocking_count"), NonBlocking.Num());
	Payload->SetBoolField(
		TEXT("non_blocking_truncated"),
		NonBlockingTotal > NonBlockingOffset + NonBlockingLimit);
	Payload->SetNumberField(TEXT("scanned_packages"), Scan.ScannedPackages);
	Payload->SetNumberField(TEXT("max_nodes"), MaxNodes);
	Payload->SetBoolField(TEXT("scan_truncated"), !Scan.StoppedReason.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Scan.StoppedReason.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Scan.StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"),
		(FPlatformTime::Seconds() - ScanStartSeconds) * 1000.0);
	Payload->SetArrayField(TEXT("notes"), Notes);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleMove(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const FString Destination = FUnrealMCPUtils::GetStringParam(Params, TEXT("destination"));
	FString Error;
	FUnrealMCPAssetPath DestinationPath;
	if (!_AssetHandler::TryParseGameAssetPath(Destination, DestinationPath, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}
	return RelocateAsset(AssetData, Asset, DestinationPath.PackagePath, DestinationPath.AssetName);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleRename(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	FText NameReason;
	if (!FName(*NewName).IsValidObjectName(NameReason))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), NameReason.ToString());
	}

	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	const FString Folder = FPackageName::GetLongPackagePath(AssetData.PackageName.ToString());
	return RelocateAsset(AssetData, Asset, Folder, NewName);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDuplicate(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const FString Destination = FUnrealMCPUtils::GetStringParam(Params, TEXT("destination"));
	FString Error;
	FUnrealMCPAssetPath DestinationPath;
	if (!_AssetHandler::TryParseGameAssetPath(Destination, DestinationPath, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), AssetData, Asset);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	const FString SourceObjectPath = AssetData.ObjectPath.ToString();
	if (DestinationPath.PackageName.Equals(AssetData.PackageName.ToString(), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
	}
	if (_AssetHandler::PackageExists(DestinationPath.PackageName))
	{
		return FUnrealMCPResult::Error(
			TEXT("DestinationExists"),
			FString::Printf(TEXT("Destination already exists: %s"), *DestinationPath.PackageName));
	}
	if (_AssetHandler::IsDestinationMarkedForDelete(DestinationPath.PackageName, Asset))
	{
		return FUnrealMCPResult::Error(
			TEXT("DestinationDeleted"),
			FString::Printf(TEXT("Destination is marked for delete in source control: %s"), *DestinationPath.PackageName));
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	UObject* Copy = AssetToolsModule.Get().DuplicateAsset(DestinationPath.AssetName, DestinationPath.PackagePath, Asset);
	if (!Copy)
	{
		return FUnrealMCPResult::Error(
			TEXT("DuplicateFailed"),
			FString::Printf(TEXT("Failed to duplicate '%s' to '%s'"), *SourceObjectPath, *DestinationPath.ObjectPath));
	}

	ISourceControlModule& SourceControl = ISourceControlModule::Get();
	const bool bSourceControlReady = SourceControl.IsEnabled() && SourceControl.GetProvider().IsAvailable();
	if (!bSourceControlReady)
	{
		if (!FUnrealMCPUtils::SaveNewAsset(Copy, true, Error))
		{
			return FUnrealMCPResult::Error(TEXT("DuplicateFailed"), Error);
		}
	}
	else if (!FPackageName::DoesPackageExist(Copy->GetOutermost()->GetName()))
	{
		return FUnrealMCPResult::Error(
			TEXT("DuplicateFailed"),
			FString::Printf(TEXT("Duplicate of '%s' was not saved to disk"), *SourceObjectPath));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("source"), SourceObjectPath);
	Payload->SetStringField(TEXT("destination"), Copy->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FAssetData AssetData;
	UObject* Asset = nullptr;
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const bool bIgnoreMissing = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false);
	const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset, !bIgnoreMissing);
	if (!Loaded.bOk)
	{
		if (Loaded.ErrorCode == TEXT("AssetNotFound") && bIgnoreMissing)
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), Path);
			Payload->SetStringField(TEXT("deleted"), FString());
			Payload->SetBoolField(TEXT("missing"), true);
			return FUnrealMCPResult::Ok(Payload);
		}
		return Loaded;
	}
	if (_AssetHandler::IsOpenEditorWorld(Asset))
	{
		return FUnrealMCPResult::Error(
			TEXT("LevelInUse"),
			FString::Printf(TEXT("Unable to delete a level while it is open: %s"), *AssetData.ObjectPath.ToString()));
	}

	const bool bForce = FUnrealMCPUtils::GetBoolParam(Params, TEXT("force"), false);
	int32 Retries = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("retries"), 0, 0, 5, Retries, ParamReadError0))
	{
		return ParamReadError0;
	}
	double RetryDelay = 1.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("retry_delay"), 1.0, 0.0, 5.0, RetryDelay, ParamReadError1))
	{
		return ParamReadError1;
	}
	double MaxRetrySeconds = 2.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_retry_seconds"), 2.0, 0.0, 10.0, MaxRetrySeconds, ParamReadError2))
	{
		return ParamReadError2;
	}
	FUnrealMCPResult Result;
	int32 Attempts = 0;
	double RetryWaited = 0.0;
	for (int32 Attempt = 0; Attempt <= Retries; ++Attempt)
	{
		Result = FUnrealMCPUtils::DeleteAssetObject(Asset, bForce);
		++Attempts;
		if (Result.bOk || Result.ErrorCode != TEXT("DeleteFailed") || Attempt == Retries)
		{
			break;
		}
		const double Delay = FMath::Min(RetryDelay, MaxRetrySeconds - RetryWaited);
		if (Delay <= 0.0)
		{
			break;
		}
		FPlatformProcess::Sleep(Delay);
		RetryWaited += Delay;
	}
	if (Result.bOk)
	{
		Result.Payload->SetNumberField(TEXT("attempts"), Attempts);
		Result.Payload->SetNumberField(TEXT("retry_wait_ms"), RetryWaited * 1000.0);
		return Result;
	}
	if (Result.ErrorCode == TEXT("DeleteFailed"))
	{
		TArray<FName> Packages;
		Packages.Add(AssetData.PackageName);
		TArray<FString> DeletePaths;
		DeletePaths.Add(Path);
		if (TSharedPtr<FJsonObject> Details =
				_AssetHandler::DeleteOutcomeDetails(DeletePaths, Packages, TArray<FString>()))
		{
			return FUnrealMCPResult::Error(Result.ErrorCode, Result.ErrorMessage, Details);
		}
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDeleteMany(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const TArray<FString> Paths = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("paths"));
	if (Paths.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("paths is empty"));
	}
	if (Paths.Num() > _AssetHandler::MaxDeleteManyAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyAssets"),
			FString::Printf(TEXT("paths contains %d entries; the limit is %d"), Paths.Num(), _AssetHandler::MaxDeleteManyAssets));
	}

	TArray<UObject*> Assets;
	TSet<FName> SeenPackages;
	TArray<FName> Packages;
	TArray<FString> Missing;
	const bool bIgnoreMissing = FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false);
	auto MissingToJson = [&Missing]()
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Missing.Num());
		for (const FString& MissingPath : Missing)
		{
			Values.Add(MakeShared<FJsonValueString>(MissingPath));
		}
		return Values;
	};
	Assets.Reserve(Paths.Num());
	for (const FString& Path : Paths)
	{
		if (Path.Contains(TEXT("*")) || Path.Contains(TEXT("?")))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Asset path must be exact, not a wildcard: %s"), *Path));
		}

		FAssetData AssetData;
		UObject* Asset = nullptr;
		const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset, !bIgnoreMissing);
		if (!Loaded.bOk)
		{
			if (bIgnoreMissing && Loaded.ErrorCode == TEXT("AssetNotFound"))
			{
				Missing.AddUnique(Path);
				continue;
			}
			return Loaded;
		}
		if (SeenPackages.Contains(AssetData.PackageName))
		{
			continue;
		}
		if (_AssetHandler::IsOpenEditorWorld(Asset))
		{
			return FUnrealMCPResult::Error(
				TEXT("LevelInUse"),
				FString::Printf(TEXT("Unable to delete a level while it is open: %s"), *AssetData.ObjectPath.ToString()));
		}

		SeenPackages.Add(AssetData.PackageName);
		Assets.Add(Asset);
		Packages.Add(AssetData.PackageName);
	}

	const bool bForce = FUnrealMCPUtils::GetBoolParam(Params, TEXT("force"), false);
	int32 Retries = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("retries"), 0, 0, 5, Retries, ParamReadError0))
	{
		return ParamReadError0;
	}
	double RetryDelay = 1.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("retry_delay"), 1.0, 0.0, 5.0, RetryDelay, ParamReadError1))
	{
		return ParamReadError1;
	}
	double MaxRetrySeconds = 2.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_retry_seconds"), 2.0, 0.0, 10.0, MaxRetrySeconds, ParamReadError2))
	{
		return ParamReadError2;
	}
	if (Assets.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("deleted"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("total"), Paths.Num());
		Payload->SetNumberField(TEXT("count"), Paths.Num());
		Payload->SetNumberField(TEXT("succeeded"), 0);
		Payload->SetNumberField(TEXT("failed_count"), 0);
		Payload->SetNumberField(TEXT("missing_count"), Missing.Num());
		Payload->SetBoolField(TEXT("ok"), Missing.Num() == 0);
		Payload->SetBoolField(TEXT("partial"), false);
		Payload->SetNumberField(TEXT("attempts"), 0);
		Payload->SetArrayField(TEXT("missing"), MissingToJson());
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	FUnrealMCPResult Result;
	int32 Attempts = 0;
	double RetryWaited = 0.0;
	for (int32 Attempt = 0; Attempt <= Retries; ++Attempt)
	{
		Result = FUnrealMCPUtils::DeleteAssetObjects(Assets, bForce);
		++Attempts;
		if (Result.bOk || Result.ErrorCode != TEXT("DeleteFailed") || Attempt == Retries)
		{
			break;
		}
		const double Delay = FMath::Min(RetryDelay, MaxRetrySeconds - RetryWaited);
		if (Delay <= 0.0)
		{
			break;
		}
		FPlatformProcess::Sleep(Delay);
		RetryWaited += Delay;
	}
	if (Result.bOk)
	{
		const int32 Succeeded = Assets.Num();
		Result.Payload->SetNumberField(TEXT("total"), Paths.Num());
		Result.Payload->SetNumberField(TEXT("count"), Paths.Num());
		Result.Payload->SetNumberField(TEXT("succeeded"), Succeeded);
		Result.Payload->SetNumberField(TEXT("failed_count"), 0);
		Result.Payload->SetNumberField(TEXT("missing_count"), Missing.Num());
		Result.Payload->SetBoolField(TEXT("ok"), Missing.Num() == 0 && Succeeded == Assets.Num());
		Result.Payload->SetBoolField(TEXT("partial"), Missing.Num() > 0 && Succeeded > 0);
		Result.Payload->SetNumberField(TEXT("attempts"), Attempts);
		Result.Payload->SetNumberField(TEXT("retry_wait_ms"), RetryWaited * 1000.0);
		Result.Payload->SetArrayField(TEXT("missing"), MissingToJson());
		Result.Payload->SetBoolField(TEXT("save_requested"), false);
		Result.Payload->SetBoolField(TEXT("saved"), false);
		Result.Payload->SetBoolField(TEXT("dirty"), false);
		return Result;
	}
	if (Result.ErrorCode == TEXT("DeleteFailed"))
	{
		if (TSharedPtr<FJsonObject> Details = _AssetHandler::DeleteOutcomeDetails(Paths, Packages, Missing))
		{
			return FUnrealMCPResult::Error(Result.ErrorCode, Result.ErrorMessage, Details);
		}
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSaveDirty(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	if (FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	TArray<UPackage*> Packages;
	FEditorFileUtils::GetDirtyWorldPackages(Packages);
	FEditorFileUtils::GetDirtyContentPackages(Packages);

	TSet<UPackage*> Seen;
	TArray<TSharedPtr<FJsonValue>> Saved;
	TArray<TSharedPtr<FJsonValue>> Failed;
	for (UPackage* Package : Packages)
	{
		if (!Package || Seen.Contains(Package))
		{
			continue;
		}
		Seen.Add(Package);
		if (!Package->IsDirty())
		{
			continue;
		}

		FString Code;
		FString Error;
		if (!_AssetHandler::SaveDirtyPackage(Package, Code, Error))
		{
			TSharedPtr<FJsonObject> Failure = MakeShared<FJsonObject>();
			Failure->SetStringField(TEXT("package"), Package->GetName());
			Failure->SetStringField(TEXT("code"), Code);
			Failure->SetStringField(TEXT("message"), Error);
			Failed.Add(MakeShareable(new FJsonValueObject(Failure)));
			continue;
		}
		Saved.Add(MakeShareable(new FJsonValueString(Package->GetName())));
	}

	const int32 Succeeded = Saved.Num();
	const int32 Total = Succeeded + Failed.Num();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("saved_packages"), Saved);
	Payload->SetArrayField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("count"), Total);
	Payload->SetNumberField(TEXT("succeeded"), Succeeded);
	Payload->SetNumberField(TEXT("failed_count"), Failed.Num());
	Payload->SetBoolField(TEXT("ok"), Failed.Num() == 0);
	Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Failed.Num() > 0);
	Payload->SetBoolField(TEXT("save_requested"), true);
	Payload->SetBoolField(TEXT("saved"), Total > 0 && Failed.Num() == 0);
	Payload->SetBoolField(TEXT("dirty"), Failed.Num() > 0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleFixupRedirectors(const TSharedPtr<FJsonObject>& Params) const
{
	if (FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	const bool bDryRun = FUnrealMCPUtils::GetBoolParam(Params, TEXT("dry_run"), true);
	if (!bDryRun)
	{
		Ready = _AssetHandler::EnsureSourceControlAvailable();
		if (!Ready.bOk)
		{
			return Ready;
		}
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	if (AssetToolsModule.Get().IsFixupReferencersInProgress())
	{
		return FUnrealMCPResult::Error(TEXT("FixupInProgress"), TEXT("Redirector fixup is already in progress"));
	}

	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const bool bRecursive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("recursive"), true);
	TArray<_AssetHandler::RedirectorSnapshot> Redirectors;
	const FUnrealMCPResult Collected = _AssetHandler::CollectRedirectors(Path, bRecursive, Redirectors);
	if (!Collected.bOk)
	{
		return Collected;
	}

	TArray<FString> ModifiedPackages;
	{
		IAssetRegistry& Registry =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TSet<FName> Seen;
		for (const _AssetHandler::RedirectorSnapshot& Snapshot : Redirectors)
		{
			TArray<FAssetDependency> Referencers;
			Registry.GetReferencers(
				FAssetIdentifier(FName(*Snapshot.PackageName)),
				Referencers,
				UE::AssetRegistry::EDependencyCategory::Package);
			for (const FAssetDependency& Dependency : Referencers)
			{
				const FName PackageName = Dependency.AssetId.PackageName;
				if (!PackageName.IsNone() && !Seen.Contains(PackageName))
				{
					Seen.Add(PackageName);
					ModifiedPackages.Add(PackageName.ToString());
				}
			}
		}
	}

	if (bDryRun)
	{
		TArray<TSharedPtr<FJsonValue>> Found;
		Found.Reserve(Redirectors.Num());
		for (const _AssetHandler::RedirectorSnapshot& Snapshot : Redirectors)
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("path"), Snapshot.ObjectPath);
			Item->SetStringField(TEXT("destination"), Snapshot.Destination);
			Found.Add(MakeShared<FJsonValueObject>(Item));
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetNumberField(TEXT("found"), Redirectors.Num());
		Payload->SetBoolField(TEXT("dry_run"), true);
		Payload->SetNumberField(TEXT("packages_modified"), ModifiedPackages.Num());
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), false);
		Payload->SetArrayField(TEXT("redirectors"), Found);
		Payload->SetNumberField(TEXT("redirectors_total"), Found.Num());
		Payload->SetArrayField(TEXT("deleted"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("deleted_total"), 0);
		Payload->SetArrayField(TEXT("remaining"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("remaining_total"), 0);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (Redirectors.Num() > 0)
	{
		TArray<UObjectRedirector*> Objects;
		Objects.Reserve(Redirectors.Num());
		for (const _AssetHandler::RedirectorSnapshot& Snapshot : Redirectors)
		{
			Objects.Add(Snapshot.Redirector);
		}
		AssetToolsModule.Get().FixupReferencers(Objects, false);
	}

	TArray<TSharedPtr<FJsonValue>> Deleted;
	TArray<TSharedPtr<FJsonValue>> Remaining;
	for (const _AssetHandler::RedirectorSnapshot& Snapshot : Redirectors)
	{
		const FString StillThere = _AssetHandler::FindRedirectorObjectPath(Snapshot.PackageName);
		if (!FPackageName::DoesPackageExist(Snapshot.PackageName) || StillThere.IsEmpty())
		{
			Deleted.Add(MakeShareable(new FJsonValueString(Snapshot.ObjectPath)));
		}
		else
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("path"), StillThere);
			Item->SetStringField(TEXT("destination"), Snapshot.Destination);
			Remaining.Add(MakeShareable(new FJsonValueObject(Item)));
		}
	}

	bool bStillDirty = false;
	for (const FString& PackageName : ModifiedPackages)
	{
		if (UPackage* Package = FindPackage(nullptr, *PackageName))
		{
			if (Package->IsDirty())
			{
				bStillDirty = true;
				break;
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("found"), Redirectors.Num());
	Payload->SetBoolField(TEXT("dry_run"), false);
	Payload->SetNumberField(TEXT("packages_modified"), ModifiedPackages.Num());
	Payload->SetBoolField(TEXT("saved"), Redirectors.Num() > 0 && !bStillDirty);
	Payload->SetBoolField(TEXT("dirty"), bStillDirty);
	Payload->SetArrayField(TEXT("deleted"), Deleted);
	Payload->SetNumberField(TEXT("deleted_total"), Deleted.Num());
	Payload->SetArrayField(TEXT("remaining"), Remaining);
	Payload->SetNumberField(TEXT("remaining_total"), Remaining.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleList(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Folder;
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path"), TEXT("/Game")),
		Folder,
		true);
	if (!Required.bOk)
	{
		return Required;
	}

	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	if (Limit == 0)
	{
		Limit = 1;
	}
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), FUnrealMCPUtils::GetAssetDataFieldNames(), Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<FString> Folders;
	_AssetHandler::GetAssetRegistry().GetSubPaths(Folder, Folders, false);
	Folders.Sort();

	TArray<FAssetData> Assets;
	_AssetHandler::GetAssetRegistry().GetAssetsByPath(*Folder, Assets, false);
	Assets.Sort([](const FAssetData& Left, const FAssetData& Right)
	{
		return Left.ObjectPath.LexicalLess(Right.ObjectPath);
	});

	int32 FolderOffset = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("folder_offset"), 0, 0, MAX_int32, FolderOffset, ParamReadError0))
	{
		return ParamReadError0;
	}
	// folder_limit 0 keeps the previous behavior: every subfolder.
	int32 FolderLimit = 0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("folder_limit"), 0, 0, MAX_int32, FolderLimit, ParamReadError1))
	{
		return ParamReadError1;
	}
	const int32 FolderStart = FMath::Min(FolderOffset, Folders.Num());
	const int32 FolderEnd = FolderLimit > 0
		? FMath::Min(Folders.Num(), FolderStart + FolderLimit)
		: Folders.Num();
	TArray<TSharedPtr<FJsonValue>> JsonFolders;
	JsonFolders.Reserve(FolderEnd - FolderStart);
	for (int32 FolderIndex = FolderStart; FolderIndex < FolderEnd; ++FolderIndex)
	{
		JsonFolders.Add(MakeShareable(new FJsonValueString(Folders[FolderIndex])));
	}

	TArray<TSharedPtr<FJsonValue>> JsonAssets;
	const int32 End = FMath::Min(Assets.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		JsonAssets.Add(MakeShareable(new FJsonValueObject(FUnrealMCPUtils::AssetDataToJson(Assets[Index], false, &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Folder);
	Payload->SetNumberField(TEXT("folder_count"), JsonFolders.Num());
	Payload->SetNumberField(TEXT("folders_total"), Folders.Num());
	Payload->SetNumberField(TEXT("folders_offset"), FolderStart);
	Payload->SetNumberField(TEXT("folders_limit"), FolderLimit);
	Payload->SetBoolField(TEXT("folders_truncated"), FolderEnd < Folders.Num());
	Payload->SetArrayField(TEXT("folders"), JsonFolders);
	Payload->SetNumberField(TEXT("total"), Assets.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), JsonAssets.Num());
	Payload->SetBoolField(TEXT("truncated"), Assets.Num() > End);
	Payload->SetArrayField(TEXT("assets"), JsonAssets);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCreateFolder(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Folder;
	FString Error;
	if (!_AssetHandler::NormalizeFolderPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Folder, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}
	if (Folder.Equals(TEXT("/Game"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Cannot create /Game"));
	}

	const FString GamePrefix = TEXT("/Game/");
	TArray<FString> Segments;
	Folder.Mid(GamePrefix.Len()).ParseIntoArray(Segments, TEXT("/"), true);
	if (Segments.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Cannot create /Game"));
	}

	FString Current = TEXT("/Game");
	for (const FString& Segment : Segments)
	{
		FText Reason;
		if (!AssetViewUtils::IsValidFolderName(Segment, Reason))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Reason.ToString());
		}
		Current = Current / Segment;
		if (_AssetHandler::IsAssetPackage(Current))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationExists"),
				FString::Printf(TEXT("Destination already exists: %s"), *Current));
		}
	}
	const bool bExisted = _AssetHandler::FolderExists(Folder);
	if (bExisted && !FUnrealMCPUtils::GetBoolParam(Params, TEXT("exist_ok"), true))
	{
		return FUnrealMCPResult::Error(
			TEXT("FolderExists"),
			FString::Printf(TEXT("Folder already exists: %s"), *Folder));
	}

	Current = TEXT("/Game");
	for (const FString& Segment : Segments)
	{
		Current = Current / Segment;
		if (!_AssetHandler::FolderExists(Current) && !_AssetHandler::MakeFolder(Current, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), Error);
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Folder);
	Payload->SetBoolField(TEXT("created"), !bExisted);
	Payload->SetBoolField(TEXT("existed"), bExisted);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleRenameFolder(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Source;
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Source, false);
	if (!Required.bOk)
	{
		return Required;
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	FText NameReason;
	if (!AssetViewUtils::IsValidFolderName(NewName, NameReason))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), NameReason.ToString());
	}

	return _AssetHandler::RelocateFolder(Source, FPackageName::GetLongPackagePath(Source) / NewName, TEXT("rename"));
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleMoveFolder(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Source;
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Source, false);
	if (!Required.bOk)
	{
		return Required;
	}

	FString Destination;
	FString Error;
	if (!_AssetHandler::NormalizeFolderPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("destination")), Destination, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}
	return _AssetHandler::RelocateFolder(Source, Destination, TEXT("move"));
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleMoveMany(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("moves"), Entries) || !Entries)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("moves must be an array of {path, destination}"));
	}
	if (Entries->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("moves is empty"));
	}
	if (Entries->Num() > _AssetHandler::MaxBatchAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("moves contains %d entries; the limit is %d"), Entries->Num(), _AssetHandler::MaxBatchAssets));
	}

	const FString OnMissing = FUnrealMCPUtils::GetStringParam(Params, TEXT("on_missing"), TEXT("error"));
	const bool bSkipMissing = OnMissing.Equals(TEXT("skip"), ESearchCase::IgnoreCase);
	if (!bSkipMissing && !OnMissing.Equals(TEXT("error"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("on_missing must be error or skip"));
	}
	TArray<FString> Missing;
	auto MissingToJson = [&Missing]()
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& MissingPath : Missing)
		{
			Values.Add(MakeShared<FJsonValueString>(MissingPath));
		}
		return Values;
	};

	struct PendingMove
	{
		FAssetData AssetData;
		UObject* Asset = nullptr;
		FString Destination;
	};

	TArray<PendingMove> Pending;
	TSet<FName> SourcePackages;
	Pending.Reserve(Entries->Num());
	for (const TSharedPtr<FJsonValue>& Entry : *Entries)
	{
		FString Path;
		FString Destination;
		FString Error;
		if (!_AssetHandler::ReadMoveEntry(Entry, TEXT("destination"), Path, Destination, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}

		FAssetData AssetData;
		UObject* Asset = nullptr;
		const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset);
		if (!Loaded.bOk)
		{
			if (bSkipMissing && Loaded.ErrorCode == TEXT("AssetNotFound"))
			{
				Missing.AddUnique(Path);
				continue;
			}
			return Loaded;
		}
		if (SourcePackages.Contains(AssetData.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate source package: %s"), *AssetData.PackageName.ToString()));
		}
		SourcePackages.Add(AssetData.PackageName);

		PendingMove Item;
		Item.AssetData = AssetData;
		Item.Asset = Asset;
		Item.Destination = Destination;
		Pending.Add(Item);
	}

	TSet<UObject*> CdoReferences;
	int32 ScannedClasses = 0;
	bool bCdoTruncated = false;
	_AssetHandler::CollectCdoReferencedObjects(
		CdoReferences,
		FPlatformTime::Seconds() + 2.0,
		ScannedClasses,
		bCdoTruncated);
	if (bCdoTruncated)
	{
		return FUnrealMCPResult::Error(
			TEXT("CdoCheckTruncated"),
			TEXT("Timed out while checking class default object references; retry the operation"));
	}

	TArray<_AssetHandler::FolderMove> Moves;
	TSet<FName> DestinationPackages;
	TSet<FName> CheckedPackages;
	Moves.Reserve(Pending.Num());
	for (const PendingMove& Item : Pending)
	{
		FString Error;
		FUnrealMCPAssetPath DestinationPath;
		if (!_AssetHandler::TryParseGameAssetPath(Item.Destination, DestinationPath, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
		}

		const FName DestinationPackage(*DestinationPath.PackageName);
		if (DestinationPackage == Item.AssetData.PackageName)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
		}
		if (DestinationPackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate destination package: %s"), *DestinationPath.PackageName));
		}
		if (SourcePackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Destination is another asset in this batch: %s"), *DestinationPath.PackageName));
		}
		if (_AssetHandler::PackageExists(DestinationPath.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationExists"),
				FString::Printf(TEXT("Destination already exists: %s"), *DestinationPath.PackageName));
		}
		if (_AssetHandler::IsReferencedByClassDefaultObject(Item.Asset, CdoReferences))
		{
			return FUnrealMCPResult::Error(
				TEXT("CDOReference"),
				FString::Printf(TEXT("'%s' is referenced by a class default object"), *Item.AssetData.ObjectPath.ToString()));
		}
		if (!CheckedPackages.Contains(Item.AssetData.PackageName))
		{
			const FUnrealMCPResult Status = _AssetHandler::CheckSourcePackageStatus(Item.Asset->GetOutermost());
			if (!Status.bOk)
			{
				return Status;
			}
			CheckedPackages.Add(Item.AssetData.PackageName);
		}

		DestinationPackages.Add(DestinationPackage);
		_AssetHandler::FolderMove Move;
		Move.Asset = Item.Asset;
		Move.SourceObjectPath = Item.AssetData.ObjectPath.ToString();
		Move.SourcePackageName = Item.AssetData.PackageName.ToString();
		Move.NewPackagePath = DestinationPath.PackagePath;
		Move.NewAssetName = DestinationPath.AssetName;
		Move.NewObjectPath = DestinationPath.ObjectPath;
		Moves.Add(Move);
	}

	const TArray<TSharedPtr<FJsonValue>> MissingJson = MissingToJson();
	return _AssetHandler::ExecuteMoves(
		Moves,
		TEXT("Failed to move assets. See the editor LogAssetTools for the reason."),
		Entries->Num(),
		&MissingJson);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleRenameMany(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("renames"), Entries) || !Entries)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("renames must be an array of {path, new_name}"));
	}
	if (Entries->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("renames is empty"));
	}
	if (Entries->Num() > _AssetHandler::MaxBatchAssets)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("renames contains %d entries; the limit is %d"), Entries->Num(), _AssetHandler::MaxBatchAssets));
	}

	const FString OnMissing = FUnrealMCPUtils::GetStringParam(Params, TEXT("on_missing"), TEXT("error"));
	const bool bSkipMissing = OnMissing.Equals(TEXT("skip"), ESearchCase::IgnoreCase);
	if (!bSkipMissing && !OnMissing.Equals(TEXT("error"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("on_missing must be error or skip"));
	}
	TArray<FString> Missing;
	auto MissingToJson = [&Missing]()
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& MissingPath : Missing)
		{
			Values.Add(MakeShared<FJsonValueString>(MissingPath));
		}
		return Values;
	};

	struct PendingRename
	{
		FAssetData AssetData;
		UObject* Asset = nullptr;
		FString NewName;
	};

	TArray<PendingRename> Pending;
	TSet<FName> SourcePackages;
	Pending.Reserve(Entries->Num());
	for (const TSharedPtr<FJsonValue>& Entry : *Entries)
	{
		FString Path;
		FString NewName;
		FString Error;
		if (!_AssetHandler::ReadMoveEntry(Entry, TEXT("new_name"), Path, NewName, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		FText NameReason;
		if (!FName(*NewName).IsValidObjectName(NameReason))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), NameReason.ToString());
		}

		FAssetData AssetData;
		UObject* Asset = nullptr;
		const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset);
		if (!Loaded.bOk)
		{
			if (bSkipMissing && Loaded.ErrorCode == TEXT("AssetNotFound"))
			{
				Missing.AddUnique(Path);
				continue;
			}
			return Loaded;
		}
		if (SourcePackages.Contains(AssetData.PackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate source package: %s"), *AssetData.PackageName.ToString()));
		}
		SourcePackages.Add(AssetData.PackageName);

		PendingRename Item;
		Item.AssetData = AssetData;
		Item.Asset = Asset;
		Item.NewName = NewName;
		Pending.Add(Item);
	}

	TSet<UObject*> CdoReferences;
	int32 ScannedClasses = 0;
	bool bCdoTruncated = false;
	_AssetHandler::CollectCdoReferencedObjects(
		CdoReferences,
		FPlatformTime::Seconds() + 2.0,
		ScannedClasses,
		bCdoTruncated);
	if (bCdoTruncated)
	{
		return FUnrealMCPResult::Error(
			TEXT("CdoCheckTruncated"),
			TEXT("Timed out while checking class default object references; retry the operation"));
	}

	TArray<_AssetHandler::FolderMove> Moves;
	TSet<FName> DestinationPackages;
	TSet<FName> CheckedPackages;
	Moves.Reserve(Pending.Num());
	for (const PendingRename& Item : Pending)
	{
		const FString Folder = FPackageName::GetLongPackagePath(Item.AssetData.PackageName.ToString());
		const FString NewPackageName = Folder / Item.NewName;
		FText Reason;
		if (!FPackageName::IsValidLongPackageName(NewPackageName, false, &Reason))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), Reason.ToString());
		}
		if (!_AssetHandler::IsGameContentPackage(NewPackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidPath"),
				FString::Printf(TEXT("Asset path must be under /Game: %s"), *NewPackageName));
		}

		const FName DestinationPackage(*NewPackageName);
		if (DestinationPackage == Item.AssetData.PackageName)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), TEXT("Source and destination are the same"));
		}
		if (DestinationPackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Duplicate destination package: %s"), *NewPackageName));
		}
		if (SourcePackages.Contains(DestinationPackage))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Destination is another asset in this batch: %s"), *NewPackageName));
		}
		if (_AssetHandler::PackageExists(NewPackageName))
		{
			return FUnrealMCPResult::Error(
				TEXT("DestinationExists"),
				FString::Printf(TEXT("Destination already exists: %s"), *NewPackageName));
		}
		if (_AssetHandler::IsReferencedByClassDefaultObject(Item.Asset, CdoReferences))
		{
			return FUnrealMCPResult::Error(
				TEXT("CDOReference"),
				FString::Printf(TEXT("'%s' is referenced by a class default object"), *Item.AssetData.ObjectPath.ToString()));
		}
		if (!CheckedPackages.Contains(Item.AssetData.PackageName))
		{
			const FUnrealMCPResult Status = _AssetHandler::CheckSourcePackageStatus(Item.Asset->GetOutermost());
			if (!Status.bOk)
			{
				return Status;
			}
			CheckedPackages.Add(Item.AssetData.PackageName);
		}

		DestinationPackages.Add(DestinationPackage);
		_AssetHandler::FolderMove Move;
		Move.Asset = Item.Asset;
		Move.SourceObjectPath = Item.AssetData.ObjectPath.ToString();
		Move.SourcePackageName = Item.AssetData.PackageName.ToString();
		Move.NewPackagePath = Folder;
		Move.NewAssetName = Item.NewName;
		Move.NewObjectPath = NewPackageName + TEXT(".") + Item.NewName;
		Moves.Add(Move);
	}

	const TArray<TSharedPtr<FJsonValue>> MissingJson = MissingToJson();
	return _AssetHandler::ExecuteMoves(
		Moves,
		TEXT("Failed to rename assets. See the editor LogAssetTools for the reason."),
		Entries->Num(),
		&MissingJson);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleListEditors(const TSharedPtr<FJsonObject>& Params) const
{
	(void)Params;
	TArray<TSharedPtr<FJsonValue>> Editors;
	UAssetEditorSubsystem* AssetEditor = _AssetHandler::GetAssetEditor();
	if (AssetEditor)
	{
		TArray<UObject*> Assets = AssetEditor->GetAllEditedAssets();
		Assets.Sort([](const UObject& Left, const UObject& Right)
		{
			return Left.GetPathName() < Right.GetPathName();
		});
		Editors.Reserve(Assets.Num());
		for (UObject* Asset : Assets)
		{
			if (!Asset)
			{
				continue;
			}
			Editors.Add(MakeShareable(new FJsonValueObject(_AssetHandler::EditedAssetToJson(Asset, AssetEditor))));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("editors"), Editors);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("editors"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleCloseEditors(const TSharedPtr<FJsonObject>& Params) const
{
	if (FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}

	const bool bAll = FUnrealMCPUtils::GetBoolParam(Params, TEXT("all"), false);
	const bool bHasPaths = Params.IsValid() && Params->HasField(TEXT("paths"));
	if (bAll == bHasPaths)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Provide paths or all, and not both"));
	}

	UAssetEditorSubsystem* AssetEditor = _AssetHandler::GetAssetEditor();
	if (!AssetEditor)
	{
		return FUnrealMCPResult::Error(TEXT("CloseFailed"), TEXT("Asset editor subsystem is unavailable"));
	}

	TArray<UObject*> AssetsToClose;
	if (bAll)
	{
		AssetsToClose = AssetEditor->GetAllEditedAssets();
		AssetsToClose.Remove(nullptr);
	}
	else
	{
		const TArray<TSharedPtr<FJsonValue>>* PathValues = nullptr;
		if (!Params->TryGetArrayField(TEXT("paths"), PathValues) || !PathValues)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths must be an array of strings"));
		}
		if (PathValues->Num() == 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths is empty"));
		}

		const TArray<UObject*> OpenAssets = AssetEditor->GetAllEditedAssets();
		TSet<UObject*> Seen;
		for (const TSharedPtr<FJsonValue>& PathValue : *PathValues)
		{
			FString Path;
			if (!PathValue.IsValid() || !PathValue->TryGetString(Path) || Path.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("paths must be an array of strings"));
			}

			FAssetData AssetData;
			UObject* Asset = nullptr;
			const FUnrealMCPResult Loaded = _AssetHandler::LoadGameAsset(Path, AssetData, Asset);
			if (!Loaded.bOk)
			{
				return Loaded;
			}
			if (Seen.Contains(Asset))
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("Duplicate path: %s"), *Asset->GetPathName()));
			}
			if (!OpenAssets.Contains(Asset))
			{
				return FUnrealMCPResult::Error(
					TEXT("NotOpen"),
					FString::Printf(TEXT("Asset editor is not open: %s"), *Asset->GetPathName()));
			}
			Seen.Add(Asset);
			AssetsToClose.Add(Asset);
		}
	}

	const FUnrealMCPResult Valid = _AssetHandler::ValidateEditorsToClose(AssetsToClose);
	if (!Valid.bOk)
	{
		return Valid;
	}

	TArray<TSharedPtr<FJsonValue>> Closed;
	for (UObject* Asset : AssetsToClose)
	{
		const FString ObjectPath = Asset->GetPathName();
		AssetEditor->CloseAllEditorsForAsset(Asset);
		if (AssetEditor->GetAllEditedAssets().Contains(Asset))
		{
			return FUnrealMCPResult::Error(
				TEXT("CloseFailed"),
				FString::Printf(TEXT("Failed to close the editor for '%s'"), *ObjectPath));
		}
		Closed.Add(MakeShareable(new FJsonValueString(ObjectPath)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("closed"), Closed);
	Payload->SetNumberField(TEXT("count"), Closed.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleDeleteFolder(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FUnrealMCPResult Ready = _AssetHandler::EnsureAssetRegistryReady();
	if (!Ready.bOk)
	{
		return Ready;
	}
	Ready = _AssetHandler::EnsureSourceControlAvailable();
	if (!Ready.bOk)
	{
		return Ready;
	}

	FString Folder;
	const FString RequestedPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FUnrealMCPResult Required = _AssetHandler::RequireFolder(RequestedPath, Folder, false);
	if (!Required.bOk)
	{
		if (Required.ErrorCode == TEXT("FolderNotFound")
			&& FUnrealMCPUtils::GetBoolParam(Params, TEXT("ignore_missing"), false))
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), RequestedPath);
			Payload->SetArrayField(TEXT("deleted"), TArray<TSharedPtr<FJsonValue>>());
			Payload->SetNumberField(TEXT("count"), 0);
			Payload->SetBoolField(TEXT("folder_removed"), false);
			Payload->SetBoolField(TEXT("missing"), true);
			return FUnrealMCPResult::Ok(Payload);
		}
		return Required;
	}

	TArray<_AssetHandler::FolderAsset> Assets;
	const FUnrealMCPResult Loaded = _AssetHandler::LoadFolderAssets(Folder, Assets);
	if (!Loaded.bOk)
	{
		return Loaded;
	}

	if (Assets.Num() == 0)
	{
		FString Filename;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder, Filename) && _AssetHandler::DirectoryHasFiles(Filename))
		{
			return FUnrealMCPResult::Error(
				TEXT("FolderNotEmpty"),
				FString::Printf(TEXT("Folder '%s' contains files that are not assets"), *Folder));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Folder);
		Payload->SetArrayField(TEXT("deleted"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetNumberField(TEXT("count"), 0);
		Payload->SetBoolField(TEXT("folder_removed"), _AssetHandler::RemoveFolderTree(Folder));
		return FUnrealMCPResult::Ok(Payload);
	}

	for (const _AssetHandler::FolderAsset& Item : Assets)
	{
		if (_AssetHandler::IsOpenEditorWorld(Item.Asset))
		{
			return FUnrealMCPResult::Error(
				TEXT("LevelInUse"),
				FString::Printf(TEXT("Unable to delete a level while it is open: %s"), *Item.AssetData.ObjectPath.ToString()));
		}
	}

	TSet<FName> Packages;
	for (const _AssetHandler::FolderAsset& Item : Assets)
	{
		Packages.Add(Item.AssetData.PackageName);
	}

	const bool bForce = FUnrealMCPUtils::GetBoolParam(Params, TEXT("force"), false);
	if (!bForce)
	{
		IAssetRegistry& AssetRegistry = _AssetHandler::GetAssetRegistry();
		for (const FName PackageName : Packages)
		{
			TArray<FName> Referencers;
			AssetRegistry.GetReferencers(PackageName, Referencers, UE::AssetRegistry::EDependencyCategory::Package);
			for (const FName Referencer : Referencers)
			{
				if (!Packages.Contains(Referencer))
				{
					return FUnrealMCPResult::Error(
						TEXT("DeleteFailed"),
						FString::Printf(TEXT("'%s' is referenced by '%s'"), *PackageName.ToString(), *Referencer.ToString()));
				}
			}
		}
	}

	TArray<UObject*> Objects;
	Objects.Reserve(Assets.Num());
	for (const _AssetHandler::FolderAsset& Item : Assets)
	{
		Objects.Add(Item.Asset);
	}

	FUnrealMCPResult DeletedResult = FUnrealMCPUtils::DeleteAssetObjects(Objects, bForce);
	if (!DeletedResult.bOk)
	{
		if (DeletedResult.ErrorCode == TEXT("DeleteFailed"))
		{
			TArray<FString> FolderPaths;
			FolderPaths.Reserve(Assets.Num());
			for (const _AssetHandler::FolderAsset& Item : Assets)
			{
				FolderPaths.Add(Item.AssetData.ObjectPath.ToString());
			}
			TArray<FName> PackageList = Packages.Array();
			if (TSharedPtr<FJsonObject> Details =
					_AssetHandler::DeleteOutcomeDetails(FolderPaths, PackageList, TArray<FString>()))
			{
				return FUnrealMCPResult::Error(
					DeletedResult.ErrorCode, DeletedResult.ErrorMessage, Details);
			}
		}
		return DeletedResult;
	}

	if (!DeletedResult.Payload.IsValid())
	{
		DeletedResult.Payload = MakeShared<FJsonObject>();
	}
	DeletedResult.Payload->SetStringField(TEXT("path"), Folder);
	DeletedResult.Payload->SetBoolField(TEXT("folder_removed"), _AssetHandler::RemoveFolderTree(Folder));
	return DeletedResult;
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleSave(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!_AssetHandler::TryParseGameAssetPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	UPackage* Package = FindPackage(nullptr, *Parsed.PackageName);
	if (!Package)
	{
		if (!FPackageName::DoesPackageExist(Parsed.PackageName) && !_AssetHandler::IsAssetPackage(Parsed.PackageName))
		{
			FString LookupError;
			TArray<FString> Suggestions;
			FUnrealMCPUtils::FindAssetData(Parsed.ObjectPath, LookupError, Suggestions);
			return FUnrealMCPResult::Error(
				TEXT("AssetNotFound"),
				FString::Printf(TEXT("Asset not found: %s"), *Parsed.PackageName),
				FUnrealMCPUtils::AssetNotFoundDetails(Parsed.ObjectPath, Suggestions));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("package"), Parsed.PackageName);
		Payload->SetBoolField(TEXT("saved"), false);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (!Package->IsDirty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("package"), Package->GetName());
		Payload->SetBoolField(TEXT("saved"), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	FString Code;
	if (!_AssetHandler::SaveDirtyPackage(Package, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("package"), Package->GetName());
	Payload->SetBoolField(TEXT("saved"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleListDirty(const TSharedPtr<FJsonObject>& Params) const
{
	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	static const TArray<FString> DirtyFields = {
		TEXT("package"),
		TEXT("class"),
		TEXT("is_map"),
		TEXT("filesystem_path"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), DirtyFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<UPackage*> Packages;
	FUnrealMCPUtils::CollectDirtyPackages(Packages);

	const int32 End = Limit > 0 ? FMath::Min(Packages.Num(), Offset + Limit) : Packages.Num();
	TArray<UPackage*> Page;
	Page.Reserve(FMath::Max(0, End - Offset));
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Page.Add(Packages[Index]);
	}
	const TArray<TSharedPtr<FJsonValue>> Items = FUnrealMCPUtils::DirtyPackagesToJson(Page, &Fields);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("packages"), Items);
	Payload->SetNumberField(TEXT("total"), Packages.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Packages.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPAssetHandler::HandleReload(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _AssetHandler::RejectEditorBusy();
	if (!Busy.bOk)
	{
		return Busy;
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!_AssetHandler::TryParseGameAssetPath(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	UPackage* Package = FindPackage(nullptr, *Parsed.PackageName);
	if (!Package)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotLoaded"),
			FString::Printf(TEXT("Package is not loaded: %s"), *Parsed.PackageName));
	}
	if (Package->IsDirty())
	{
		return FUnrealMCPResult::Error(
			TEXT("PackageDirty"),
			FString::Printf(TEXT("Package has unsaved changes: %s"), *Package->GetName()));
	}
	if (Package->HasAnyPackageFlags(PKG_InMemoryOnly) || !FPackageName::DoesPackageExist(Package->GetName()))
	{
		return FUnrealMCPResult::Error(
			TEXT("NotOnDisk"),
			FString::Printf(TEXT("Package has not been saved to disk: %s"), *Package->GetName()));
	}
	if (_AssetHandler::IsCurrentEditorMap(Package))
	{
		return FUnrealMCPResult::Error(
			TEXT("LevelInUse"),
			FString::Printf(TEXT("Unable to reload the level open in the editor: %s"), *Package->GetName()));
	}

	const FString PackageName = Package->GetName();
	TArray<UPackage*> Packages;
	Packages.Add(Package);
	FText ReloadError;
	if (!UPackageTools::ReloadPackages(Packages, ReloadError, EReloadPackagesInteractionMode::AssumePositive))
	{
		return FUnrealMCPResult::Error(
			TEXT("ReloadFailed"),
			ReloadError.IsEmpty()
				? FString::Printf(TEXT("Failed to reload '%s'"), *PackageName)
				: ReloadError.ToString());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("package"), PackageName);
	Payload->SetBoolField(TEXT("reloaded"), true);
	return FUnrealMCPResult::Ok(Payload);
}
