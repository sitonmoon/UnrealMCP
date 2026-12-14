#include "Handlers/Assets/UnrealMCPEnumHandler.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/UserDefinedEnum.h"
#include "Kismet2/EnumEditorUtils.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Utils/UnrealMCPUtils.h"

namespace _EnumHandler
{
	int32 UserEnumeratorCount(const UUserDefinedEnum* Enum)
	{
		return Enum ? FMath::Max(0, Enum->NumEnums() - 1) : 0;
	}

	TSharedPtr<FJsonObject> EnumeratorToJson(const UUserDefinedEnum* Enum, int32 Index)
	{
		const FString FullName = Enum->GetNameStringByIndex(Index);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("name"), FUnrealMCPUtils::EnumeratorShortName(FullName));
		Json->SetStringField(TEXT("display_name"), Enum->GetDisplayNameTextByIndex(Index).ToString());
		Json->SetStringField(TEXT("full_name"), FullName);
		Json->SetNumberField(TEXT("value"), static_cast<double>(Enum->GetValueByIndex(Index)));
		return Json;
	}

	TSharedPtr<FJsonObject> EnumToPayload(UUserDefinedEnum* Enum)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Enum->GetPathName());
		Payload->SetStringField(TEXT("name"), Enum->GetName());
		Payload->SetBoolField(TEXT("bitflags"), FEnumEditorUtils::IsEnumeratorBitflagsType(Enum));
		if (!Enum->EnumDescription.IsEmpty())
		{
			Payload->SetStringField(TEXT("description"), Enum->EnumDescription.ToString());
		}

		TArray<TSharedPtr<FJsonValue>> Values;
		const int32 Count = UserEnumeratorCount(Enum);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Values.Add(MakeShareable(new FJsonValueObject(EnumeratorToJson(Enum, Index))));
		}
		Payload->SetArrayField(TEXT("values"), Values);
		Payload->SetNumberField(TEXT("values_total"), Values.Num());
		Payload->SetNumberField(TEXT("values_count"), Values.Num());
		return Payload;
	}

	int32 FindEnumeratorIndex(const UUserDefinedEnum* Enum, const FString& Name, FString& OutError, TArray<FString>* OutCandidates = nullptr)
	{
		const int32 Count = UserEnumeratorCount(Enum);
		int32 Exact = INDEX_NONE;
		TArray<int32> CaseInsensitive;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FString DisplayName = Enum->GetDisplayNameTextByIndex(Index).ToString();
			const FString FullName = Enum->GetNameStringByIndex(Index);
			const FString ShortName = FUnrealMCPUtils::EnumeratorShortName(FullName);
			if (DisplayName == Name || FullName == Name || ShortName == Name)
			{
				if (Exact != INDEX_NONE && Exact != Index)
				{
					OutError = FString::Printf(TEXT("Enumerator '%s' is ambiguous"), *Name);
					return INDEX_NONE;
				}
				Exact = Index;
			}
			else if (DisplayName.Equals(Name, ESearchCase::IgnoreCase) || ShortName.Equals(Name, ESearchCase::IgnoreCase))
			{
				CaseInsensitive.Add(Index);
			}
		}

		if (Exact != INDEX_NONE)
		{
			return Exact;
		}
		if (CaseInsensitive.Num() == 1)
		{
			return CaseInsensitive[0];
		}
		if (CaseInsensitive.Num() > 1)
		{
			OutError = FString::Printf(TEXT("Enumerator '%s' is ambiguous"), *Name);
			return INDEX_NONE;
		}

		TArray<FString> Names;
		Names.Reserve(Count * 3);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Names.Add(Enum->GetDisplayNameTextByIndex(Index).ToString());
			const FString FullName = Enum->GetNameStringByIndex(Index);
			Names.Add(FullName);
			Names.Add(FUnrealMCPUtils::EnumeratorShortName(FullName));
		}
		const TArray<FString> Matches = FUnrealMCPUtils::SuggestNameMatches(Names, Name);
		if (OutCandidates)
		{
			*OutCandidates = Matches;
		}
		OutError = FString::Printf(TEXT("Enumerator '%s' was not found"), *Name)
			+ FUnrealMCPUtils::SuggestNames(Names, Name);
		return INDEX_NONE;
	}

	bool ResolveEnumeratorIndex(
		const UUserDefinedEnum* Enum,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutIndex,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr)
	{
		if (Params->HasField(TEXT("index")))
		{
			bool bIndexPresent = false;
			int32 Index = INDEX_NONE;
			FString IndexError;
			if (!FUnrealMCPUtils::TryReadPresentInt(
					Params, TEXT("index"), bIndexPresent, Index, IndexError))
			{
				OutError = IndexError;
				return false;
			}
			if (Index < 0 || Index >= UserEnumeratorCount(Enum))
			{
				OutError = FString::Printf(TEXT("Enumerator index %d is out of range"), Index);
				return false;
			}
			OutIndex = Index;
			return true;
		}

		const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (Name.IsEmpty())
		{
			OutError = TEXT("name or index is required");
			return false;
		}

		const int32 Index = FindEnumeratorIndex(Enum, Name, OutError, OutCandidates);
		if (Index == INDEX_NONE)
		{
			return false;
		}
		OutIndex = Index;
		return true;
	}

	bool HasDisplayName(const UUserDefinedEnum* Enum, const FString& DisplayName, int32 IgnoreIndex = INDEX_NONE)
	{
		const int32 Count = UserEnumeratorCount(Enum);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Index != IgnoreIndex && Enum->GetDisplayNameTextByIndex(Index).ToString() == DisplayName)
			{
				return true;
			}
		}
		return false;
	}

	bool AddEnumerator(UUserDefinedEnum* Enum, const FString& DisplayName, FString& OutError)
	{
		if (HasDisplayName(Enum, DisplayName))
		{
			OutError = FString::Printf(TEXT("Enumerator '%s' already exists"), *DisplayName);
			return false;
		}

		const int32 CountBefore = Enum->NumEnums();
		FEnumEditorUtils::AddNewEnumeratorForUserDefinedEnum(Enum);
		if (Enum->NumEnums() != CountBefore + 1)
		{
			OutError = FString::Printf(TEXT("Failed to add enumerator '%s'"), *DisplayName);
			return false;
		}

		const int32 AddedIndex = Enum->NumEnums() - 2;
		if (AddedIndex < 0 || !FEnumEditorUtils::SetEnumeratorDisplayName(Enum, AddedIndex, FText::FromString(DisplayName)))
		{
			if (AddedIndex >= 0)
			{
				FEnumEditorUtils::RemoveEnumeratorFromUserDefinedEnum(Enum, AddedIndex);
			}
			OutError = FString::Printf(TEXT("Enumerator name '%s' is invalid or already used"), *DisplayName);
			return false;
		}
		return true;
	}
}

