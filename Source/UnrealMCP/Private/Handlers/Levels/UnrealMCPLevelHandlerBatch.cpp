// Batch level actor writes split out of UnrealMCPLevelHandlerTools.cpp.

#include "Handlers/Levels/UnrealMCPLevelHandler.h"
#include "Handlers/Levels/UnrealMCPLevelHandlerShared.h"

namespace _LevelHandlerBatch
{
	const TArray<FString>& SpawnActorItemFields()
	{
		static const TArray<FString> Fields = {
			TEXT("class"),
			TEXT("class_name"),
			TEXT("level"),
			TEXT("label"),
			TEXT("location"),
			TEXT("rotation"),
			TEXT("scale"),
			TEXT("properties"),
			TEXT("components"),
		};
		return Fields;
	}

	const TArray<FString>& SetActorItemFields()
	{
		static const TArray<FString> Fields = {
			TEXT("name"),
			TEXT("level"),
			TEXT("label"),
			TEXT("folder"),
			TEXT("hidden"),
			TEXT("tags"),
		};
		return Fields;
	}

	FUnrealMCPResult ValidateItemKeys(
		const TSharedPtr<FJsonObject>& Item,
		const TArray<FString>& Allowed,
		int32 Index)
	{
		if (!Item.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("actors[%d] must be an object"), Index));
		}
		FUnrealMCPResult Error;
		if (!FUnrealMCPUtils::ValidateObjectKeys(
				Item, Allowed, FString::Printf(TEXT("actors[%d]"), Index), Index, Error))
		{
			return Error;
		}
		return FUnrealMCPResult::Ok();
	}

	bool IsWorldDirty(const UWorld* World)
	{
		if (!World)
		{
			return false;
		}
		for (const ULevel* Level : World->GetLevels())
		{
			if (Level && Level->GetOutermost() && Level->GetOutermost()->IsDirty())
			{
				return true;
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> ErrorJson(const FUnrealMCPResult& Result)
	{
		TSharedPtr<FJsonObject> Error = MakeShared<FJsonObject>();
		Error->SetStringField(TEXT("code"), Result.ErrorCode);
		Error->SetStringField(TEXT("message"), Result.ErrorMessage);
		if (Result.Payload.IsValid())
		{
			Error->SetObjectField(TEXT("details"), Result.Payload);
		}
		return Error;
	}
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSpawnActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("actors"), ItemValues) || !ItemValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must be an array"));
	}
	if (ItemValues->Num() == 0 || ItemValues->Num() > 50)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("max_items"), 50);
		Details->SetNumberField(TEXT("got"), ItemValues->Num());
		return FUnrealMCPResult::Error(
			ItemValues->Num() == 0 ? TEXT("InvalidRequest") : TEXT("TooManyItems"),
			TEXT("actors must contain 1 to 50 entries"),
			Details);
	}

	TArray<TSharedPtr<FJsonValue>> Items;
	int32 Failed = 0;
	for (int32 Index = 0; Index < ItemValues->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Item = (*ItemValues)[Index].IsValid()
			? (*ItemValues)[Index]->AsObject()
			: nullptr;
		const FUnrealMCPResult Keys = _LevelHandlerBatch::ValidateItemKeys(
			Item, _LevelHandlerBatch::SpawnActorItemFields(), Index);
		if (!Keys.bOk)
		{
			return Keys;
		}
		TSharedPtr<FJsonObject> SpawnParams = MakeShared<FJsonObject>();
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Item->Values)
		{
			if (Pair.Key == TEXT("class_name"))
			{
				if (!Item->HasField(TEXT("class")))
				{
					SpawnParams->SetField(TEXT("class"), Pair.Value);
				}
				continue;
			}
			SpawnParams->SetField(Pair.Key, Pair.Value);
		}
		const FUnrealMCPResult Spawned = HandleSpawnActor(SpawnParams);
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetBoolField(TEXT("ok"), Spawned.bOk);
		if (Spawned.bOk)
		{
			Row->SetStringField(
				TEXT("name"), Spawned.Payload.IsValid()
					? Spawned.Payload->GetStringField(TEXT("name"))
					: FString());
			Row->SetStringField(
				TEXT("level"), Spawned.Payload.IsValid()
					? Spawned.Payload->GetStringField(TEXT("level"))
					: FString());
			if (Spawned.Payload.IsValid())
			{
				Row->SetObjectField(TEXT("actor"), Spawned.Payload);
			}
		}
		else
		{
			++Failed;
			Row->SetObjectField(TEXT("error"), _LevelHandlerBatch::ErrorJson(Spawned));
			if (Spawned.Payload.IsValid())
			{
				Row->SetObjectField(TEXT("details"), Spawned.Payload);
			}
		}
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), Failed == 0);
	Payload->SetNumberField(TEXT("total"), ItemValues->Num());
	Payload->SetNumberField(TEXT("count"), Items.Num());
	Payload->SetNumberField(TEXT("succeeded"), ItemValues->Num() - Failed);
	Payload->SetNumberField(TEXT("failed"), Failed);
	Payload->SetNumberField(TEXT("failed_count"), Failed);
	Payload->SetBoolField(TEXT("partial"), Failed > 0 && Failed < ItemValues->Num());
	Payload->SetArrayField(TEXT("items"), Items);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), _LevelHandlerBatch::IsWorldDirty(World));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetActors(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("actors"), ItemValues) || !ItemValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("actors must be an array"));
	}
	if (ItemValues->Num() == 0 || ItemValues->Num() > 100)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("max_items"), 100);
		Details->SetNumberField(TEXT("got"), ItemValues->Num());
		return FUnrealMCPResult::Error(
			ItemValues->Num() == 0 ? TEXT("InvalidRequest") : TEXT("TooManyItems"),
			TEXT("actors must contain 1 to 100 entries"),
			Details);
	}

	struct FResolvedEdit
	{
		AActor* Actor = nullptr;
		bool bLabel = false;
		FString Label;
		bool bFolder = false;
		FString Folder;
		bool bHidden = false;
		bool Hidden = false;
		bool bTags = false;
		TArray<FName> Tags;
	};
	TArray<FResolvedEdit> Edits;
	Edits.Reserve(ItemValues->Num());
	for (int32 Index = 0; Index < ItemValues->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Item = (*ItemValues)[Index].IsValid()
			? (*ItemValues)[Index]->AsObject()
			: nullptr;
		const FUnrealMCPResult Keys = _LevelHandlerBatch::ValidateItemKeys(
			Item, _LevelHandlerBatch::SetActorItemFields(), Index);
		if (!Keys.bOk)
		{
			return Keys;
		}
		const FString Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name"));
		if (Name.IsEmpty())
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("name"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("every actor needs a name"), Details);
		}
		FResolvedEdit Edit;
		if (Item->HasField(TEXT("label")))
		{
			if (!Item->TryGetStringField(TEXT("label"), Edit.Label) || Edit.Label.IsEmpty())
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), TEXT("label"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("label must be a non-empty string"), Details);
			}
			Edit.bLabel = true;
		}
		if (Item->HasField(TEXT("folder")))
		{
			if (!Item->TryGetStringField(TEXT("folder"), Edit.Folder))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), TEXT("folder"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("folder must be a string"), Details);
			}
			Edit.bFolder = true;
		}
		FString BoolError;
		if (!FUnrealMCPUtils::TryReadPresentBool(
			Item, TEXT("hidden"), Edit.bHidden, Edit.Hidden, BoolError))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("hidden"));
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), BoolError, Details);
		}
		if (Item->HasField(TEXT("tags")))
		{
			const TArray<TSharedPtr<FJsonValue>>* TagValues = nullptr;
			if (!Item->TryGetArrayField(TEXT("tags"), TagValues) || !TagValues)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("parameter"), TEXT("tags"));
				return FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("tags must be an array of strings"), Details);
			}
			for (const TSharedPtr<FJsonValue>& Value : *TagValues)
			{
				FString Tag;
				if (!Value.IsValid() || !Value->TryGetString(Tag))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetNumberField(TEXT("index"), Index);
					Details->SetStringField(TEXT("parameter"), TEXT("tags"));
					return FUnrealMCPResult::Error(
						TEXT("InvalidRequest"), TEXT("tags must be an array of strings"), Details);
				}
				Edit.Tags.Add(FName(*Tag));
			}
			Edit.bTags = true;
		}
		if (!Edit.bLabel && !Edit.bFolder && !Edit.bHidden && !Edit.bTags)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("parameter"), TEXT("label/folder/hidden/tags"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("every actor needs label, folder, hidden, or tags"),
				Details);
		}
		FString Code;
		FString Error;
		Edit.Actor = FUnrealMCPUtils::FindActorByIdentity(
			World, Name, FUnrealMCPUtils::GetStringParam(Item, TEXT("level")), Code, Error);
		if (!Edit.Actor)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("name"), Name);
			return FUnrealMCPResult::Error(
				TEXT("ActorNotFound"),
				Error.IsEmpty() ? FString::Printf(TEXT("Actor '%s' was not found"), *Name) : Error,
				Details);
		}
		Edits.Add(MoveTemp(Edit));
	}

	FScopedTransaction Transaction(NSLOCTEXT("UnrealMCP", "SetActors", "Set Actors"));
	for (FResolvedEdit& Edit : Edits)
	{
		Edit.Actor->Modify();
		if (Edit.bLabel)
		{
			FActorLabelUtilities::SetActorLabelUnique(Edit.Actor, Edit.Label);
		}
		if (Edit.bFolder)
		{
			Edit.Actor->SetFolderPath(
				Edit.Folder.IsEmpty() ? NAME_None : FName(*Edit.Folder));
		}
		if (Edit.bHidden)
		{
			Edit.Actor->bHiddenEd = Edit.Hidden;
			Edit.Actor->SetIsTemporarilyHiddenInEditor(Edit.Hidden);
		}
		if (Edit.bTags)
		{
			Edit.Actor->Tags = Edit.Tags;
		}
		Edit.Actor->PostEditChange();
	}
	_LevelHandler::RedrawEditorViewports();

	TArray<TSharedPtr<FJsonValue>> Items;
	Items.Reserve(Edits.Num());
	for (int32 Index = 0; Index < Edits.Num(); ++Index)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetBoolField(TEXT("ok"), true);
		Row->SetObjectField(TEXT("actor"), _LevelHandler::ActorToJson(Edits[Index].Actor));
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), true);
	Payload->SetNumberField(TEXT("total"), Edits.Num());
	Payload->SetNumberField(TEXT("count"), Edits.Num());
	Payload->SetNumberField(TEXT("failed"), 0);
	Payload->SetNumberField(TEXT("succeeded"), Edits.Num());
	Payload->SetBoolField(TEXT("applied"), true);
	Payload->SetArrayField(TEXT("items"), Items);
	Payload->SetBoolField(TEXT("save_requested"), false);
	Payload->SetBoolField(TEXT("saved"), false);
	Payload->SetBoolField(TEXT("dirty"), _LevelHandlerBatch::IsWorldDirty(World));
	return FUnrealMCPResult::Ok(Payload);
}
