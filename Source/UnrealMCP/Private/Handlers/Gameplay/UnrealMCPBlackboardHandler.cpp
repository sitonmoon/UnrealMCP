#include "Handlers/Gameplay/UnrealMCPBlackboardHandler.h"

#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"

namespace _BlackboardHandler
{
	constexpr int32 MaxCreateKeys = 100;
	constexpr int32 MaxBuildKeys = 500;
	constexpr int32 MaxListKeys = 1000;

	const TArray<FString>& CreateKeyFields()
	{
		static const TArray<FString> Fields = {
			TEXT("name"),
			TEXT("key_type"),
			TEXT("type"),
			TEXT("base_class"),
			TEXT("enum_name"),
			TEXT("enum_asset"),
			TEXT("description"),
			TEXT("category"),
			TEXT("instance_synced"),
		};
		return Fields;
	}

	const TArray<FString>& BuildKeyFields()
	{
		static const TArray<FString> Fields = {
			TEXT("name"),
			TEXT("key_type"),
			TEXT("type"),
			TEXT("type_class"),
			TEXT("base_class"),
			TEXT("enum_name"),
			TEXT("enum_asset"),
			TEXT("description"),
			TEXT("category"),
			TEXT("instance_synced"),
			TEXT("inherited"),
		};
		return Fields;
	}

	const TArray<FString>& SetKeyFields()
	{
		static const TArray<FString> Fields = {
			TEXT("name"),
			TEXT("new_name"),
			TEXT("key_type"),
			TEXT("base_class"),
			TEXT("enum_name"),
			TEXT("enum_asset"),
			TEXT("description"),
			TEXT("category"),
			TEXT("instance_synced"),
		};
		return Fields;
	}

	FUnrealMCPResult ValidateKeyFields(
		const TSharedPtr<FJsonObject>& KeyJson,
		const TCHAR* Role,
		const TArray<FString>& Allowed,
		int32 Index = INDEX_NONE)
	{
		if (!KeyJson.IsValid())
		{
			return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : KeyJson->Values)
		{
			if (Allowed.Contains(Pair.Key))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("kind"), Role);
			Details->SetStringField(TEXT("parameter"), Pair.Key);
			Details->SetStringField(TEXT("unknown"), Pair.Key);
			if (Index >= 0)
			{
				Details->SetNumberField(TEXT("index"), Index);
			}
			TArray<TSharedPtr<FJsonValue>> AllowedValues;
			for (const FString& Field : Allowed)
			{
				AllowedValues.Add(MakeShared<FJsonValueString>(Field));
			}
			Details->SetArrayField(TEXT("allowed"), AllowedValues);
			TArray<TSharedPtr<FJsonValue>> Suggestions;
			for (const FString& Suggestion : FUnrealMCPUtils::SuggestNameMatches(Allowed, Pair.Key))
			{
				Suggestions.Add(MakeShared<FJsonValueString>(Suggestion));
			}
			if (Suggestions.Num() > 0)
			{
				Details->SetArrayField(TEXT("suggestions"), Suggestions);
			}
			return FUnrealMCPResult::Error(
				TEXT("UnknownParameter"),
				FString::Printf(TEXT("Unknown field '%s' in %s"), *Pair.Key, Role),
				Details);
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	struct FUnrealMCPBlackboardKeySpec
	{
		FString Name;
		FString KeyType;
		FString BaseClass;
		FString EnumName;
		FString EnumAsset;
		FString Description;
		FString Category;
		bool bInstanceSynced = false;
	};

	const TArray<FString>& KeyFieldNames()
	{
		static const TArray<FString> Fields = {
			TEXT("id"),
			TEXT("name"),
			TEXT("type"),
			TEXT("type_class"),
			TEXT("display_name"),
			TEXT("base_class"),
			TEXT("enum_name"),
			TEXT("enum_asset"),
			TEXT("description"),
			TEXT("category"),
			TEXT("instance_synced"),
			TEXT("inherited"),
		};
		return Fields;
	}

	bool ReadKeySpec(
		const TSharedPtr<FJsonObject>& Json,
		FUnrealMCPBlackboardKeySpec& OutSpec,
		FString& OutError)
	{
		if (!Json.IsValid())
		{
			OutError = TEXT("each key must be an object");
			return false;
		}
		OutSpec.Name = FUnrealMCPUtils::GetStringParam(Json, TEXT("name")).TrimStartAndEnd();
		if (OutSpec.Name.IsEmpty())
		{
			OutError = TEXT("key name is required");
			return false;
		}
		OutSpec.KeyType = FUnrealMCPUtils::GetStringParam(Json, TEXT("key_type"));
		if (OutSpec.KeyType.IsEmpty())
		{
			OutSpec.KeyType = FUnrealMCPUtils::GetStringParam(Json, TEXT("type"));
		}
		if (OutSpec.KeyType.IsEmpty())
		{
			OutSpec.KeyType = FUnrealMCPUtils::GetStringParam(Json, TEXT("type_class")).TrimStartAndEnd();
		}
		OutSpec.BaseClass = FUnrealMCPUtils::GetStringParam(Json, TEXT("base_class")).TrimStartAndEnd();
		OutSpec.EnumName = FUnrealMCPUtils::GetStringParam(Json, TEXT("enum_name")).TrimStartAndEnd();
		OutSpec.EnumAsset = FUnrealMCPUtils::GetStringParam(Json, TEXT("enum_asset")).TrimStartAndEnd();
		OutSpec.Description = FUnrealMCPUtils::GetStringParam(Json, TEXT("description"));
		OutSpec.Category = FUnrealMCPUtils::GetStringParam(Json, TEXT("category"));
		OutSpec.bInstanceSynced = FUnrealMCPUtils::GetBoolParam(Json, TEXT("instance_synced"), false);
		return true;
	}

	UBlackboardData* Load(
		const TSharedPtr<FJsonObject>& Params,
		FString& OutCode,
		FString& OutError)
	{
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("path is required");
			return nullptr;
		}

		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = (OutError.Contains(TEXT("not found")) || OutError.Contains(TEXT("Failed to load")))
				? TEXT("AssetNotFound")
				: TEXT("InvalidPath");
			return nullptr;
		}

