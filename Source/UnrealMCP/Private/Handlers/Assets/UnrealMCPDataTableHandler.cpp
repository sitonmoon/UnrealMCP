#include "Handlers/Assets/UnrealMCPDataTableHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "DataTableEditorUtils.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"

namespace _DataTableHandler
{
	const int32 MaxBatchRows = 1000;

	UDataTable* LoadDataTable(const TSharedPtr<FJsonObject>& Params, FString& OutError)
	{
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		return FUnrealMCPUtils::LoadAssetOfClass<UDataTable>(Path, OutError);
	}

	TSharedPtr<FJsonObject> RowToJson(const UDataTable* DataTable, FName RowName)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("row_name"), RowName.ToString());
		if (const uint8* RowData = DataTable->FindRowUnchecked(RowName))
		{
			Json->SetObjectField(TEXT("values"), FUnrealMCPUtils::StructToJson(DataTable->RowStruct, RowData));
		}
		return Json;
	}

	FUnrealMCPResult RejectIfComposite(const UDataTable* DataTable)
	{
		if (DataTable && DataTable->IsA<UCompositeDataTable>())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidDataTable"),
				TEXT("CompositeDataTable rows cannot be added or removed"));
		}
		return FUnrealMCPResult::Ok();
	}

	struct PreparedRowData
	{
		FName RowName;
		FString RowNameString;
		uint8* Data = nullptr;
		bool bExists = false;
	};

	struct PreparedRowBatch
	{
		UScriptStruct* Struct = nullptr;
		TArray<PreparedRowData> Rows;

		explicit PreparedRowBatch(UScriptStruct* InStruct)
			: Struct(InStruct)
		{
		}

		PreparedRowBatch(const PreparedRowBatch&) = delete;
		PreparedRowBatch& operator=(const PreparedRowBatch&) = delete;

		~PreparedRowBatch()
		{
			if (!Struct)
			{
				return;
			}
			for (PreparedRowData& Row : Rows)
			{
				if (Row.Data)
				{
					Struct->DestroyStruct(Row.Data);
					FMemory::Free(Row.Data);
					Row.Data = nullptr;
				}
			}
		}

		uint8* AllocateRow()
		{
			uint8* Data = static_cast<uint8*>(FMemory::Malloc(Struct->GetStructureSize()));
			Struct->InitializeStruct(Data);
			return Data;
		}
	};

	bool PreparePatchedRow(
		UDataTable* DataTable,
		PreparedRowBatch& Batch,
		const FName RowName,
		const FString& RowNameString,
		const TSharedPtr<FJsonObject>& Values,
		FString& OutError)
	{
		uint8* Existing = DataTable->FindRowUnchecked(RowName);
		if (!Existing)
		{
			OutError = FString::Printf(TEXT("Row '%s' not found"), *RowNameString);
			return false;
		}

		uint8* TempData = Batch.AllocateRow();
		DataTable->RowStruct->CopyScriptStruct(TempData, Existing);
		if (!FUnrealMCPUtils::ApplyJsonFieldsToStruct(Values, DataTable->RowStruct, TempData, OutError))
		{
			DataTable->RowStruct->DestroyStruct(TempData);
			FMemory::Free(TempData);
			return false;
		}

		PreparedRowData Prepared;
		Prepared.RowName = RowName;
		Prepared.RowNameString = RowNameString;
		Prepared.Data = TempData;
		Prepared.bExists = true;
		Batch.Rows.Add(Prepared);
		return true;
	}

	bool IsRowMissingError(const FString& Error)
	{
		return Error.StartsWith(TEXT("Row '")) && Error.EndsWith(TEXT(" not found"));
	}

	FUnrealMCPResult RowNotFoundError(
		const UDataTable* DataTable,
		const FString& RowName,
		const FString& Message = FString())
	{
		TArray<FString> Names;
		if (DataTable)
		{
			for (const TPair<FName, uint8*>& Pair : DataTable->GetRowMap())
			{
				Names.Add(Pair.Key.ToString());
			}
		}
		const TArray<FString> Matches = FUnrealMCPUtils::SuggestNameMatches(Names, RowName, 5);
		FString Text = Message.IsEmpty() ? FString::Printf(TEXT("Row '%s' not found"), *RowName) : Message;
		if (Matches.Num() > 0)
		{
			Text += FUnrealMCPUtils::SuggestNames(Names, RowName, 5);
		}
		return FUnrealMCPResult::Error(
			TEXT("RowNotFound"), Text, FUnrealMCPUtils::NotFoundDetails(TEXT("row"), RowName, Matches));
	}

	FUnrealMCPResult RowsNotFoundError(
		const UDataTable* DataTable,
		const TArray<FString>& RowNames,
		const FString& Message)
	{
		TArray<FString> Names;
		if (DataTable)
		{
			for (const TPair<FName, uint8*>& Pair : DataTable->GetRowMap())
			{
				Names.Add(Pair.Key.ToString());
			}
		}
		TArray<FString> Matches;
		for (const FString& RowName : RowNames)
		{
			for (const FString& Match : FUnrealMCPUtils::SuggestNameMatches(Names, RowName, 5))
			{
				Matches.AddUnique(Match);
				if (Matches.Num() >= 5)
				{
					break;
				}
			}
			if (Matches.Num() >= 5)
			{
				break;
			}
		}
		const FString Requested = RowNames.Num() > 0 ? RowNames[0] : FString();
		return FUnrealMCPResult::Error(
			TEXT("RowNotFound"), Message, FUnrealMCPUtils::NotFoundDetails(TEXT("row"), Requested, Matches));
	}
}

