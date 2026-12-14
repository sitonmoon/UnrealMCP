#include "Handlers/Assets/UnrealMCPStringTableHandler.h"

#include "Editor.h"
#include "IStringTableEditor.h"
#include "Internationalization/LocKeyFuncs.h"
#include "Internationalization/Regex.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Utils/UnrealMCPUtils.h"

namespace _StringTableHandler
{
	const int32 MaxBatchEntries = 1000;

	TArray<FString> KeyCandidates(const FStringTable& Table)
	{
		TArray<FString> Names;
		Table.EnumerateSourceStrings([&Names](const FString& Key, const FString& Source)
		{
			Names.Add(Key);
			return true;
		});
		return Names;
	}

	struct ListedEntry
	{
		FString Key;
		FString Source;
	};

	struct EntryWrite
	{
		FString Key;
		FString Source;
		bool bReplaceMetadata = false;
		TArray<TPair<FName, FString>> Metadata;
		bool bExists = false;
	};

	struct Issue
	{
		FString Code;
		FString Message;
	};

	FString InvalidIdentityChars()
	{
		return FString::Printf(
			TEXT("%s%c%c"),
			INVALID_NAME_CHARACTERS,
			TextNamespaceUtil::PackageNamespaceStartMarker,
			TextNamespaceUtil::PackageNamespaceEndMarker);
	}

	FUnrealMCPResult IssuesToError(const TArray<Issue>& Issues)
	{
		FString Code = Issues[0].Code;
		TArray<FString> Messages;
		Messages.Reserve(Issues.Num());
		for (const Issue& Issue : Issues)
		{
			if (Issue.Code != Code)
			{
				Code = TEXT("InvalidRequest");
			}
			Messages.Add(Issue.Message);
		}
		return FUnrealMCPResult::Error(Code, FUnrealMCPUtils::JoinMessages(Messages));
	}

	bool ValidateIdentity(const FString& Value, const FText& ErrorContext, FString& OutError)
	{
		if (Value.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s cannot be empty"), *ErrorContext.ToString());
			return false;
		}

		FText Reason;
		if (!FName::IsValidXName(Value, InvalidIdentityChars(), &Reason, &ErrorContext))
		{
			OutError = Reason.ToString();
			return false;
		}
		return true;
	}

	bool ValidateKey(const FString& Key, FString& OutError)
	{
		return ValidateIdentity(Key, NSLOCTEXT("UnrealMCP", "StringTableKey", "Key"), OutError);
	}

	bool ValidateNamespace(const FString& Namespace, FString& OutError)
	{
		return ValidateIdentity(Namespace, NSLOCTEXT("UnrealMCP", "StringTableNamespace", "Namespace"), OutError);
	}

	UStringTable* Load(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError)
	{
		return FUnrealMCPUtils::LoadExactAsset<UStringTable>(Params, TEXT("NotStringTable"), OutCode, OutError);
	}

	int32 CountEntries(const FStringTable& Table)
	{
		int32 Count = 0;
		Table.EnumerateSourceStrings([&Count](const FString&, const FString&)
		{
			++Count;
			return true;
		});
		return Count;
	}

	TSharedPtr<FJsonObject> MetadataToJson(const FStringTable& Table, const FString& Key)
	{
		TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();
		Table.EnumerateMetaData(Key, [&Metadata](FName Id, const FString& Value)
		{
			Metadata->SetStringField(Id.ToString(), Value);
			return true;
		});
		return Metadata;
	}