FUnrealMCPResult FUnrealMCPEnumHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get")) return HandleGet(Params);
	if (Method == TEXT("add_value")) return HandleAddValue(Params);
	if (Method == TEXT("remove_value")) return HandleRemoveValue(Params);
	if (Method == TEXT("rename_value")) return HandleRenameValue(Params);
	if (Method == TEXT("set_bitflags")) return HandleSetBitflags(Params);
		return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UUserDefinedEnum* FUnrealMCPEnumHandler::LoadEnum(const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		OutError = TEXT("Exact enum asset path is required");
		return nullptr;
	}
	return FUnrealMCPUtils::LoadAssetOfClass<UUserDefinedEnum>(Path, OutError);
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	TArray<FString> Names = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("values"));
	if (Names.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("values must be a non-empty array of enumerator names"));
	}

	TSet<FString> Seen;
	for (FString& Name : Names)
	{
		Name.TrimStartAndEndInline();
		if (Name.IsEmpty() || Name == TEXT("(INVALID)"))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Enumerator names must be non-empty"));
		}
		if (Seen.Contains(Name))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Duplicate enumerator '%s'"), *Name));
		}
		Seen.Add(Name);
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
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

	UEnum* Created = FEnumEditorUtils::CreateUserDefinedEnum(
		Package,
		*Parsed.AssetName,
		RF_Public | RF_Standalone | RF_Transactional);
	UUserDefinedEnum* Enum = Cast<UUserDefinedEnum>(Created);
	if (!Enum)
	{
		FUnrealMCPUtils::DiscardNewAsset(Created);
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("FEnumEditorUtils::CreateUserDefinedEnum failed"));
	}

	for (const FString& Name : Names)
	{
		if (!_EnumHandler::AddEnumerator(Enum, Name, Error))
		{
			FUnrealMCPUtils::DiscardNewAsset(Enum);
			return FUnrealMCPResult::Error(TEXT("AddValueFailed"), Error);
		}
	}

	if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("bitflags"), false))
	{
		FEnumEditorUtils::SetEnumeratorBitflagsTypeState(Enum, true);
	}

	FAssetRegistryModule::AssetCreated(Enum);
	return FUnrealMCPUtils::FinishAssetWrite(Enum, Params, _EnumHandler::EnumToPayload(Enum), true);
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleGet(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	return FUnrealMCPResult::Ok(_EnumHandler::EnumToPayload(Enum));
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleAddValue(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	Name.TrimStartAndEndInline();
	if (Name.IsEmpty() || Name == TEXT("(INVALID)"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Enum->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_EnumHandler::AddEnumerator(Enum, Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("AddValueFailed"), Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Enum, Params, _EnumHandler::EnumToPayload(Enum));
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleRemoveValue(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	int32 Index = INDEX_NONE;
	TArray<FString> Candidates;
	if (!_EnumHandler::ResolveEnumeratorIndex(Enum, Params, Index, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			TEXT("ValueNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("enumerator"), FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Candidates));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Enum->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const int32 CountBefore = _EnumHandler::UserEnumeratorCount(Enum);
	FEnumEditorUtils::RemoveEnumeratorFromUserDefinedEnum(Enum, Index);
	if (_EnumHandler::UserEnumeratorCount(Enum) != CountBefore - 1)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveValueFailed"), TEXT("Failed to remove enumerator"));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Enum, Params, _EnumHandler::EnumToPayload(Enum));
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleRenameValue(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	NewName.TrimStartAndEndInline();
	if (NewName.IsEmpty() || NewName == TEXT("(INVALID)"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is required"));
	}

	int32 Index = INDEX_NONE;
	TArray<FString> Candidates;
	if (!_EnumHandler::ResolveEnumeratorIndex(Enum, Params, Index, Error, &Candidates))
	{
		return FUnrealMCPResult::Error(
			TEXT("ValueNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("enumerator"), FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Candidates));
	}

	if (Enum->GetDisplayNameTextByIndex(Index).ToString() == NewName)
	{
		return FUnrealMCPResult::Ok(_EnumHandler::EnumToPayload(Enum));
	}

	if (_EnumHandler::HasDisplayName(Enum, NewName, Index))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Enumerator '%s' already exists"), *NewName));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Enum->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FEnumEditorUtils::SetEnumeratorDisplayName(Enum, Index, FText::FromString(NewName)))
	{
		return FUnrealMCPResult::Error(TEXT("RenameValueFailed"), FString::Printf(TEXT("Enumerator name '%s' is invalid or already used"), *NewName));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Enum, Params, _EnumHandler::EnumToPayload(Enum));
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleSetBitflags(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}

	const bool bEnabled = FUnrealMCPUtils::GetBoolParam(Params, TEXT("enabled"), true);
	if (FEnumEditorUtils::IsEnumeratorBitflagsType(Enum) == bEnabled)
	{
		return FUnrealMCPResult::Ok(_EnumHandler::EnumToPayload(Enum));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Enum->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FEnumEditorUtils::SetEnumeratorBitflagsTypeState(Enum, bEnabled);
	return FUnrealMCPUtils::FinishAssetWrite(Enum, Params, _EnumHandler::EnumToPayload(Enum));
}

FUnrealMCPResult FUnrealMCPEnumHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UUserDefinedEnum* Enum = LoadEnum(Params, Error);
	if (!Enum)
	{
		return FUnrealMCPUtils::AssetLoadFailed(Params, Error);
	}
	return FUnrealMCPUtils::DeleteAssetObject(Enum);
}