FUnrealMCPResult FUnrealMCPDataTableHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("import"))
	{
		const FUnrealMCPResult Busy = FUnrealMCPUtils::RejectEditorBusy();
		if (!Busy.bOk)
		{
			return Busy;
		}
	}
	if (Method == TEXT("get_schema")) return HandleGetSchema(Params);
	if (Method == TEXT("get_row_count")) return HandleGetRowCount(Params);
	if (Method == TEXT("list_rows")) return HandleListRows(Params);
	if (Method == TEXT("find_rows")) return HandleFindRows(Params);
	if (Method == TEXT("get_row")) return HandleGetRow(Params);
	if (Method == TEXT("set_row")) return HandleSetRow(Params);
	if (Method == TEXT("set_rows")) return HandleSetRows(Params);
		if (Method == TEXT("update_rows")) return HandleUpdateRows(Params);
	if (Method == TEXT("remove_row")) return HandleRemoveRow(Params);
	if (Method == TEXT("remove_rows")) return HandleRemoveRows(Params);
	if (Method == TEXT("create")) return HandleCreate(Params);
		if (Method == TEXT("export")) return HandleExport(Params);
	if (Method == TEXT("import")) return HandleImport(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleGetSchema(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}

	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::DescribeStruct(DataTable->RowStruct);
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	if (DataTable->IsA(UCompositeDataTable::StaticClass()))
	{
		TArray<TSharedPtr<FJsonValue>> Parents;
		if (const FArrayProperty* ParentProperty =
				FindFProperty<FArrayProperty>(DataTable->GetClass(), TEXT("ParentTables")))
		{
			FScriptArrayHelper Helper(
				ParentProperty, ParentProperty->ContainerPtrToValuePtr<void>(DataTable));
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				UDataTable* Parent = *reinterpret_cast<UDataTable**>(Helper.GetRawPtr(Index));
				Parents.Add(MakeShared<FJsonValueString>(
					Parent ? Parent->GetPathName() : FString()));
			}
		}
		Payload->SetArrayField(TEXT("parent_tables"), Parents);
		Payload->SetNumberField(TEXT("parent_tables_total"), Parents.Num());
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleGetRowCount(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetNumberField(TEXT("total"), DataTable->GetRowMap().Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleListRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	const bool bIncludeValues = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_values"), false);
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
	const int32 Total = DataTable->GetRowMap().Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit <= 0 ? Total : FMath::Min(Total, Start + Limit);
	TArray<FName> RowNames = DataTable->GetRowNames();
	RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });

	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FName RowName = RowNames[Index];
		if (bIncludeValues)
		{
			Rows.Add(MakeShareable(new FJsonValueObject(_DataTableHandler::RowToJson(DataTable, RowName))));
		}
		else
		{
			Rows.Add(MakeShareable(new FJsonValueString(RowName.ToString())));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Rows.Num() < Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	Payload->SetArrayField(TEXT("rows"), Rows);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleGetRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	const FString RowName = FUnrealMCPUtils::GetStringParam(Params, TEXT("row_name"));
	if (RowName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_name is required"));
	}
	if (!DataTable->FindRowUnchecked(*RowName))
	{
		return _DataTableHandler::RowNotFoundError(DataTable, RowName);
	}

	return FUnrealMCPResult::Ok(_DataTableHandler::RowToJson(DataTable, *RowName));
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleSetRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}

	const FString RowName = FUnrealMCPUtils::GetStringParam(Params, TEXT("row_name"));
	TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (RowName.IsEmpty() || !Values.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_name and values are required"));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowData);

	uint8* RowData = DataTable->FindRowUnchecked(*RowName);
	bool bCreated = false;
	if (!RowData)
	{
		RowData = FDataTableEditorUtils::AddRow(DataTable, *RowName);
		bCreated = true;
	}
	if (!RowData)
	{
		return FUnrealMCPResult::Error(TEXT("RowWriteFailed"), TEXT("Failed to create or find row"));
	}

	if (!FUnrealMCPUtils::JsonToStruct(Values, DataTable->RowStruct, RowData, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRowData"), Error);
	}

	FDataTableEditorUtils::BroadcastPostChange(DataTable, bCreated
		? FDataTableEditorUtils::EDataTableChangeInfo::RowList
		: FDataTableEditorUtils::EDataTableChangeInfo::RowData);

	TSharedPtr<FJsonObject> Payload = _DataTableHandler::RowToJson(DataTable, *RowName);
	Payload->SetBoolField(TEXT("created"), bCreated);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleSetRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}
	const FUnrealMCPResult CompositeError = _DataTableHandler::RejectIfComposite(DataTable);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	const TArray<TSharedPtr<FJsonValue>>* RowsArray = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("rows"), RowsArray) || !RowsArray)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows array is required"));
	}
	if (RowsArray->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must not be empty"));
	}
	if (RowsArray->Num() > _DataTableHandler::MaxBatchRows)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("rows contains %d entries; the limit is %d"), RowsArray->Num(), _DataTableHandler::MaxBatchRows));
	}

	const bool bOverwrite = FUnrealMCPUtils::GetBoolParam(Params, TEXT("overwrite"), false);
	_DataTableHandler::PreparedRowBatch Batch(DataTable->RowStruct);
	TSet<FName> SeenNames;
	TArray<FString> ValidationErrors;
	TArray<FString> ExistingRows;

	for (int32 Index = 0; Index < RowsArray->Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Entry = (*RowsArray)[Index];
		const TSharedPtr<FJsonObject>* RowObject = nullptr;
		if (!Entry.IsValid() || !Entry->TryGetObject(RowObject) || !RowObject || !RowObject->IsValid())
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] must be an object with row_name and values"), Index));
			continue;
		}

		FString RowNameString = FUnrealMCPUtils::GetStringParam(*RowObject, TEXT("row_name"));
		RowNameString.TrimStartAndEndInline();
		TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(*RowObject, TEXT("values"));
		if (RowNameString.IsEmpty() || !Values.IsValid())
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] requires row_name and values"), Index));
			continue;
		}

		const FName RowName(*RowNameString);
		if (RowName == NAME_None)
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] has an invalid row_name"), Index));
			continue;
		}
		if (SeenNames.Contains(RowName))
		{
			ValidationErrors.Add(FString::Printf(TEXT("Duplicate row_name '%s' in request"), *RowNameString));
			continue;
		}
		SeenNames.Add(RowName);

		const bool bExists = DataTable->FindRowUnchecked(RowName) != nullptr;
		if (bExists && !bOverwrite)
		{
			ExistingRows.Add(RowNameString);
			ValidationErrors.Add(FString::Printf(TEXT("Row '%s' already exists"), *RowNameString));
			continue;
		}

		uint8* TempData = Batch.AllocateRow();
		if (!FUnrealMCPUtils::JsonToStruct(Values, DataTable->RowStruct, TempData, Error))
		{
			ValidationErrors.Add(FString::Printf(TEXT("Row '%s': %s"), *RowNameString, *Error));
			DataTable->RowStruct->DestroyStruct(TempData);
			FMemory::Free(TempData);
			continue;
		}

		_DataTableHandler::PreparedRowData Prepared;
		Prepared.RowName = RowName;
		Prepared.RowNameString = RowNameString;
		Prepared.Data = TempData;
		Prepared.bExists = bExists;
		Batch.Rows.Add(Prepared);
	}

	if (ValidationErrors.Num() > 0)
	{
		if (ExistingRows.Num() > 0 && ExistingRows.Num() == ValidationErrors.Num())
		{
			TArray<TSharedPtr<FJsonValue>> RowsJson;
			for (const FString& RowNameString : ExistingRows)
			{
				RowsJson.Add(MakeShared<FJsonValueString>(RowNameString));
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetArrayField(TEXT("rows"), RowsJson);
			Details->SetBoolField(TEXT("overwrite"), bOverwrite);
			return FUnrealMCPResult::Error(
				TEXT("RowExists"),
				TEXT("Some rows already exist; pass overwrite=true to replace them"),
				Details);
		}
		return FUnrealMCPResult::Error(TEXT("InvalidRowData"), FUnrealMCPUtils::JoinMessages(ValidationErrors));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Created;
	TArray<TSharedPtr<FJsonValue>> Updated;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetDataTableRows", "Set Data Table Rows"));
		FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
		DataTable->Modify();

		for (_DataTableHandler::PreparedRowData& Prepared : Batch.Rows)
		{
			uint8* RowData = Prepared.bExists ? DataTable->FindRowUnchecked(Prepared.RowName) : nullptr;
			if (RowData)
			{
				DataTable->RowStruct->CopyScriptStruct(RowData, Prepared.Data);
				Updated.Add(MakeShareable(new FJsonValueString(Prepared.RowNameString)));
			}
			else
			{
				DataTable->AddRow(Prepared.RowName, *reinterpret_cast<const FTableRowBase*>(Prepared.Data));
				Created.Add(MakeShareable(new FJsonValueString(Prepared.RowNameString)));
			}
		}

		FDataTableEditorUtils::BroadcastPostChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetBoolField(TEXT("overwrite"), bOverwrite);
	Payload->SetNumberField(TEXT("created_count"), Created.Num());
	Payload->SetNumberField(TEXT("updated_count"), Updated.Num());
	Payload->SetArrayField(TEXT("created"), Created);
	Payload->SetArrayField(TEXT("updated"), Updated);
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetNumberField(TEXT("total"), Batch.Rows.Num());
	Payload->SetNumberField(TEXT("count"), Batch.Rows.Num());
	Payload->SetNumberField(TEXT("succeeded"), Created.Num() + Updated.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), false);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleUpdateRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}
	const FUnrealMCPResult CompositeError = _DataTableHandler::RejectIfComposite(DataTable);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	FString RowNameString = FUnrealMCPUtils::GetStringParam(Params, TEXT("row_name"));
	RowNameString.TrimStartAndEndInline();
	if (RowNameString.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_name is required"));
	}
	const FName RowName(*RowNameString);
	if (RowName == NAME_None)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_name is invalid"));
	}

	TSharedPtr<FJsonObject> Values;
	if (!FUnrealMCPUtils::ResolveJsonValues(Params, TEXT("field"), true, Values, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	_DataTableHandler::PreparedRowBatch Batch(DataTable->RowStruct);
	if (!_DataTableHandler::PreparePatchedRow(DataTable, Batch, RowName, RowNameString, Values, Error))
	{
		if (_DataTableHandler::IsRowMissingError(Error))
		{
			return _DataTableHandler::RowNotFoundError(DataTable, RowNameString, Error);
		}
		return FUnrealMCPResult::Error(TEXT("InvalidRowData"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "UpdateDataTableRow", "Update Data Table Row"));
		FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowData);
		DataTable->Modify();

		uint8* RowData = DataTable->FindRowUnchecked(RowName);
		if (!RowData)
		{
			return _DataTableHandler::RowNotFoundError(DataTable, RowNameString);
		}
		DataTable->RowStruct->CopyScriptStruct(RowData, Batch.Rows[0].Data);

		FDataTableEditorUtils::BroadcastPostChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowData);
	}

	TSharedPtr<FJsonObject> Payload = _DataTableHandler::RowToJson(DataTable, RowName);
	TArray<TSharedPtr<FJsonValue>> UpdatedFields;
	for (const auto& Pair : Values->Values)
	{
		UpdatedFields.Add(MakeShareable(new FJsonValueString(Pair.Key)));
	}
	Payload->SetArrayField(TEXT("updated_fields"), UpdatedFields);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleUpdateRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}
	const FUnrealMCPResult CompositeError = _DataTableHandler::RejectIfComposite(DataTable);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	const TArray<TSharedPtr<FJsonValue>>* RowsArray = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("rows"), RowsArray) || !RowsArray)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows array is required"));
	}
	if (RowsArray->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must not be empty"));
	}
	if (RowsArray->Num() > _DataTableHandler::MaxBatchRows)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("rows contains %d entries; the limit is %d"), RowsArray->Num(), _DataTableHandler::MaxBatchRows));
	}

	_DataTableHandler::PreparedRowBatch Batch(DataTable->RowStruct);
	TSet<FName> SeenNames;
	TArray<FString> ValidationErrors;
	TArray<FString> MissingErrors;
	TArray<FString> MissingRowNames;

	for (int32 Index = 0; Index < RowsArray->Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Entry = (*RowsArray)[Index];
		const TSharedPtr<FJsonObject>* RowObject = nullptr;
		if (!Entry.IsValid() || !Entry->TryGetObject(RowObject) || !RowObject || !RowObject->IsValid())
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] must be an object with row_name and values"), Index));
			continue;
		}

		FString RowNameString = FUnrealMCPUtils::GetStringParam(*RowObject, TEXT("row_name"));
		RowNameString.TrimStartAndEndInline();
		if (RowNameString.IsEmpty())
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] requires row_name"), Index));
			continue;
		}

		const FName RowName(*RowNameString);
		if (RowName == NAME_None)
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] has an invalid row_name"), Index));
			continue;
		}
		if (SeenNames.Contains(RowName))
		{
			ValidationErrors.Add(FString::Printf(TEXT("Duplicate row_name '%s' in request"), *RowNameString));
			continue;
		}
		SeenNames.Add(RowName);

		FString ValuesError;
		TSharedPtr<FJsonObject> Values;
		if (!FUnrealMCPUtils::ResolveJsonValues(*RowObject, TEXT("field"), true, Values, ValuesError))
		{
			ValidationErrors.Add(FString::Printf(TEXT("rows[%d] %s"), Index, *ValuesError));
			continue;
		}

		FString PatchError;
		if (!_DataTableHandler::PreparePatchedRow(DataTable, Batch, RowName, RowNameString, Values, PatchError))
		{
			if (_DataTableHandler::IsRowMissingError(PatchError))
			{
				MissingErrors.Add(PatchError);
				MissingRowNames.Add(RowNameString);
			}
			else
			{
				ValidationErrors.Add(FString::Printf(TEXT("Row '%s': %s"), *RowNameString, *PatchError));
			}
		}
	}

	if (ValidationErrors.Num() > 0)
	{
		ValidationErrors.Append(MissingErrors);
		return FUnrealMCPResult::Error(TEXT("InvalidRowData"), FUnrealMCPUtils::JoinMessages(ValidationErrors));
	}
	if (MissingErrors.Num() > 0)
	{
		return _DataTableHandler::RowsNotFoundError(
			DataTable, MissingRowNames, FUnrealMCPUtils::JoinMessages(MissingErrors));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Updated;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "UpdateDataTableRows", "Update Data Table Rows"));
		FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowData);
		DataTable->Modify();

		for (_DataTableHandler::PreparedRowData& Prepared : Batch.Rows)
		{
			uint8* RowData = DataTable->FindRowUnchecked(Prepared.RowName);
			if (!RowData)
			{
				return _DataTableHandler::RowNotFoundError(DataTable, Prepared.RowNameString);
			}
			DataTable->RowStruct->CopyScriptStruct(RowData, Prepared.Data);
			Updated.Add(MakeShareable(new FJsonValueString(Prepared.RowNameString)));
		}

		FDataTableEditorUtils::BroadcastPostChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowData);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetNumberField(TEXT("updated_count"), Updated.Num());
	Payload->SetArrayField(TEXT("updated"), Updated);
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetNumberField(TEXT("total"), Batch.Rows.Num());
	Payload->SetNumberField(TEXT("count"), Batch.Rows.Num());
	Payload->SetNumberField(TEXT("succeeded"), Updated.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), false);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleRemoveRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	const FString RowName = FUnrealMCPUtils::GetStringParam(Params, TEXT("row_name"));
	if (RowName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_name is required"));
	}
	if (!DataTable->FindRowUnchecked(*RowName))
	{
		return _DataTableHandler::RowNotFoundError(DataTable, RowName);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (!FDataTableEditorUtils::RemoveRow(DataTable, *RowName))
	{
		return FUnrealMCPResult::Error(TEXT("RowWriteFailed"), TEXT("Failed to remove row"));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("removed"), RowName);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleRemoveRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}
	const FUnrealMCPResult CompositeError = _DataTableHandler::RejectIfComposite(DataTable);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	FString MissingMode = FUnrealMCPUtils::GetStringParam(Params, TEXT("missing"), TEXT("skip"));
	MissingMode.TrimStartAndEndInline();
	MissingMode.ToLowerInline();
	if (MissingMode != TEXT("error") && MissingMode != TEXT("skip"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("missing must be 'error' or 'skip'"));
	}

	const TArray<TSharedPtr<FJsonValue>>* NamesArray = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("row_names"), NamesArray) || !NamesArray)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_names array is required"));
	}
	if (NamesArray->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("row_names must not be empty"));
	}
	if (NamesArray->Num() > _DataTableHandler::MaxBatchRows)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("row_names contains %d entries; the limit is %d"), NamesArray->Num(), _DataTableHandler::MaxBatchRows));
	}

	TArray<FName> ToRemove;
	TSet<FName> SeenNames;
	TArray<TSharedPtr<FJsonValue>> Skipped;
	TArray<FString> InvalidErrors;
	TArray<FString> MissingErrors;
	TArray<FString> MissingRowNames;

	for (int32 Index = 0; Index < NamesArray->Num(); ++Index)
	{
		const TSharedPtr<FJsonValue>& Entry = (*NamesArray)[Index];
		if (!Entry.IsValid() || Entry->Type != EJson::String)
		{
			InvalidErrors.Add(FString::Printf(TEXT("row_names[%d] must be a string"), Index));
			continue;
		}

		FString RowNameString = Entry->AsString();
		RowNameString.TrimStartAndEndInline();
		if (RowNameString.IsEmpty())
		{
			InvalidErrors.Add(FString::Printf(TEXT("row_names[%d] is empty"), Index));
			continue;
		}

		const FName RowName(*RowNameString);
		if (RowName == NAME_None)
		{
			InvalidErrors.Add(FString::Printf(TEXT("row_names[%d] is invalid"), Index));
			continue;
		}
		if (SeenNames.Contains(RowName))
		{
			continue;
		}
		SeenNames.Add(RowName);

		if (!DataTable->FindRowUnchecked(RowName))
		{
			if (MissingMode == TEXT("error"))
			{
				MissingErrors.Add(FString::Printf(TEXT("Row '%s' not found"), *RowNameString));
				MissingRowNames.Add(RowNameString);
			}
			else
			{
				Skipped.Add(MakeShareable(new FJsonValueString(RowNameString)));
			}
			continue;
		}

		ToRemove.Add(RowName);
	}

	if (InvalidErrors.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FUnrealMCPUtils::JoinMessages(InvalidErrors));
	}
	if (MissingErrors.Num() > 0)
	{
		return _DataTableHandler::RowsNotFoundError(
			DataTable, MissingRowNames, FUnrealMCPUtils::JoinMessages(MissingErrors));
	}

	if (ToRemove.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
		Payload->SetStringField(TEXT("missing"), MissingMode);
		Payload->SetNumberField(TEXT("removed_count"), 0);
		Payload->SetArrayField(TEXT("removed"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetArrayField(TEXT("skipped"), Skipped);
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, DataTable, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Removed;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "RemoveDataTableRows", "Remove Data Table Rows"));
		FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
		DataTable->Modify();

		for (const FName RowName : ToRemove)
		{
			DataTable->RemoveRow(RowName);
			Removed.Add(MakeShareable(new FJsonValueString(RowName.ToString())));
		}

		FDataTableEditorUtils::BroadcastPostChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetStringField(TEXT("missing"), MissingMode);
	Payload->SetNumberField(TEXT("removed_count"), Removed.Num());
	Payload->SetArrayField(TEXT("removed"), Removed);
	Payload->SetArrayField(TEXT("skipped"), Skipped);
	Payload->SetBoolField(TEXT("ok"), Skipped.Num() == 0);
	Payload->SetNumberField(TEXT("total"), Removed.Num() + Skipped.Num());
	Payload->SetNumberField(TEXT("count"), Removed.Num() + Skipped.Num());
	Payload->SetNumberField(TEXT("succeeded"), Removed.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("failed_count"), 0);
	Payload->SetBoolField(TEXT("partial"), Removed.Num() > 0 && Skipped.Num() > 0);
	return FUnrealMCPUtils::FinishAssetWrite(DataTable, Params, Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString RowStructName = FUnrealMCPUtils::GetStringParam(Params, TEXT("row_struct"));
	if (Path.IsEmpty() || RowStructName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path and row_struct are required"));
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	UScriptStruct* RowStruct = FUnrealMCPUtils::ResolveStruct(RowStructName, Error);
	if (!RowStruct)
	{
		return FUnrealMCPResult::Error(
			TEXT("StructNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("struct"), RowStructName, TArray<FString>()));
	}
	if (!FDataTableEditorUtils::IsValidTableStruct(RowStruct))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRowStruct"), TEXT("Struct must inherit FTableRowBase"));
	}

	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("AlreadyExists"), FString::Printf(TEXT("Package already exists: %s"), *Parsed.PackageName));
	}

	UPackage* Package = CreatePackage(*Parsed.PackageName);
	if (!Package)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create package"));
	}

	UDataTable* DataTable = NewObject<UDataTable>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!DataTable)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create DataTable asset"));
	}
	DataTable->RowStruct = RowStruct;
	FAssetRegistryModule::AssetCreated(DataTable);
	Package->MarkPackageDirty();

	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	if (!FUnrealMCPUtils::SaveNewAsset(DataTable, bSave, Error))
	{
		return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetStringField(TEXT("row_struct"), RowStruct->GetPathName());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact DataTable path is required"));
	}

	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(DataTable);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleExport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}

	const FString Format = FUnrealMCPUtils::GetStringParam(Params, TEXT("format"), TEXT("csv")).ToLower();
	if (Format != TEXT("csv") && Format != TEXT("json"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("format must be csv or json"));
	}

	const int32 TotalRows = DataTable->GetRowMap().Num();
	int32 RowOffset = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("row_offset"), 0, 0, MAX_int32, RowOffset, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 RowLimit = 0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("row_limit"), 0, 0, MAX_int32, RowLimit, ParamReadError1))
	{
		return ParamReadError1;
	}
	FString Text;
	int32 ExportedRows = TotalRows;
	if (RowOffset > 0 || RowLimit > 0)
	{
		TArray<FName> RowNames = DataTable->GetRowNames();
		RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		const int32 Start = FMath::Clamp(RowOffset, 0, TotalRows);
		const int32 End = RowLimit <= 0
			? TotalRows
			: FMath::Min(TotalRows, Start + RowLimit);
		UDataTable* Subset = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Subset->RowStruct = DataTable->RowStruct;
		for (int32 Index = Start; Index < End; ++Index)
		{
			const FName RowName = RowNames[Index];
			const uint8* RowData = DataTable->FindRowUnchecked(RowName);
			if (RowData)
			{
				Subset->AddRow(RowName, *reinterpret_cast<const FTableRowBase*>(RowData));
			}
		}
		ExportedRows = Subset->GetRowMap().Num();
		Text = Format == TEXT("csv") ? Subset->GetTableAsCSV() : Subset->GetTableAsJSON();
	}
	else
	{
		Text = Format == TEXT("csv") ? DataTable->GetTableAsCSV() : DataTable->GetTableAsJSON();
	}
	const int32 MaxChars = 8 * 1024 * 1024;
	if (Text.Len() > MaxChars)
	{
		return FUnrealMCPResult::Error(
			TEXT("TextTooLarge"),
			FString::Printf(TEXT("Export is %d characters; the limit is %d"), Text.Len(), MaxChars));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetStringField(TEXT("format"), Format);
	Payload->SetNumberField(TEXT("row_count"), TotalRows);
	Payload->SetNumberField(TEXT("rows_exported"), ExportedRows);
	Payload->SetNumberField(TEXT("row_offset"), RowOffset);
	Payload->SetNumberField(TEXT("row_limit"), RowLimit);
	Payload->SetStringField(TEXT("text"), Text);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleImport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	if (!DataTable->RowStruct)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidDataTable"), TEXT("DataTable has no RowStruct"));
	}
	const FUnrealMCPResult CompositeError = _DataTableHandler::RejectIfComposite(DataTable);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	const FString Text = FUnrealMCPUtils::GetStringParam(Params, TEXT("text"));
	if (Text.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("text is required"));
	}
	const int32 MaxChars = 8 * 1024 * 1024;
	if (Text.Len() > MaxChars)
	{
		return FUnrealMCPResult::Error(
			TEXT("TextTooLarge"),
			FString::Printf(TEXT("Import text is %d characters; the limit is %d"), Text.Len(), MaxChars));
	}
	const FString Format = FUnrealMCPUtils::GetStringParam(Params, TEXT("format"), TEXT("csv")).ToLower();
	if (Format != TEXT("csv") && Format != TEXT("json"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("format must be csv or json"));
	}

	const bool bDryRun = FUnrealMCPUtils::GetBoolParam(Params, TEXT("dry_run"), true);
	const bool bAllowProblems = FUnrealMCPUtils::GetBoolParam(Params, TEXT("allow_problems"), false);
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);

	// The engine importers call EmptyTable() before parsing, so parse into a transient
	// table first and only touch the real asset after the import has been validated.
	UDataTable* Staging = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	Staging->RowStruct = DataTable->RowStruct;
	const TArray<FString> Problems = Format == TEXT("csv")
		? Staging->CreateTableFromCSVString(Text)
		: Staging->CreateTableFromJSONString(Text);
	const int32 ImportedCount = Staging->GetRowMap().Num();
	const int32 PreviousCount = DataTable->GetRowMap().Num();

	TArray<TSharedPtr<FJsonValue>> ProblemJson;
	for (const FString& Problem : Problems)
	{
		ProblemJson.Add(MakeShareable(new FJsonValueString(Problem)));
	}

	if (!bDryRun && Problems.Num() > 0 && !bAllowProblems)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetArrayField(TEXT("problems"), ProblemJson);
		Details->SetNumberField(TEXT("row_count"), ImportedCount);
		Details->SetNumberField(TEXT("previous_row_count"), PreviousCount);
		return FUnrealMCPResult::Error(
			TEXT("ImportProblems"),
			TEXT("Import found problems; fix them, set allow_problems=true, or use dry_run=true"),
			Details);
	}

	bool bApplied = false;
	if (!bDryRun)
	{
		if (!FUnrealMCPUtils::CheckoutPackage(DataTable->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}

		UScriptStruct* RowStruct = DataTable->RowStruct;
		const bool bWasDirty =
			DataTable->GetOutermost() && DataTable->GetOutermost()->IsDirty();
		TArray<TPair<FName, TArray<uint8>>> RowSnapshot;
		if (bSave && RowStruct)
		{
			for (const TPair<FName, uint8*>& Pair : DataTable->GetRowMap())
			{
				TArray<uint8> Data;
				Data.SetNumUninitialized(RowStruct->GetStructureSize());
				RowStruct->InitializeStruct(Data.GetData());
				RowStruct->CopyScriptStruct(Data.GetData(), Pair.Value);
				RowSnapshot.Emplace(Pair.Key, MoveTemp(Data));
			}
		}

		{
			const FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "ImportDataTable", "Import Data Table"));
			FDataTableEditorUtils::BroadcastPreChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
			DataTable->Modify();
			DataTable->EmptyTable();
			for (const TPair<FName, uint8*>& Pair : Staging->GetRowMap())
			{
				DataTable->AddRow(Pair.Key, *reinterpret_cast<const FTableRowBase*>(Pair.Value));
			}
			FDataTableEditorUtils::BroadcastPostChange(DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
		}

		if (!FUnrealMCPUtils::CheckoutAndSave(DataTable, bSave, Error))
		{
			FString RollbackError;
			bool bRolledBack = false;
			if (bSave && RowStruct)
			{
				FDataTableEditorUtils::BroadcastPreChange(
					DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
				DataTable->Modify();
				DataTable->EmptyTable();
				for (const TPair<FName, TArray<uint8>>& Pair : RowSnapshot)
				{
					DataTable->AddRow(
						Pair.Key,
						*reinterpret_cast<const FTableRowBase*>(Pair.Value.GetData()));
				}
				FDataTableEditorUtils::BroadcastPostChange(
					DataTable, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
				bRolledBack = true;
				if (DataTable->GetOutermost())
				{
					DataTable->GetOutermost()->SetDirtyFlag(bWasDirty);
				}
			}
			for (TPair<FName, TArray<uint8>>& Pair : RowSnapshot)
			{
				RowStruct->DestroyStruct(Pair.Value.GetData());
			}
			RowSnapshot.Reset();

			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("path"), DataTable->GetPathName());
			Details->SetBoolField(TEXT("applied"), false);
			Details->SetBoolField(TEXT("saved"), false);
			Details->SetBoolField(
				TEXT("dirty"),
				DataTable->GetOutermost() && DataTable->GetOutermost()->IsDirty());
			Details->SetBoolField(TEXT("rolled_back"), bRolledBack);
			if (!RollbackError.IsEmpty())
			{
				Details->SetStringField(TEXT("rollback_error"), RollbackError);
			}
			Details->SetStringField(
				TEXT("hint"),
				TEXT("The previous rows were restored; retry datatable_import or fix the save error"));
			return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error, Details);
		}
		for (TPair<FName, TArray<uint8>>& Pair : RowSnapshot)
		{
			RowStruct->DestroyStruct(Pair.Value.GetData());
		}
		RowSnapshot.Reset();
		bApplied = true;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetStringField(TEXT("format"), Format);
	Payload->SetBoolField(TEXT("dry_run"), bDryRun);
	Payload->SetBoolField(TEXT("applied"), bApplied);
	Payload->SetBoolField(TEXT("allow_problems"), bAllowProblems);
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), bApplied && bSave);
	Payload->SetBoolField(
		TEXT("dirty"),
		DataTable->GetOutermost() && DataTable->GetOutermost()->IsDirty());
	Payload->SetBoolField(TEXT("rolled_back"), false);
	Payload->SetNumberField(TEXT("row_count"), ImportedCount);
	Payload->SetNumberField(TEXT("previous_row_count"), PreviousCount);
	Payload->SetNumberField(TEXT("problem_count"), Problems.Num());
	Payload->SetArrayField(TEXT("problems"), ProblemJson);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDataTableHandler::HandleFindRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UDataTable* DataTable = _DataTableHandler::LoadDataTable(Params, Error);
	if (!DataTable)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	const TSharedPtr<FJsonObject> Multiple = FUnrealMCPUtils::GetObjectParam(Params, TEXT("filters"));
	const FString SingleColumn = FUnrealMCPUtils::GetStringParam(Params, TEXT("column")).TrimStartAndEnd();
	TArray<TPair<FString, TSharedPtr<FJsonValue>>> Filters;
	if (Multiple.IsValid() && Multiple->Values.Num() > 0)
	{
		if (!SingleColumn.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("pass either column/value or filters, not both"));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Multiple->Values)
		{
			if (!Pair.Value.IsValid() || Pair.Value->Type == EJson::Null
				|| Pair.Value->Type == EJson::Object || Pair.Value->Type == EJson::Array)
			{
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"),
					FString::Printf(TEXT("filters['%s'] must be a string, number, or bool"), *Pair.Key));
			}
			Filters.Emplace(Pair.Key, Pair.Value);
		}
	}
	else
	{
		if (SingleColumn.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("column is required"));
		}
		const TSharedPtr<FJsonValue> Value = Params.IsValid() ? Params->TryGetField(TEXT("value")) : nullptr;
		if (!Value.IsValid() || Value->Type == EJson::Null
			|| Value->Type == EJson::Object || Value->Type == EJson::Array)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("value must be a string, number, or bool"));
		}
		Filters.Emplace(SingleColumn, Value);
	}
	const FString Column = Filters[0].Key;
	FUnrealMCPUtils::EUnrealMCPMatchMode MatchMode = FUnrealMCPUtils::EUnrealMCPMatchMode::Eq;
	if (!FUnrealMCPUtils::ParseMatchMode(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("match"), TEXT("eq")), MatchMode))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("match must be eq, contains, or regex"));
	}

	TArray<FString> FieldNames;
	if (DataTable->RowStruct)
	{
		for (TFieldIterator<FProperty> It(DataTable->RowStruct); It; ++It)
		{
			FieldNames.Add(It->GetName());
		}
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Filter : Filters)
	{
		if (!DataTable->RowStruct || !DataTable->RowStruct->FindPropertyByName(FName(*Filter.Key)))
		{
			const TArray<FString> Candidates =
				FUnrealMCPUtils::SuggestNameMatches(FieldNames, Filter.Key, 5);
			FString Message = FString::Printf(TEXT("Column '%s' was not found"), *Filter.Key);
			Message += FUnrealMCPUtils::SuggestNames(FieldNames, Filter.Key, 5);
			return FUnrealMCPResult::Error(
				TEXT("ColumnNotFound"),
				Message,
				FUnrealMCPUtils::NotFoundDetails(TEXT("column"), Filter.Key, Candidates));
		}
	}
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 MaxScan = 5000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_scan"), 5000, 1, 100000, MaxScan, ParamReadError0))
	{
		return ParamReadError0;
	}
	const bool bCaseSensitive = FUnrealMCPUtils::GetBoolParam(Params, TEXT("case_sensitive"), false);
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.0, MAX_dbl, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Deadline = Started + MaxSeconds;

	TArray<FName> RowNames = DataTable->GetRowNames();
	RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	TArray<TSharedPtr<FJsonValue>> Matches;
	int32 Total = 0;
	int32 Scanned = 0;
	FString Stopped;
	const int32 ScanCount = FMath::Min(RowNames.Num(), MaxScan);
	for (int32 Index = 0; Index < ScanCount; ++Index)
	{
		if (MaxSeconds <= 0.0 || FPlatformTime::Seconds() > Deadline)
		{
			Stopped = TEXT("time");
			break;
		}
		++Scanned;
		const FName RowName = RowNames[Index];
		const uint8* RowData = DataTable->FindRowUnchecked(RowName);
		if (!RowData)
		{
			continue;
		}
		TSharedPtr<FJsonObject> MatchedValues = MakeShared<FJsonObject>();
		TSharedPtr<FJsonValue> Actual;
		bool bMatch = true;
		FString MatchError;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& FilterSpec : Filters)
		{
			TSharedPtr<FJsonValue> Cell;
			if (!FUnrealMCPUtils::StructPropertyToJson(
					DataTable->RowStruct, RowData, FilterSpec.Key, Cell, Error)
				|| !Cell.IsValid())
			{
				bMatch = false;
				break;
			}
			if (!FUnrealMCPUtils::JsonValueMatches(
					Cell, FilterSpec.Value, MatchMode, bCaseSensitive, MatchError))
			{
				bMatch = false;
				if (!MatchError.IsEmpty())
				{
					return FUnrealMCPResult::Error(TEXT("InvalidRequest"), MatchError);
				}
				break;
			}
			if (!Actual.IsValid())
			{
				Actual = Cell;
			}
			MatchedValues->SetField(FilterSpec.Key, Cell);
		}
		if (!bMatch)
		{
			continue;
		}
		const int32 MatchIndex = Total++;
		if (MatchIndex < Offset || MatchIndex >= Offset + Limit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("row"), RowName.ToString());
		Row->SetStringField(TEXT("column"), Column);
		Row->SetField(TEXT("value"), Actual);
		Row->SetObjectField(TEXT("values"), MatchedValues);
		Matches.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), DataTable->GetPathName());
	Payload->SetStringField(TEXT("column"), Column);
	Payload->SetField(TEXT("value"), Filters[0].Value);
	Payload->SetStringField(
		TEXT("match"),
		MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Contains ? TEXT("contains")
			: MatchMode == FUnrealMCPUtils::EUnrealMCPMatchMode::Regex ? TEXT("regex") : TEXT("eq"));
	TSharedPtr<FJsonObject> FiltersJson = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonValue>>& FilterJson : Filters)
	{
		FiltersJson->SetField(FilterJson.Key, FilterJson.Value);
	}
	Payload->SetObjectField(TEXT("filters"), FiltersJson);
	Payload->SetArrayField(TEXT("matches"), Matches);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Matches.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Matches.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_rows"), Scanned);
	Payload->SetNumberField(TEXT("max_scan"), MaxScan);
	Payload->SetBoolField(TEXT("scan_truncated"), RowNames.Num() > MaxScan || !Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty() && RowNames.Num() <= MaxScan);
	Payload->SetStringField(
		TEXT("stopped_reason"), !Stopped.IsEmpty() ? Stopped : (RowNames.Num() > MaxScan ? TEXT("scan") : TEXT("")));
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}