	TSharedPtr<FJsonObject> EntryToJson(const FStringTable& Table, const FString& Key)
	{
		FString Source;
		Table.GetSourceString(Key, Source);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("key"), Key);
		Json->SetStringField(TEXT("source"), Source);
		Json->SetObjectField(TEXT("metadata"), MetadataToJson(Table, Key));
		return Json;
	}

	TSharedPtr<FJsonObject> InfoToJson(UStringTable* StringTable)
	{
		const FStringTableConstRef Table = StringTable->GetStringTable();
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), StringTable->GetName());
		Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
		Payload->SetStringField(TEXT("namespace"), Table->GetNamespace());
		Payload->SetStringField(TEXT("string_table_id"), StringTable->GetStringTableId().ToString());
		Payload->SetNumberField(TEXT("entry_count"), CountEntries(*Table));
		return Payload;
	}

	void RefreshOpenEditors(UStringTable* StringTable)
	{
		if (!GEditor || !StringTable)
		{
			return;
		}

		UAssetEditorSubsystem* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AssetEditor)
		{
			return;
		}

		const TArray<IAssetEditorInstance*> Editors = AssetEditor->FindEditorsForAsset(StringTable);
		for (IAssetEditorInstance* Editor : Editors)
		{
			if (Editor && Editor->GetEditorName() == FName(TEXT("StringTableEditor")))
			{
				static_cast<IStringTableEditor*>(Editor)->RefreshStringTableEditor();
			}
		}
	}

	FUnrealMCPResult CommitWrite(
		UStringTable* StringTable,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload)
	{
		RefreshOpenEditors(StringTable);
		return FUnrealMCPUtils::FinishAssetWrite(StringTable, Params, Payload, false);
	}

	bool BeginWrite(UStringTable* StringTable, FString& OutError)
	{
		if (!FUnrealMCPUtils::CheckoutPackage(StringTable->GetOutermost(), OutError))
		{
			return false;
		}
		StringTable->SetFlags(RF_Transactional);
		return true;
	}

	bool ReadMetadata(
		const TSharedPtr<FJsonObject>& Object,
		const FString& Label,
		TArray<TPair<FName, FString>>& OutMetadata,
		FString& OutError)
	{
		const TSharedPtr<FJsonObject>* MetadataObject = nullptr;
		if (!Object.IsValid() || !Object->TryGetObjectField(TEXT("metadata"), MetadataObject) || !MetadataObject || !MetadataObject->IsValid())
		{
			OutError = FString::Printf(TEXT("%smetadata must be an object"), *Label);
			return false;
		}

		TSet<FName> SeenIds;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*MetadataObject)->Values)
		{
			if (Pair.Key.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%smetadata id cannot be empty"), *Label);
				return false;
			}

			FText Reason;
			const FText ErrorCtx = NSLOCTEXT("UnrealMCP", "StringTableMetadata", "Metadata");
			if (!FName::IsValidXName(Pair.Key, INVALID_NAME_CHARACTERS, &Reason, &ErrorCtx))
			{
				OutError = FString::Printf(TEXT("%smetadata '%s': %s"), *Label, *Pair.Key, *Reason.ToString());
				return false;
			}

			const FName Id(*Pair.Key);
			if (Id.IsNone() || SeenIds.Contains(Id))
			{
				OutError = FString::Printf(TEXT("%sduplicate metadata id '%s'"), *Label, *Pair.Key);
				return false;
			}
			SeenIds.Add(Id);

			if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::String)
			{
				OutError = FString::Printf(TEXT("%smetadata '%s' must be a string"), *Label, *Pair.Key);
				return false;
			}
			OutMetadata.Add(TPair<FName, FString>(Id, Pair.Value->AsString()));
		}
		return true;
	}

	bool ReadEntry(
		const TSharedPtr<FJsonObject>& Object,
		const FString& Label,
		EntryWrite& OutEntry,
		FString& OutCode,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%smust be an object with key and source"), *Label);
			return false;
		}

		FString Key;
		FString Source;
		if (!Object->TryGetStringField(TEXT("key"), Key) || !Object->TryGetStringField(TEXT("source"), Source))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%srequires key and source"), *Label);
			return false;
		}

		if (!ValidateKey(Key, OutError))
		{
			OutCode = TEXT("InvalidKey");
			OutError = FString::Printf(TEXT("%s%s"), *Label, *OutError);
			return false;
		}

		OutEntry.Key = Key;
		OutEntry.Source = Source;
		OutEntry.bReplaceMetadata = Object->HasField(TEXT("metadata"));
		if (OutEntry.bReplaceMetadata && !ReadMetadata(Object, Label, OutEntry.Metadata, OutError))
		{
			OutCode = TEXT("InvalidMetadata");
			return false;
		}
		return true;
	}

	void ApplyEntry(FStringTable& Table, const EntryWrite& Entry)
	{
		Table.SetSourceString(Entry.Key, Entry.Source);
		if (!Entry.bReplaceMetadata)
		{
			return;
		}

		Table.ClearMetaData(Entry.Key);
		for (const TPair<FName, FString>& Item : Entry.Metadata)
		{
			Table.SetMetaData(Entry.Key, Item.Key, Item.Value);
		}
	}

	void CopyMetadata(const FStringTable& Table, const FString& Key, TArray<TPair<FName, FString>>& OutMetadata)
	{
		Table.EnumerateMetaData(Key, [&OutMetadata](FName Id, const FString& Value)
		{
			OutMetadata.Add(TPair<FName, FString>(Id, Value));
			return true;
		});
	}
}