		UBlackboardData* Data = Cast<UBlackboardData>(Object);
		if (!Data)
		{
			OutCode = TEXT("NotBlackboard");
			OutError = FString::Printf(TEXT("Asset '%s' is not a Blackboard Data asset"), *Object->GetPathName());
			return nullptr;
		}
		return Data;
	}

	FUnrealMCPResult RejectIfPlaying()
	{
		if (FUnrealMCPUtils::IsPlayActive())
		{
			return FUnrealMCPResult::Error(
				TEXT("EditorInPlay"),
				TEXT("Blackboard writes are not allowed during Play or Simulate"));
		}
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	void AddIdentityFields(const TSharedPtr<FJsonObject>& Payload, const UBlackboardData* Data)
	{
		Payload->SetStringField(TEXT("name"), Data ? Data->GetName() : FString());
		Payload->SetStringField(TEXT("path"), Data ? Data->GetPathName() : FString());
		Payload->SetStringField(TEXT("class"), Data && Data->GetClass() ? Data->GetClass()->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("package"),
			Data && Data->GetOutermost() ? Data->GetOutermost()->GetName() : FString());
	}

	TSharedPtr<FJsonObject> KeyJson(const UBlackboardData* Data, FBlackboard::FKey KeyID)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		const FBlackboardEntry* Entry = Data ? Data->GetKey(KeyID) : nullptr;
		Row->SetNumberField(TEXT("id"), static_cast<int32>(KeyID));
		Row->SetBoolField(TEXT("inherited"), Data && KeyID < Data->GetFirstKeyID());
		if (!Entry)
		{
			return Row;
		}

		Row->SetStringField(TEXT("name"), Entry->EntryName.ToString());
		Row->SetBoolField(TEXT("instance_synced"), Entry->bInstanceSynced != 0);
#if WITH_EDITORONLY_DATA
		Row->SetStringField(TEXT("description"), Entry->EntryDescription);
		Row->SetStringField(
			TEXT("category"), Entry->EntryCategory.IsNone() ? FString() : Entry->EntryCategory.ToString());
#endif

		TSharedPtr<FJsonObject> KeyType = FUnrealMCPUtils::DescribeBlackboardKeyType(Entry->KeyType);
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : KeyType->Values)
		{
			if (Pair.Key == TEXT("class"))
			{
				Row->SetField(TEXT("type_class"), Pair.Value);
			}
			else
			{
				Row->SetField(Pair.Key, Pair.Value);
			}
		}
		return Row;
	}

	TArray<FString> KeyNames(const UBlackboardData* Data)
	{
		TArray<FString> Names;
		if (Data)
		{
			for (int32 KeyID = 0; KeyID < Data->GetNumKeys(); ++KeyID)
			{
				const FBlackboardEntry* Entry = Data->GetKey(static_cast<FBlackboard::FKey>(KeyID));
				if (Entry)
				{
					Names.Add(Entry->EntryName.ToString());
				}
			}
		}
		return Names;
	}

	TArray<TSharedPtr<FJsonValue>> KeyCandidates(const FString& Input)
	{
		TArray<FString> Names = FUnrealMCPUtils::BlackboardKeyTypeNames();
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* KeyClass = *It;
			if (KeyClass && KeyClass->IsChildOf(UBlackboardKeyType::StaticClass()) && !KeyClass->HasAnyClassFlags(CLASS_Abstract))
			{
				Names.AddUnique(KeyClass->GetName());
			}
		}
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& Suggestion : FUnrealMCPUtils::SuggestNameMatches(Names, Input))
		{
			Values.Add(MakeShared<FJsonValueString>(Suggestion));
		}
		return Values;
	}

	FUnrealMCPResult UnknownKeyType(const FString& Input, const FString& Message)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("kind"), TEXT("key_type"));
		Details->SetStringField(TEXT("requested"), Input);
		TArray<TSharedPtr<FJsonValue>> Candidates = KeyCandidates(Input);
		if (Candidates.Num() > 0)
		{
			Details->SetArrayField(TEXT("candidates"), Candidates);
		}
		return FUnrealMCPResult::Error(TEXT("UnknownKeyType"), Message, Details);
	}

	bool ApplyKeyTypeParams(
		UBlackboardKeyType* KeyType,
		const FUnrealMCPBlackboardKeySpec& Spec,
		FString& OutError)
	{
		UClass* KeyClass = KeyType->GetClass();
		if (!Spec.BaseClass.IsEmpty())
		{
			FObjectProperty* BaseClassProperty = CastField<FObjectProperty>(KeyClass->FindPropertyByName(TEXT("BaseClass")));
			if (!BaseClassProperty)
			{
				OutError = FString::Printf(
					TEXT("Blackboard key type '%s' does not accept base_class"), *Spec.KeyType);
				return false;
			}
			UClass* BaseClass = FUnrealMCPUtils::ResolveClass(Spec.BaseClass, OutError);
			if (!BaseClass)
			{
				return false;
			}
			BaseClassProperty->SetObjectPropertyValue_InContainer(KeyType, BaseClass);
		}

		if (!Spec.EnumAsset.IsEmpty())
		{
			FObjectProperty* EnumTypeProperty = CastField<FObjectProperty>(KeyClass->FindPropertyByName(TEXT("EnumType")));
			if (!EnumTypeProperty)
			{
				OutError = FString::Printf(
					TEXT("Blackboard key type '%s' does not accept enum_asset"), *Spec.KeyType);
				return false;
			}
			UEnum* EnumAsset = FUnrealMCPUtils::ResolveEnum(Spec.EnumAsset, OutError);
			if (!EnumAsset)
			{
				return false;
			}
			EnumTypeProperty->SetObjectPropertyValue_InContainer(KeyType, EnumAsset);
		}

		if (!Spec.EnumName.IsEmpty())
		{
			FStrProperty* EnumNameProperty = CastField<FStrProperty>(KeyClass->FindPropertyByName(TEXT("EnumName")));
			if (!EnumNameProperty)
			{
				OutError = FString::Printf(
					TEXT("Blackboard key type '%s' does not accept enum_name"), *Spec.KeyType);
				return false;
			}
			EnumNameProperty->SetPropertyValue_InContainer(KeyType, Spec.EnumName);
		}

		if (FProperty* EnumNameValidProperty = KeyClass->FindPropertyByName(TEXT("bIsEnumNameValid")))
		{
			if (FBoolProperty* EnumNameValid = CastField<FBoolProperty>(EnumNameValidProperty))
			{
				EnumNameValid->SetPropertyValue_InContainer(KeyType, !Spec.EnumName.IsEmpty());
			}
		}
		return true;
	}

	bool ValidateKeyTypeParams(
		UClass* KeyClass,
		const FUnrealMCPBlackboardKeySpec& Spec,
		FString& OutError)
	{
		if (!KeyClass)
		{
			OutError = TEXT("The blackboard key has no key type; specify key_type");
			return false;
		}
		if (!Spec.BaseClass.IsEmpty())
		{
			if (!CastField<FObjectProperty>(KeyClass->FindPropertyByName(TEXT("BaseClass"))))
			{
				OutError = FString::Printf(
					TEXT("Blackboard key type '%s' does not accept base_class"), *Spec.KeyType);
				return false;
			}
			if (!FUnrealMCPUtils::ResolveClass(Spec.BaseClass, OutError))
			{
				return false;
			}
		}
		if (!Spec.EnumAsset.IsEmpty())
		{
			if (!CastField<FObjectProperty>(KeyClass->FindPropertyByName(TEXT("EnumType"))))
			{
				OutError = FString::Printf(
					TEXT("Blackboard key type '%s' does not accept enum_asset"), *Spec.KeyType);
				return false;
			}
			if (!FUnrealMCPUtils::ResolveEnum(Spec.EnumAsset, OutError))
			{
				return false;
			}
		}
		if (!Spec.EnumName.IsEmpty()
			&& !CastField<FStrProperty>(KeyClass->FindPropertyByName(TEXT("EnumName"))))
		{
			OutError = FString::Printf(
				TEXT("Blackboard key type '%s' does not accept enum_name"), *Spec.KeyType);
			return false;
		}
		return true;
	}

	FUnrealMCPResult CreateKeyType(
		UBlackboardData* Data,
		const FUnrealMCPBlackboardKeySpec& Spec,
		UBlackboardKeyType*& OutKeyType)
	{
		FString ResolveError;
		UClass* KeyClass = FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(Spec.KeyType, ResolveError);
		if (!KeyClass)
		{
			return UnknownKeyType(Spec.KeyType, ResolveError);
		}
		UBlackboardKeyType* KeyType = NewObject<UBlackboardKeyType>(Data, KeyClass);
		if (!KeyType)
		{
			return FUnrealMCPResult::Error(
				TEXT("CreateFailed"),
				FString::Printf(TEXT("Failed to create key type '%s'"), *Spec.KeyType));
		}
		FString ApplyError;
		if (!ApplyKeyTypeParams(KeyType, Spec, ApplyError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ApplyError);
		}
		OutKeyType = KeyType;
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	FUnrealMCPResult CommitKey(
		UBlackboardData* Data,
		const FUnrealMCPBlackboardKeySpec& Spec,
		UBlackboardKeyType* KeyType,
		int32& OutKeyID)
	{
		FBlackboardEntry Entry;
		Entry.EntryName = FName(*Spec.Name);
		Entry.KeyType = KeyType;
		Entry.bInstanceSynced = Spec.bInstanceSynced ? 1 : 0;
#if WITH_EDITORONLY_DATA
		Entry.EntryDescription = Spec.Description;
		Entry.EntryCategory = Spec.Category.IsEmpty() ? NAME_None : FName(*Spec.Category);
#endif
		Data->Modify();
		OutKeyID = Data->GetFirstKeyID() + Data->Keys.Num();
		Data->Keys.Add(Entry);
		return FUnrealMCPResult::Ok(MakeShared<FJsonObject>());
	}

	FUnrealMCPResult AddKeyToData(
		UBlackboardData* Data,
		const FUnrealMCPBlackboardKeySpec& Spec,
		int32& OutKeyID)
	{
		const FName KeyName(*Spec.Name);
		const FBlackboard::FKey ExistingID = Data->GetKeyID(KeyName);
		if (ExistingID != FBlackboard::InvalidKey)
		{
			if (ExistingID < Data->GetFirstKeyID())
			{
				return FUnrealMCPResult::Error(
					TEXT("InheritedKeyExists"),
					FString::Printf(TEXT("Key '%s' is already defined by the parent blackboard"), *Spec.Name));
			}
			return FUnrealMCPResult::Error(
				TEXT("KeyExists"),
				FString::Printf(TEXT("Key '%s' already exists"), *Spec.Name));
		}

		UBlackboardKeyType* KeyType = nullptr;
		const FUnrealMCPResult Created = CreateKeyType(Data, Spec, KeyType);
		if (!Created.bOk)
		{
			return Created;
		}
		return CommitKey(Data, Spec, KeyType, OutKeyID);
	}

	void NotifyKeysChanged(UBlackboardData* Data, bool bParentChanged)
	{
		if (!Data)
		{
			return;
		}
		if (bParentChanged)
		{
			Data->UpdateParentKeys();
		}
		Data->UpdateIfHasSynchronizedKeys();
		Data->PropagateKeyChangesToDerivedBlackboardAssets();
#if WITH_EDITOR
		UBlackboardData::OnBlackboardDataChanged.Broadcast(Data);
#endif
		Data->MarkPackageDirty();
	}

	struct FBlackboardReferencingTrees
	{
		TArray<TSharedPtr<FJsonValue>> Rows;
		int32 ScannedTrees = 0;
		bool Truncated = false;
		FString StoppedReason;
		double ElapsedMs = 0.0;
	};

	FBlackboardReferencingTrees ReferencingTrees(
		const UBlackboardData* Data,
		int32 MaxTrees,
		double MaxSeconds)
	{
		FBlackboardReferencingTrees Result;
		const double Started = FPlatformTime::Seconds();
		const double Deadline = Started + FMath::Max(0.1, MaxSeconds);
		TArray<FString> TreePaths;
		if (Data)
		{
			for (TObjectIterator<UBehaviorTree> It; It; ++It)
			{
				if (FPlatformTime::Seconds() > Deadline)
				{
					Result.Truncated = true;
					Result.StoppedReason = TEXT("time");
					break;
				}
				UBehaviorTree* Tree = *It;
				if (!Tree || Tree->HasAnyFlags(RF_ClassDefaultObject))
				{
					continue;
				}
				++Result.ScannedTrees;
				const UBlackboardData* TreeBlackboard = Tree->GetBlackboardAsset();
				if (TreeBlackboard && (TreeBlackboard == Data || TreeBlackboard->IsChildOf(*Data)))
				{
					if (TreePaths.Num() >= MaxTrees)
					{
						Result.Truncated = true;
						Result.StoppedReason = TEXT("trees");
						break;
					}
					TreePaths.AddUnique(Tree->GetPathName());
				}
			}
		}
		TreePaths.Sort();
		for (const FString& TreePath : TreePaths)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"), TreePath);
			Result.Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Result.ElapsedMs = (FPlatformTime::Seconds() - Started) * 1000.0;
		return Result;
	}

	void WriteReferencingTrees(
		const TSharedPtr<FJsonObject>& Payload,
		const TCHAR* ArrayKey,
		const FBlackboardReferencingTrees& Ref)
	{
		const FString Prefix(ArrayKey);
		Payload->SetArrayField(ArrayKey, Ref.Rows);
		Payload->SetNumberField(Prefix + TEXT("_total"), Ref.Rows.Num());
		Payload->SetBoolField(Prefix + TEXT("_total_exact"), !Ref.Truncated);
		Payload->SetBoolField(Prefix + TEXT("_truncated"), Ref.Truncated);
		Payload->SetStringField(Prefix + TEXT("_stopped_reason"), Ref.StoppedReason);
		Payload->SetNumberField(Prefix + TEXT("_scanned_trees"), Ref.ScannedTrees);
		Payload->SetNumberField(Prefix + TEXT("_elapsed_ms"), static_cast<int32>(Ref.ElapsedMs));
	}

	FBlackboardReferencingTrees CollectReferencingTrees(
		const TSharedPtr<FJsonObject>& Params,
		const UBlackboardData* Data)
	{
		const int32 MaxTrees = FMath::Clamp(
			FUnrealMCPUtils::GetIntParam(Params, TEXT("max_trees"), 50), 1, 5000);
		const double MaxSeconds = FMath::Clamp(
			FUnrealMCPUtils::GetNumberParam(Params, TEXT("max_seconds"), 1.0), 0.1, 10.0);
		return ReferencingTrees(Data, MaxTrees, MaxSeconds);
	}

	TArray<TSharedPtr<FJsonValue>> CollectIssues(const UBlackboardData* Data)
	{
		TArray<TSharedPtr<FJsonValue>> Issues;
		if (!Data)
		{
			return Issues;
		}
		auto AddIssue = [&Issues](const TCHAR* Code, const FString& Name, const TCHAR* Severity)
		{
			TSharedPtr<FJsonObject> Issue = MakeShared<FJsonObject>();
			Issue->SetStringField(TEXT("code"), Code);
			Issue->SetStringField(TEXT("name"), Name);
			Issue->SetStringField(TEXT("severity"), Severity);
			Issues.Add(MakeShared<FJsonValueObject>(Issue));
		};
		TSet<FName> SeenNames;
		for (int32 KeyIndex = 0; KeyIndex < Data->Keys.Num(); ++KeyIndex)
		{
			const FBlackboardEntry& Entry = Data->Keys[KeyIndex];
			if (!Entry.KeyType)
			{
				AddIssue(TEXT("missing_key_type"), Entry.EntryName.ToString(), TEXT("error"));
			}
			else
			{
				TSharedPtr<FJsonObject> TypeInfo = FUnrealMCPUtils::DescribeBlackboardKeyType(Entry.KeyType);
				const FString Alias = TypeInfo->GetStringField(TEXT("type"));
				const FString EnumName = TypeInfo->HasField(TEXT("enum_name"))
					? TypeInfo->GetStringField(TEXT("enum_name")) : FString();
				const bool bHasEnumAsset = TypeInfo->HasField(TEXT("enum_asset"));
				if (Alias == TEXT("enum") && !bHasEnumAsset && EnumName.IsEmpty())
				{
					AddIssue(TEXT("invalid_key_enum"), Entry.EntryName.ToString(), TEXT("error"));
				}
				else if (Alias == TEXT("native_enum"))
				{
					if (EnumName.IsEmpty())
					{
						AddIssue(TEXT("invalid_key_enum"), Entry.EntryName.ToString(), TEXT("error"));
					}
					else if (!FindObject<UEnum>(ANY_PACKAGE, *EnumName))
					{
						AddIssue(TEXT("unknown_enum"), Entry.EntryName.ToString(), TEXT("error"));
					}
				}
			}
			if (SeenNames.Contains(Entry.EntryName))
			{
				AddIssue(TEXT("duplicate_key"), Entry.EntryName.ToString(), TEXT("error"));
			}
			SeenNames.Add(Entry.EntryName);
		}
		if (Data->Parent && !Data->IsValid())
		{
			AddIssue(TEXT("parent_key_conflict"), Data->Parent->GetPathName(), TEXT("warning"));
		}
		return Issues;
	}
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_keys")) return HandleListKeys(Params);
	if (Method == TEXT("list_key_types")) return HandleListKeyTypes(Params);
	if (Method == TEXT("add_key")) return HandleAddKey(Params);
	if (Method == TEXT("add_keys_many")) return HandleAddKeysMany(Params);
	if (Method == TEXT("set_key")) return HandleSetKey(Params);
	if (Method == TEXT("remove_key")) return HandleRemoveKey(Params);
	if (Method == TEXT("set_parent")) return HandleSetParent(Params);
	if (Method == TEXT("export")) return HandleExport(Params);
	if (Method == TEXT("build")) return HandleBuild(Params);
	if (Method == TEXT("set_keys_many")) return HandleSetKeysMany(Params);
	if (Method == TEXT("remove_keys_many")) return HandleRemoveKeysMany(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}

	TArray<TSharedPtr<FJsonValue>> KeyArray;
	if (Params->HasField(TEXT("keys")))
	{
		const TArray<TSharedPtr<FJsonValue>>* RawKeys = nullptr;
		if (!Params->TryGetArrayField(TEXT("keys"), RawKeys))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys must be an array"));
		}
		KeyArray = *RawKeys;
		if (KeyArray.Num() > _BlackboardHandler::MaxCreateKeys)
		{
			return FUnrealMCPResult::Error(
				TEXT("TooManyItems"),
				FString::Printf(TEXT("keys accepts at most %d entries"), _BlackboardHandler::MaxCreateKeys));
		}
	}

	TArray<_BlackboardHandler::FUnrealMCPBlackboardKeySpec> Specs;
	Specs.Reserve(KeyArray.Num());
	for (int32 KeyIndex = 0; KeyIndex < KeyArray.Num(); ++KeyIndex)
	{
		const TSharedPtr<FJsonObject> KeyJson =
			KeyArray[KeyIndex].IsValid() ? KeyArray[KeyIndex]->AsObject() : nullptr;
		const FUnrealMCPResult FieldResult = _BlackboardHandler::ValidateKeyFields(
			KeyJson, TEXT("key"), _BlackboardHandler::CreateKeyFields(), KeyIndex);
		if (!FieldResult.bOk)
		{
			return FieldResult;
		}
		_BlackboardHandler::FUnrealMCPBlackboardKeySpec Spec;
		FString SpecError;
		if (!_BlackboardHandler::ReadKeySpec(KeyJson, Spec, SpecError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), SpecError);
		}
		if (Spec.KeyType.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("key '%s' is missing key_type"), *Spec.Name));
		}
		Specs.Add(Spec);
	}

	UBlackboardData* Parent = nullptr;
	const FString ParentPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent")).TrimStartAndEnd();
	if (!ParentPath.IsEmpty())
	{
		FString ParentError;
		Parent = FUnrealMCPUtils::LoadAssetOfClass<UBlackboardData>(ParentPath, ParentError);
		if (!Parent)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), ParentError);
		}
	}

	FString Code;
	FString Error;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		const FString MappedCode = Code == TEXT("AlreadyExists") ? TEXT("AssetExists") : Code;
		return FUnrealMCPResult::Error(MappedCode, Error);
	}

	UBlackboardData* Data = NewObject<UBlackboardData>(
		Package, UBlackboardData::StaticClass(), *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Data)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Blackboard Data asset"));
	}

	if (Parent)
	{
		Data->Parent = Parent;
		Data->UpdateParentKeys();
	}

	if (!FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_self"), true))
	{
		const FBlackboard::FKey SelfKeyID = Data->GetKeyID(FName(TEXT("SelfActor")));
		if (SelfKeyID != FBlackboard::InvalidKey && SelfKeyID >= Data->GetFirstKeyID())
		{
			Data->Keys.RemoveAt(SelfKeyID - Data->GetFirstKeyID());
			Data->UpdateIfHasSynchronizedKeys();
		}
	}

	TArray<TSharedPtr<FJsonValue>> AddedKeys;
	for (const _BlackboardHandler::FUnrealMCPBlackboardKeySpec& Spec : Specs)
	{
		int32 NewKeyID = 0;
		const FUnrealMCPResult AddResult = _BlackboardHandler::AddKeyToData(Data, Spec, NewKeyID);
		if (!AddResult.bOk)
		{
			FUnrealMCPUtils::DiscardNewAsset(Data);
			return AddResult;
		}
		AddedKeys.Add(MakeShared<FJsonValueObject>(_BlackboardHandler::KeyJson(Data, NewKeyID)));
	}

	_BlackboardHandler::NotifyKeysChanged(Data, false);
	FUnrealMCPUtils::RegisterCreatedAsset(Data);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetStringField(TEXT("parent"), Parent ? Parent->GetPathName() : FString());
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("inherited_key_count"), Data->GetNumKeys() - Data->Keys.Num());
	Payload->SetBoolField(TEXT("valid"), Data->IsValid());
	Payload->SetBoolField(TEXT("synchronized"), Data->HasSynchronizedKeys());
	Payload->SetBoolField(TEXT("created"), true);
	Payload->SetNumberField(TEXT("keys_added"), AddedKeys.Num());
	Payload->SetArrayField(TEXT("keys"), AddedKeys);

	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload, true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Data);
	}
	return Saved;
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> ParentJson = MakeShared<FJsonObject>();
	if (Data->Parent)
	{
		ParentJson->SetStringField(TEXT("name"), Data->Parent->GetName());
		ParentJson->SetStringField(TEXT("path"), Data->Parent->GetPathName());
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetObjectField(TEXT("parent"), ParentJson);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("inherited_key_count"), Data->GetNumKeys() - Data->Keys.Num());
	Payload->SetNumberField(TEXT("first_key_id"), static_cast<int32>(Data->GetFirstKeyID()));
	Payload->SetBoolField(TEXT("valid"), Data->IsValid());
	Payload->SetBoolField(TEXT("synchronized"), Data->HasSynchronizedKeys());
	TArray<TSharedPtr<FJsonValue>> Issues = _BlackboardHandler::CollectIssues(Data);
	Payload->SetNumberField(TEXT("issue_count"), Issues.Num());
	Payload->SetArrayField(TEXT("issues"), Issues);
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("referenced_by"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleListKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bIncludeInherited = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_inherited"), true);
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name_contains")).TrimStartAndEnd();
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 Limit = 100;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 100, 0, _BlackboardHandler::MaxListKeys, Limit, ParamReadError0))
	{
		return ParamReadError0;
	}

	FUnrealMCPJsonFieldSet Fields;
	bool bHasFields = false;
	if (Params->HasField(TEXT("fields")))
	{
		FString FieldsError;
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), _BlackboardHandler::KeyFieldNames(), Fields, FieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
		}
		bHasFields = true;
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	const int32 FirstID = static_cast<int32>(Data->GetFirstKeyID());
	const int32 TotalIDs = Data->GetNumKeys();
	for (int32 KeyID = bIncludeInherited ? 0 : FirstID; KeyID < TotalIDs; ++KeyID)
	{
		TSharedPtr<FJsonObject> Row = _BlackboardHandler::KeyJson(Data, static_cast<FBlackboard::FKey>(KeyID));
		const FString RowName = Row->GetStringField(TEXT("name"));
		if (!NameFilter.IsEmpty() && !RowName.Contains(NameFilter))
		{
			continue;
		}
		Rows.Add(MakeShared<FJsonValueObject>(bHasFields ? FUnrealMCPUtils::ProjectObject(Row, Fields) : Row));
	}

	int32 Total = Rows.Num();
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Rows, Offset, Limit, &Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Data->GetPathName());
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Page.Num() < Total);
	Payload->SetNumberField(TEXT("first_key_id"), FirstID);
	Payload->SetArrayField(TEXT("keys"), Page);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleListKeyTypes(const TSharedPtr<FJsonObject>& Params) const
{
	int32 MaxClasses = 500;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_classes"), 500, 1, 5000, MaxClasses, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxSeconds = 2.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 2.0, 0.0, 30.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;
	int32 Scanned = 0;
	bool bStopped = false;
	FString StoppedReason;
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (Rows.Num() >= MaxClasses)
		{
			bStopped = true;
			StoppedReason = TEXT("max_classes");
			break;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			bStopped = true;
			StoppedReason = TEXT("time");
			break;
		}
		if (FUnrealMCPUtils::ConsumeCancelRequest())
		{
			bStopped = true;
			StoppedReason = TEXT("cancelled");
			break;
		}
		++Scanned;
		UClass* KeyClass = *It;
		if (!KeyClass
			|| !KeyClass->IsChildOf(UBlackboardKeyType::StaticClass())
			|| KeyClass->HasAnyClassFlags(CLASS_Abstract)
			|| !KeyClass->HasAnyClassFlags(CLASS_EditInlineNew))
		{
			continue;
		}

		UObject* DefaultObject = KeyClass->GetDefaultObject();
		const UBlackboardKeyType* DefaultKey = Cast<UBlackboardKeyType>(DefaultObject);
		TSharedPtr<FJsonObject> TypeInfo = FUnrealMCPUtils::DescribeBlackboardKeyType(DefaultKey);

		TArray<TSharedPtr<FJsonValue>> ParamNames;
		if (KeyClass->FindPropertyByName(TEXT("BaseClass")))
		{
			ParamNames.Add(MakeShared<FJsonValueString>(TEXT("base_class")));
		}
		if (KeyClass->FindPropertyByName(TEXT("EnumName")))
		{
			ParamNames.Add(MakeShared<FJsonValueString>(TEXT("enum_name")));
		}
		if (KeyClass->FindPropertyByName(TEXT("EnumType")))
		{
			ParamNames.Add(MakeShared<FJsonValueString>(TEXT("enum_asset")));
		}

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("type"), TypeInfo->GetStringField(TEXT("type")));
		Row->SetStringField(TEXT("class"), TypeInfo->GetStringField(TEXT("class")));
		Row->SetStringField(TEXT("display_name"), TypeInfo->GetStringField(TEXT("display_name")));
		Row->SetBoolField(TEXT("deprecated"), KeyClass->HasAnyClassFlags(CLASS_Deprecated));
		Row->SetArrayField(TEXT("params"), ParamNames);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	Rows.Sort([](const TSharedPtr<FJsonValue>& Left, const TSharedPtr<FJsonValue>& Right)
	{
		const FString LeftType = Left->AsObject()->GetStringField(TEXT("type"));
		const FString RightType = Right->AsObject()->GetStringField(TEXT("type"));
		return LeftType.Compare(RightType) < 0;
	});

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetNumberField(TEXT("total"), Rows.Num());
	Payload->SetNumberField(TEXT("scanned_classes"), Scanned);
	Payload->SetBoolField(TEXT("scan_truncated"), bStopped);
	Payload->SetBoolField(TEXT("total_exact"), !bStopped);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetArrayField(TEXT("key_types"), Rows);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleAddKey(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	_BlackboardHandler::FUnrealMCPBlackboardKeySpec Spec;
	if (!_BlackboardHandler::ReadKeySpec(Params, Spec, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Spec.KeyType.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key_type is required"));
	}

	int32 NewKeyID = 0;
	const FUnrealMCPResult AddResult = _BlackboardHandler::AddKeyToData(Data, Spec, NewKeyID);
	if (!AddResult.bOk)
	{
		return AddResult;
	}
	_BlackboardHandler::NotifyKeysChanged(Data, false);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetObjectField(TEXT("key"), _BlackboardHandler::KeyJson(Data, static_cast<FBlackboard::FKey>(NewKeyID)));
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleSetKey(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	const FBlackboard::FKey KeyID = Data->GetKeyID(FName(*Name));
	if (KeyID == FBlackboard::InvalidKey)
	{
		return FUnrealMCPResult::Error(
			TEXT("KeyNotFound"),
			FString::Printf(TEXT("Key '%s' not found"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"), Name, FUnrealMCPUtils::SuggestNameMatches(_BlackboardHandler::KeyNames(Data), Name)));
	}
	if (KeyID < Data->GetFirstKeyID())
	{
		return FUnrealMCPResult::Error(
			TEXT("InheritedKey"),
			FString::Printf(TEXT("Key '%s' is inherited from the parent blackboard and cannot be edited"), *Name));
	}

	const int32 KeyIndex = static_cast<int32>(KeyID) - static_cast<int32>(Data->GetFirstKeyID());
	FBlackboardEntry& Entry = Data->Keys[KeyIndex];
	const bool bRename = Params->HasField(TEXT("new_name"));
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name")).TrimStartAndEnd();
	const bool bRenamed = bRename && !NewName.IsEmpty() && NewName != Name;
	if (bRenamed && Data->GetKeyID(FName(*NewName)) != FBlackboard::InvalidKey)
	{
		return FUnrealMCPResult::Error(
			TEXT("KeyExists"),
			FString::Printf(TEXT("Key '%s' already exists"), *NewName));
	}

	const FString NewKeyTypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("key_type")).TrimStartAndEnd();
	_BlackboardHandler::FUnrealMCPBlackboardKeySpec Spec;
	Spec.Name = bRenamed ? NewName : Name;
	Spec.KeyType = !NewKeyTypeName.IsEmpty()
		? NewKeyTypeName
		: (Entry.KeyType ? Entry.KeyType->GetClass()->GetName() : FString());
	Spec.BaseClass = FUnrealMCPUtils::GetStringParam(Params, TEXT("base_class")).TrimStartAndEnd();
	Spec.EnumName = FUnrealMCPUtils::GetStringParam(Params, TEXT("enum_name")).TrimStartAndEnd();
	Spec.EnumAsset = FUnrealMCPUtils::GetStringParam(Params, TEXT("enum_asset")).TrimStartAndEnd();

	bool bTypeChanged = false;
	UClass* NewKeyClass = Entry.KeyType ? Entry.KeyType->GetClass() : nullptr;
	if (!NewKeyTypeName.IsEmpty())
	{
		FString ResolveError;
		NewKeyClass = FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(NewKeyTypeName, ResolveError);
		if (!NewKeyClass)
		{
			return _BlackboardHandler::UnknownKeyType(NewKeyTypeName, ResolveError);
		}
		bTypeChanged = !Entry.KeyType || Entry.KeyType->GetClass() != NewKeyClass;
	}

	const bool bTypeParamsProvided =
		!Spec.BaseClass.IsEmpty() || !Spec.EnumName.IsEmpty() || !Spec.EnumAsset.IsEmpty();
	if (bTypeParamsProvided)
	{
		FString ParamsError;
		if (!_BlackboardHandler::ValidateKeyTypeParams(NewKeyClass, Spec, ParamsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamsError);
		}
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Data, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Data->Modify();

	if (!NewKeyTypeName.IsEmpty())
	{
		UBlackboardKeyType* KeyType = nullptr;
		const FUnrealMCPResult Created = _BlackboardHandler::CreateKeyType(Data, Spec, KeyType);
		if (!Created.bOk)
		{
			return Created;
		}
		Entry.KeyType = KeyType;
	}
	else if (bTypeParamsProvided)
	{
		FString ParamsError;
		if (!_BlackboardHandler::ApplyKeyTypeParams(Entry.KeyType, Spec, ParamsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamsError);
		}
	}

	if (bRenamed)
	{
		Entry.EntryName = FName(*NewName);
	}

#if WITH_EDITORONLY_DATA
	if (Params->HasField(TEXT("description")))
	{
		Entry.EntryDescription = FUnrealMCPUtils::GetStringParam(Params, TEXT("description"));
	}
	if (Params->HasField(TEXT("category")))
	{
		const FString Category = FUnrealMCPUtils::GetStringParam(Params, TEXT("category"));
		Entry.EntryCategory = Category.IsEmpty() ? NAME_None : FName(*Category);
	}
#endif
	if (Params->HasField(TEXT("instance_synced")))
	{
		Entry.bInstanceSynced = FUnrealMCPUtils::GetBoolParam(Params, TEXT("instance_synced"), false) ? 1 : 0;
	}

	_BlackboardHandler::NotifyKeysChanged(Data, false);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetObjectField(TEXT("key"), _BlackboardHandler::KeyJson(Data, KeyID));
	Payload->SetBoolField(TEXT("renamed"), bRenamed);
	Payload->SetBoolField(TEXT("type_changed"), bTypeChanged);
	Payload->SetBoolField(TEXT("type_params_changed"), bTypeParamsProvided);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleRemoveKey(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	const FBlackboard::FKey KeyID = Data->GetKeyID(FName(*Name));
	if (KeyID == FBlackboard::InvalidKey)
	{
		return FUnrealMCPResult::Error(
			TEXT("KeyNotFound"),
			FString::Printf(TEXT("Key '%s' not found"), *Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("key"), Name, FUnrealMCPUtils::SuggestNameMatches(_BlackboardHandler::KeyNames(Data), Name)));
	}
	if (KeyID < Data->GetFirstKeyID())
	{
		return FUnrealMCPResult::Error(
			TEXT("InheritedKey"),
			FString::Printf(TEXT("Key '%s' is inherited from the parent blackboard and cannot be removed"), *Name));
	}

	const _BlackboardHandler::FBlackboardReferencingTrees ReferencedBy = _BlackboardHandler::CollectReferencingTrees(Params, Data);
	Data->Modify();
	Data->Keys.RemoveAt(static_cast<int32>(KeyID) - static_cast<int32>(Data->GetFirstKeyID()));
	_BlackboardHandler::NotifyKeysChanged(Data, false);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetBoolField(TEXT("removed"), true);
	Payload->SetStringField(TEXT("key_name"), Name);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	_BlackboardHandler::WriteReferencingTrees(Payload, TEXT("referenced_by"), ReferencedBy);
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleSetParent(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString PreviousParentPath = Data->Parent ? Data->Parent->GetPathName() : FString();
	const FString ParentPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent")).TrimStartAndEnd();
	UBlackboardData* NewParent = nullptr;
	if (!ParentPath.IsEmpty())
	{
		NewParent = FUnrealMCPUtils::LoadAssetOfClass<UBlackboardData>(ParentPath, Error);
		if (!NewParent)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
		if (NewParent == Data)
		{
			return FUnrealMCPResult::Error(TEXT("ParentCycle"), TEXT("A blackboard cannot be its own parent"));
		}
		if (NewParent->IsChildOf(*Data))
		{
			return FUnrealMCPResult::Error(
				TEXT("ParentCycle"),
				FString::Printf(TEXT("Setting '%s' as parent would create a cycle"), *NewParent->GetPathName()));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Duplicates;
	if (NewParent)
	{
		for (const FBlackboardEntry& Entry : Data->Keys)
		{
			if (NewParent->GetKeyID(Entry.EntryName) != FBlackboard::InvalidKey)
			{
				Duplicates.Add(MakeShared<FJsonValueString>(Entry.EntryName.ToString()));
			}
		}
	}

	const bool bHadSelfKey = Data->GetKeyID(FName(TEXT("SelfActor"))) != FBlackboard::InvalidKey;
	Data->Modify();
	Data->Parent = NewParent;
	_BlackboardHandler::NotifyKeysChanged(Data, true);
	if (!bHadSelfKey)
	{
		const FBlackboard::FKey SelfKeyID = Data->GetKeyID(FName(TEXT("SelfActor")));
		if (SelfKeyID != FBlackboard::InvalidKey && SelfKeyID >= Data->GetFirstKeyID())
		{
			Data->Keys.RemoveAt(SelfKeyID - Data->GetFirstKeyID());
			Data->UpdateIfHasSynchronizedKeys();
			Data->PropagateKeyChangesToDerivedBlackboardAssets();
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_BlackboardHandler::AddIdentityFields(Payload, Data);
	Payload->SetStringField(TEXT("parent"), NewParent ? NewParent->GetPathName() : FString());
	Payload->SetStringField(TEXT("previous_parent"), PreviousParentPath);
	Payload->SetBoolField(TEXT("valid"), Data->IsValid());
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetNumberField(TEXT("own_key_count"), Data->Keys.Num());
	Payload->SetNumberField(TEXT("inherited_key_count"), Data->GetNumKeys() - Data->Keys.Num());
	Payload->SetArrayField(TEXT("duplicate_keys"), Duplicates);
	_BlackboardHandler::WriteReferencingTrees(
		Payload, TEXT("affected_trees"), _BlackboardHandler::CollectReferencingTrees(Params, Data));
	return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlackboardHandler::HandleAddKeysMany(const TSharedPtr<FJsonObject>& Params) const
{
	const FUnrealMCPResult Busy = _BlackboardHandler::RejectIfPlaying();
	if (!Busy.bOk)
	{
		return Busy;
	}
	FString Code;
	FString Error;
	UBlackboardData* Data = _BlackboardHandler::Load(Params, Code, Error);
	if (!Data)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* KeyValues = nullptr;
	if (!Params->TryGetArrayField(TEXT("keys"), KeyValues) || !KeyValues || KeyValues->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("keys must be a non-empty array"));
	}
	if (KeyValues->Num() > _BlackboardHandler::MaxCreateKeys)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("keys accepts at most %d entries"), _BlackboardHandler::MaxCreateKeys));
	}
	struct FBlackboardHandlerPreparedKey
	{
		_BlackboardHandler::FUnrealMCPBlackboardKeySpec Spec;
		UBlackboardKeyType* KeyType = nullptr;
		FUnrealMCPResult Result;
	};
	TArray<FBlackboardHandlerPreparedKey> Prepared;
	Prepared.Reserve(KeyValues->Num());
	int32 PreValid = 0;
	for (int32 KeyIndex = 0; KeyIndex < KeyValues->Num(); ++KeyIndex)
	{
		FBlackboardHandlerPreparedKey Entry;
		const TSharedPtr<FJsonObject> KeyJson =
			(*KeyValues)[KeyIndex].IsValid() ? (*KeyValues)[KeyIndex]->AsObject() : nullptr;
		if (!KeyJson.IsValid())
		{
			Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("each key must be an object"));
		}
		else
		{
			Entry.Result = _BlackboardHandler::ValidateKeyFields(
				KeyJson, TEXT("key"), _BlackboardHandler::CreateKeyFields(), KeyIndex);
			if (!Entry.Result.bOk)
			{
				Prepared.Add(Entry);
				continue;
			}
			FString SpecError;
			if (!_BlackboardHandler::ReadKeySpec(KeyJson, Entry.Spec, SpecError))
			{
				Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), SpecError);
			}
			else if (Entry.Spec.KeyType.IsEmpty())
			{
				Entry.Result = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key_type is required"));
			}
			else
			{
				const FBlackboard::FKey ExistingID = Data->GetKeyID(FName(*Entry.Spec.Name));
				if (ExistingID != FBlackboard::InvalidKey)
				{
					Entry.Result = ExistingID < Data->GetFirstKeyID()
						? FUnrealMCPResult::Error(
							TEXT("InheritedKeyExists"),
							FString::Printf(TEXT("Key '%s' is already defined by the parent blackboard"), *Entry.Spec.Name))
						: FUnrealMCPResult::Error(
							TEXT("KeyExists"),
							FString::Printf(TEXT("Key '%s' already exists"), *Entry.Spec.Name));
				}
				else
				{
					Entry.Result = _BlackboardHandler::CreateKeyType(Data, Entry.Spec, Entry.KeyType);
				}
			}
		}
		if (Entry.Result.bOk)
		{
			++PreValid;
		}
		Prepared.Add(Entry);
	}

	if (PreValid > 0 && !FUnrealMCPUtils::CheckoutForEdit(Data, Error))
	{
		for (FBlackboardHandlerPreparedKey& Entry : Prepared)
		{
			if (Entry.KeyType)
			{
				Entry.KeyType->MarkPendingKill();
				Entry.KeyType = nullptr;
			}
		}
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Succeeded = 0;
	int32 Failed = 0;
	for (int32 KeyIndex = 0; KeyIndex < Prepared.Num(); ++KeyIndex)
	{
		FBlackboardHandlerPreparedKey& Entry = Prepared[KeyIndex];
		const FString KeyName = Entry.Spec.Name;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), KeyIndex);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("name"), KeyName);
		Row->SetObjectField(TEXT("input"), Input);

		FUnrealMCPResult AddResult = Entry.Result;
		int32 NewKeyID = 0;
		if (AddResult.bOk)
		{
			const FBlackboard::FKey ExistingID = Data->GetKeyID(FName(*Entry.Spec.Name));
			if (ExistingID != FBlackboard::InvalidKey)
			{
				AddResult = ExistingID < Data->GetFirstKeyID()
					? FUnrealMCPResult::Error(
						TEXT("InheritedKeyExists"),
						FString::Printf(TEXT("Key '%s' is already defined by the parent blackboard"), *Entry.Spec.Name))
					: FUnrealMCPResult::Error(
						TEXT("KeyExists"),
						FString::Printf(TEXT("Key '%s' already exists"), *Entry.Spec.Name));
			}
			else
			{
				AddResult = _BlackboardHandler::CommitKey(Data, Entry.Spec, Entry.KeyType, NewKeyID);
			}
		}

		if (!AddResult.bOk)
		{
			if (Entry.KeyType)
			{
				Entry.KeyType->MarkPendingKill();
				Entry.KeyType = nullptr;
			}
			++Failed;
			Row->SetBoolField(TEXT("ok"), false);
			TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
			ErrorJson->SetStringField(TEXT("code"), AddResult.ErrorCode);
			ErrorJson->SetStringField(TEXT("message"), AddResult.ErrorMessage);
			if (AddResult.Payload.IsValid())
			{
				ErrorJson->SetObjectField(TEXT("details"), AddResult.Payload);
			}
			Row->SetObjectField(TEXT("error"), ErrorJson);
			Results.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		++Succeeded;
		Row->SetBoolField(TEXT("ok"), true);
		Row->SetObjectField(
			TEXT("key"), _BlackboardHandler::KeyJson(Data, static_cast<FBlackboard::FKey>(NewKeyID)));
		Results.Add(MakeShared<FJsonValueObject>(Row));
	}

	if (Succeeded > 0)
	{
		_BlackboardHandler::NotifyKeysChanged(Data, false);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0);
	Payload->SetStringField(TEXT("path"), Data->GetPathName());
	Payload->SetNumberField(TEXT("total"), KeyValues->Num());
	Payload->SetNumberField(TEXT("count"), KeyValues->Num());
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetNumberField(TEXT("succeeded"), Succeeded);
	Payload->SetNumberField(TEXT("keys_added"), Succeeded);
	Payload->SetBoolField(TEXT("partial"), Succeeded > 0 && Failed > 0);
	Payload->SetNumberField(TEXT("key_count"), Data->GetNumKeys());
	Payload->SetArrayField(TEXT("items"), Results);
	if (Failed == 0)
	{
		return FUnrealMCPUtils::FinishAssetWrite(Data, Params, Payload);
	}
	const UPackage* Package = Data->GetOutermost();
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : true);
	return FUnrealMCPResult::Ok(Payload);
}

namespace _BlackboardHandler
{
	constexpr int32 MaxSetKeys = 50;
	constexpr int32 MaxRemoveKeys = 100;

	struct FBlackboardHandlerPreparedSetKey
	{
		FUnrealMCPBlackboardKeySpec Spec;
		FBlackboard::FKey KeyID = FBlackboard::InvalidKey;
		UClass* TargetClass = nullptr;
		UBlackboardKeyType* NewKeyType = nullptr;
		bool bRename = false;
		bool bTypeChange = false;
		bool bParamsProvided = false;
		bool bHasDescription = false;
		bool bHasCategory = false;
		bool bHasInstanceSynced = false;
		FString NewName;
		FUnrealMCPResult Result;
	};

	void DiscardSetKeys(TArray<FBlackboardHandlerPreparedSetKey>& Prepared)
	{
		for (FBlackboardHandlerPreparedSetKey& Entry : Prepared)
		{
			if (Entry.NewKeyType)
			{
				Entry.NewKeyType->MarkPendingKill();
				Entry.NewKeyType = nullptr;
			}
		}
	}

	TSharedPtr<FJsonValue> MakeErrorRow(
		int32 Index,
		const FString& Name,
		const FUnrealMCPResult& Failure)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetBoolField(TEXT("ok"), false);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("name"), Name);
		Row->SetObjectField(TEXT("input"), Input);
		TSharedPtr<FJsonObject> ErrorJson = MakeShared<FJsonObject>();
		ErrorJson->SetStringField(TEXT("code"), Failure.ErrorCode);
		ErrorJson->SetStringField(TEXT("message"), Failure.ErrorMessage);
		if (Failure.Payload.IsValid())
		{
			ErrorJson->SetObjectField(TEXT("details"), Failure.Payload);
		}
		Row->SetObjectField(TEXT("error"), ErrorJson);
		return MakeShared<FJsonValueObject>(Row);
	}


	TSharedPtr<FJsonObject> ExportKeyJson(
		const FBlackboardEntry& Entry,
		bool bInherited)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Entry.EntryName.ToString());
		const TSharedPtr<FJsonObject> TypeInfo = FUnrealMCPUtils::DescribeBlackboardKeyType(Entry.KeyType);
		const FString Alias = TypeInfo->GetStringField(TEXT("type"));
		bool bAliasMatches = false;
		if (FUnrealMCPUtils::BlackboardKeyTypeNames().Contains(Alias) && TypeInfo->HasField(TEXT("class")))
		{
			FString ResolveError;
			UClass* AliasClass = FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(Alias, ResolveError);
			bAliasMatches = AliasClass
				&& AliasClass->GetPathName().Equals(
					TypeInfo->GetStringField(TEXT("class")), ESearchCase::IgnoreCase);
		}
		if (bAliasMatches)
		{
			Row->SetStringField(TEXT("key_type"), Alias);
		}
		else if (TypeInfo->HasField(TEXT("class")))
		{
			Row->SetStringField(TEXT("type_class"), TypeInfo->GetStringField(TEXT("class")));
		}
		for (const TCHAR* Field : {TEXT("base_class"), TEXT("enum_name"), TEXT("enum_asset")})
		{
			if (TypeInfo->HasField(Field))
			{
				Row->SetStringField(Field, TypeInfo->GetStringField(Field));
			}
		}
		Row->SetBoolField(TEXT("instance_synced"), Entry.bInstanceSynced != 0);
		Row->SetBoolField(TEXT("inherited"), bInherited);
#if WITH_EDITORONLY_DATA
		Row->SetStringField(TEXT("description"), Entry.EntryDescription);
		Row->SetStringField(
			TEXT("category"), Entry.EntryCategory.IsNone() ? FString() : Entry.EntryCategory.ToString());
#endif
		return Row;
	}

	struct FBlackboardHandlerBuildKey
	{
		FUnrealMCPBlackboardKeySpec Spec;
		UBlackboardKeyType* KeyType = nullptr;
	};

	void DiscardBuildKeys(TArray<FBlackboardHandlerBuildKey>& Prepared)
	{
		for (FBlackboardHandlerBuildKey& Entry : Prepared)
		{
			if (Entry.KeyType)
			{
				Entry.KeyType->MarkPendingKill();
				Entry.KeyType = nullptr;
			}
		}
	}
}

#include "Handlers/Gameplay/UnrealMCPBlackboardHandlerContent.inl"