FUnrealMCPResult FUnrealMCPStringTableHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_entries")) return HandleListEntries(Params);
	if (Method == TEXT("find_entries")) return HandleFindEntries(Params);
	if (Method == TEXT("get_entry")) return HandleGetEntry(Params);
	if (Method == TEXT("set_namespace")) return HandleSetNamespace(Params);
		if (Method == TEXT("set_entries")) return HandleSetEntries(Params);
		if (Method == TEXT("remove_entries")) return HandleRemoveEntries(Params);
	if (Method == TEXT("rename_entry")) return HandleRenameEntry(Params);
	if (Method == TEXT("create")) return HandleCreate(Params);
		return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_StringTableHandler::InfoToJson(StringTable));
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleListEntries(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bIncludeSource = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_source"), false);
	const bool bIncludeMetadata = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_metadata"), false);
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 Limit = 50;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 50, 0, 2000, Limit, LimitError))
	{
		return LimitError;
	}
	const FStringTableConstRef Table = StringTable->GetStringTable();

	TArray<_StringTableHandler::ListedEntry> Listed;
	Table->EnumerateSourceStrings([&Listed](const FString& Key, const FString& Source)
	{
		_StringTableHandler::ListedEntry Entry;
		Entry.Key = Key;
		Entry.Source = Source;
		Listed.Add(Entry);
		return true;
	});
	Listed.Sort([](const _StringTableHandler::ListedEntry& A, const _StringTableHandler::ListedEntry& B)
	{
		return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
	});

	const int32 Total = Listed.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit <= 0 ? Total : FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Entries;
	Entries.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const _StringTableHandler::ListedEntry& Entry = Listed[Index];
		if (!bIncludeSource && !bIncludeMetadata)
		{
			Entries.Add(MakeShared<FJsonValueString>(Entry.Key));
			continue;
		}

		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("key"), Entry.Key);
		if (bIncludeSource)
		{
			Item->SetStringField(TEXT("source"), Entry.Source);
		}
		if (bIncludeMetadata)
		{
			Item->SetObjectField(TEXT("metadata"), _StringTableHandler::MetadataToJson(*Table, Entry.Key));
		}
		Entries.Add(MakeShared<FJsonValueObject>(Item));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Entries.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Entries.Num() < Total);
	Payload->SetArrayField(TEXT("entries"), Entries);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleGetEntry(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Key = FUnrealMCPUtils::GetStringParam(Params, TEXT("key"));
	if (!_StringTableHandler::ValidateKey(Key, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidKey"), Error);
	}

	const FStringTableConstRef Table = StringTable->GetStringTable();
	if (!Table->FindEntry(Key).IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("EntryNotFound"),
			FString::Printf(TEXT("Entry '%s' not found"), *Key),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"),
				Key,
				FUnrealMCPUtils::SuggestNameMatches(
					_StringTableHandler::KeyCandidates(*Table),
					Key,
					5)));
	}
	return FUnrealMCPResult::Ok(_StringTableHandler::EntryToJson(*Table, Key));
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleSetNamespace(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString Namespace;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("namespace"), Namespace))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("namespace is required"));
	}
	if (!_StringTableHandler::ValidateNamespace(Namespace, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidNamespace"), Error);
	}

	FStringTableRef Table = StringTable->GetMutableStringTable();
	if (Table->GetNamespace().Equals(Namespace, ESearchCase::CaseSensitive))
	{
		TSharedPtr<FJsonObject> Payload = _StringTableHandler::InfoToJson(StringTable);
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, StringTable, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetStringTableNamespace", "Set String Table Namespace"));
		StringTable->Modify();
		Table->SetNamespace(Namespace);
	}
	return _StringTableHandler::CommitWrite(StringTable, Params, _StringTableHandler::InfoToJson(StringTable));
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleSetEntry(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	_StringTableHandler::EntryWrite Entry;
	if (!_StringTableHandler::ReadEntry(Params, FString(), Entry, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FStringTableRef Table = StringTable->GetMutableStringTable();
	Entry.bExists = Table->FindEntry(Entry.Key).IsValid();
	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetStringTableEntry", "Set String Table Entry"));
		StringTable->Modify();
		_StringTableHandler::ApplyEntry(*Table, Entry);
	}

	TSharedPtr<FJsonObject> Payload = _StringTableHandler::EntryToJson(*Table, Entry.Key);
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetBoolField(TEXT("created"), !Entry.bExists);
	return _StringTableHandler::CommitWrite(StringTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleSetEntries(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<TSharedPtr<FJsonValue>>* EntriesArray = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("entries"), EntriesArray) || !EntriesArray)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("entries array is required"));
	}
	if (EntriesArray->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("entries must not be empty"));
	}
	if (EntriesArray->Num() > _StringTableHandler::MaxBatchEntries)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("entries contains %d entries; the limit is %d"), EntriesArray->Num(), _StringTableHandler::MaxBatchEntries));
	}

	const bool bOverwrite = FUnrealMCPUtils::GetBoolParam(Params, TEXT("overwrite"), false);
	FStringTableRef Table = StringTable->GetMutableStringTable();
	TSet<FString, FLocKeySetFuncs> SeenKeys;
	TArray<_StringTableHandler::EntryWrite> Prepared;
	TArray<_StringTableHandler::Issue> Issues;
	Prepared.Reserve(EntriesArray->Num());

	for (int32 Index = 0; Index < EntriesArray->Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Value = (*EntriesArray)[Index];
		const TSharedPtr<FJsonObject>* EntryObject = nullptr;
		const FString Label = FString::Printf(TEXT("entries[%d] "), Index);
		if (!Value.IsValid() || !Value->TryGetObject(EntryObject) || !EntryObject || !EntryObject->IsValid())
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = TEXT("InvalidRequest");
			IssueValue.Message = FString::Printf(TEXT("%smust be an object with key and source"), *Label);
			Issues.Add(IssueValue);
			continue;
		}

		_StringTableHandler::EntryWrite Entry;
		if (!_StringTableHandler::ReadEntry(*EntryObject, Label, Entry, Code, Error))
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = Code;
			IssueValue.Message = Error;
			Issues.Add(IssueValue);
			continue;
		}
		if (SeenKeys.Contains(Entry.Key))
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = TEXT("InvalidKey");
			IssueValue.Message = FString::Printf(TEXT("Duplicate key '%s' in request"), *Entry.Key);
			Issues.Add(IssueValue);
			continue;
		}
		SeenKeys.Add(Entry.Key);

		Entry.bExists = Table->FindEntry(Entry.Key).IsValid();
		if (Entry.bExists && !bOverwrite)
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = TEXT("EntryExists");
			IssueValue.Message = FString::Printf(TEXT("Entry '%s' already exists"), *Entry.Key);
			Issues.Add(IssueValue);
			continue;
		}
		Prepared.Add(Entry);
	}

	if (Issues.Num() > 0)
	{
		return _StringTableHandler::IssuesToError(Issues);
	}

	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Created;
	TArray<TSharedPtr<FJsonValue>> Updated;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetStringTableEntries", "Set String Table Entries"));
		StringTable->Modify();
		for (const _StringTableHandler::EntryWrite& Entry : Prepared)
		{
			_StringTableHandler::ApplyEntry(*Table, Entry);
			TSharedPtr<FJsonValue> KeyValue = MakeShared<FJsonValueString>(Entry.Key);
			if (Entry.bExists)
			{
				Updated.Add(KeyValue);
			}
			else
			{
				Created.Add(KeyValue);
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetBoolField(TEXT("overwrite"), bOverwrite);
	Payload->SetNumberField(TEXT("created_count"), Created.Num());
	Payload->SetNumberField(TEXT("updated_count"), Updated.Num());
	Payload->SetArrayField(TEXT("created"), Created);
	Payload->SetArrayField(TEXT("updated"), Updated);
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetNumberField(TEXT("total"), Prepared.Num());
	Payload->SetNumberField(TEXT("count"), Prepared.Num());
	Payload->SetNumberField(TEXT("succeeded"), Created.Num() + Updated.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), false);
	return _StringTableHandler::CommitWrite(StringTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleRemoveEntry(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Key = FUnrealMCPUtils::GetStringParam(Params, TEXT("key"));
	if (!_StringTableHandler::ValidateKey(Key, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidKey"), Error);
	}

	FStringTableRef Table = StringTable->GetMutableStringTable();
	if (!Table->FindEntry(Key).IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("EntryNotFound"),
			FString::Printf(TEXT("Entry '%s' not found"), *Key),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"),
				Key,
				FUnrealMCPUtils::SuggestNameMatches(
					_StringTableHandler::KeyCandidates(*Table),
					Key,
					5)));
	}

	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RemoveStringTableEntry", "Remove String Table Entry"));
		StringTable->Modify();
		Table->RemoveSourceString(Key);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetStringField(TEXT("key"), Key);
	return _StringTableHandler::CommitWrite(StringTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleRemoveEntries(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString MissingMode = FUnrealMCPUtils::GetStringParam(Params, TEXT("missing"), TEXT("skip"));
	MissingMode.TrimStartAndEndInline();
	MissingMode.ToLowerInline();
	if (MissingMode != TEXT("error") && MissingMode != TEXT("skip"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("missing must be 'error' or 'skip'"));
	}

	const TArray<TSharedPtr<FJsonValue>>* KeysArray = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("keys"), KeysArray) || !KeysArray)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys array is required"));
	}
	if (KeysArray->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys must not be empty"));
	}
	if (KeysArray->Num() > _StringTableHandler::MaxBatchEntries)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("keys contains %d entries; the limit is %d"), KeysArray->Num(), _StringTableHandler::MaxBatchEntries));
	}

	const FStringTableConstRef Table = StringTable->GetStringTable();
	TSet<FString, FLocKeySetFuncs> SeenKeys;
	TArray<FString> ToRemove;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<_StringTableHandler::Issue> Issues;

	for (int32 Index = 0; Index < KeysArray->Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Value = (*KeysArray)[Index];
		if (!Value.IsValid() || Value->Type != EJson::String)
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = TEXT("InvalidRequest");
			IssueValue.Message = FString::Printf(TEXT("keys[%d] must be a string"), Index);
			Issues.Add(IssueValue);
			continue;
		}

		const FString Key = Value->AsString();
		if (!_StringTableHandler::ValidateKey(Key, Error))
		{
			_StringTableHandler::Issue IssueValue;
			IssueValue.Code = TEXT("InvalidKey");
			IssueValue.Message = FString::Printf(TEXT("keys[%d] %s"), Index, *Error);
			Issues.Add(IssueValue);
			continue;
		}
		if (SeenKeys.Contains(Key))
		{
			continue;
		}
		SeenKeys.Add(Key);

		if (!Table->FindEntry(Key).IsValid())
		{
			if (MissingMode == TEXT("error"))
			{
				_StringTableHandler::Issue IssueValue;
				IssueValue.Code = TEXT("EntryNotFound");
				IssueValue.Message = FString::Printf(TEXT("Entry '%s' not found"), *Key);
				Issues.Add(IssueValue);
			}
			else
			{
				Skipped.Add(MakeShared<FJsonValueString>(Key));
			}
			continue;
		}
		ToRemove.Add(Key);
	}

	if (Issues.Num() > 0)
	{
		return _StringTableHandler::IssuesToError(Issues);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetStringField(TEXT("missing"), MissingMode);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	if (ToRemove.Num() == 0)
	{
		Payload->SetNumberField(TEXT("removed_count"), 0);
		Payload->SetArrayField(TEXT("removed"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, StringTable, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Removed;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RemoveStringTableEntries", "Remove String Table Entries"));
		StringTable->Modify();
		FStringTableRef Mutable = StringTable->GetMutableStringTable();
		for (const FString& Key : ToRemove)
		{
			Mutable->RemoveSourceString(Key);
			Removed.Add(MakeShared<FJsonValueString>(Key));
		}
	}

	Payload->SetNumberField(TEXT("removed_count"), Removed.Num());
	Payload->SetArrayField(TEXT("removed"), Removed);
	Payload->SetBoolField(TEXT("ok"), Skipped.Num() == 0);
	Payload->SetNumberField(TEXT("total"), Removed.Num() + Skipped.Num());
	Payload->SetNumberField(TEXT("count"), Removed.Num() + Skipped.Num());
	Payload->SetNumberField(TEXT("succeeded"), Removed.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), Removed.Num() > 0 && Skipped.Num() > 0);
	return _StringTableHandler::CommitWrite(StringTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleRenameEntry(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Key = FUnrealMCPUtils::GetStringParam(Params, TEXT("key"));
	const FString NewKey = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_key"));
	if (!_StringTableHandler::ValidateKey(Key, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidKey"), FString::Printf(TEXT("key: %s"), *Error));
	}
	if (!_StringTableHandler::ValidateKey(NewKey, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidKey"), FString::Printf(TEXT("new_key: %s"), *Error));
	}
	if (Key.Equals(NewKey, ESearchCase::CaseSensitive))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_key matches key"));
	}

	FStringTableRef Table = StringTable->GetMutableStringTable();
	if (!Table->FindEntry(Key).IsValid())
	{
		return FUnrealMCPResult::Error(
			TEXT("EntryNotFound"),
			FString::Printf(TEXT("Entry '%s' not found"), *Key),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"),
				Key,
				FUnrealMCPUtils::SuggestNameMatches(
					_StringTableHandler::KeyCandidates(*Table),
					Key,
					5)));
	}
	if (Table->FindEntry(NewKey).IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("EntryExists"), FString::Printf(TEXT("Entry '%s' already exists"), *NewKey));
	}

	if (!_StringTableHandler::BeginWrite(StringTable, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RenameStringTableEntry", "Rename String Table Entry"));
		StringTable->Modify();
		FString Source;
		Table->GetSourceString(Key, Source);
		TArray<TPair<FName, FString>> Metadata;
		_StringTableHandler::CopyMetadata(*Table, Key, Metadata);
		Table->SetSourceString(NewKey, Source);
		for (const TPair<FName, FString>& Item : Metadata)
		{
			Table->SetMetaData(NewKey, Item.Key, Item.Value);
		}
		Table->RemoveSourceString(Key);
	}

	TSharedPtr<FJsonObject> Payload = _StringTableHandler::EntryToJson(*Table, NewKey);
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetStringField(TEXT("previous_key"), Key);
	return _StringTableHandler::CommitWrite(StringTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	bool bSetNamespace = false;
	FString Namespace;
	if (Params.IsValid() && Params->HasField(TEXT("namespace")))
	{
		if (!Params->TryGetStringField(TEXT("namespace"), Namespace))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidNamespace"), TEXT("namespace must be a string"));
		}

		FString Error;
		if (!_StringTableHandler::ValidateNamespace(Namespace, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidNamespace"), Error);
		}
		bSetNamespace = true;
	}

	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UStringTable* StringTable = NewObject<UStringTable>(Package, *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create String Table"));
	}

	if (bSetNamespace)
	{
		FStringTableRef Table = StringTable->GetMutableStringTable();
		if (!Table->GetNamespace().Equals(Namespace, ESearchCase::CaseSensitive))
		{
			Table->SetNamespace(Namespace);
		}
	}

	FUnrealMCPUtils::RegisterCreatedAsset(StringTable);
	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(StringTable, Params, _StringTableHandler::InfoToJson(StringTable), true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(StringTable);
	}
	return Saved;
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(StringTable);
}

FUnrealMCPResult FUnrealMCPStringTableHandler::HandleFindEntries(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStringTable* StringTable = _StringTableHandler::Load(Params, Code, Error);
	if (!StringTable)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Query = FUnrealMCPUtils::GetStringParam(Params, TEXT("query")).TrimStartAndEnd();
	const FString Scope = FUnrealMCPUtils::GetStringParam(Params, TEXT("scope"), TEXT("all")).ToLower();
	if (Scope != TEXT("all") && Scope != TEXT("key") && Scope != TEXT("source"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("scope must be all, key, or source"));
	}
	FUnrealMCPUtils::EUnrealMCPMatchMode MatchMode = FUnrealMCPUtils::EUnrealMCPMatchMode::Contains;
	if (!FUnrealMCPUtils::ParseMatchMode(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("match"), TEXT("contains")), MatchMode))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("match must be eq, contains, or regex"));
	}
	const bool bCaseSensitive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("case_sensitive"), false);
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 MaxEntries = 10000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_entries"), 10000, 1, 100000, MaxEntries, ParamReadError0))
	{
		return ParamReadError0;
	}
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Deadline = Started + MaxSeconds;
	const ESearchCase::Type SearchCase =
		bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase;
	TUniquePtr<FRegexPattern> Pattern;
	if (MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Regex)
	{
		const FString PatternText = bCaseSensitive ? Query : FString::Printf(TEXT("(?i)%s"), *Query);
		Pattern = MakeUnique<FRegexPattern>(PatternText);
	}
	auto TextMatches = [&Query, SearchCase, MatchMode, &Pattern](const FString& Text)
	{
		if (MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Eq)
		{
			return Text.Equals(Query, SearchCase);
		}
		if (MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Contains)
		{
			return Text.Contains(Query, SearchCase);
		}
		FRegexMatcher Matcher(*Pattern, Text);
		return Matcher.FindNext();
	};

	const FStringTableConstRef Table = StringTable->GetStringTable();
	TArray<_StringTableHandler::ListedEntry> Matched;
	int32 Scanned = 0;
	FString Stopped;
	Table->EnumerateSourceStrings(
		[&Matched, &Scanned, &Stopped, MaxEntries, Deadline, Scope, &TextMatches](
			const FString& Key, const FString& Source)
		{
			if (Scanned >= MaxEntries)
			{
				Stopped = TEXT("entries");
				return false;
			}
			if ((Scanned & 0xFF) == 0 && FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				return false;
			}
			++Scanned;
			bool bMatch = false;
			if (Scope == TEXT("all") || Scope == TEXT("key"))
			{
				bMatch = TextMatches(Key);
			}
			if (!bMatch && (Scope == TEXT("all") || Scope == TEXT("source")))
			{
				bMatch = TextMatches(Source);
			}
			if (bMatch)
			{
				_StringTableHandler::ListedEntry Entry;
				Entry.Key = Key;
				Entry.Source = Source;
				Matched.Add(Entry);
			}
			return true;
		});
	Matched.Sort([](const _StringTableHandler::ListedEntry& A, const _StringTableHandler::ListedEntry& B)
	{
		return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
	});

	const int32 Total = Matched.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = FMath::Min(Total, Start + Limit);
	TArray<TSharedPtr<FJsonValue>> Entries;
	Entries.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("key"), Matched[Index].Key);
		Item->SetStringField(TEXT("source"), Matched[Index].Source);
		Entries.Add(MakeShareable(new FJsonValueObject(Item)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), StringTable->GetPathName());
	Payload->SetStringField(TEXT("query"), Query);
	Payload->SetStringField(TEXT("scope"), Scope);
	Payload->SetStringField(
		TEXT("match"),
		MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Eq ? TEXT("eq")
			: MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Regex ? TEXT("regex") : TEXT("contains"));
	Payload->SetArrayField(TEXT("entries"), Entries);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Entries.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Entries.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_entries"), Scanned);
	Payload->SetNumberField(TEXT("max_entries"), MaxEntries);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}
