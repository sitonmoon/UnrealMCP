#include "Handlers/Core/UnrealMCPInputHandler.h"

#include "Editor.h"
#include "GameFramework/InputSettings.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "Misc/Paths.h"
#include "SourceControlHelpers.h"
#include "Utils/UnrealMCPUtils.h"

namespace _InputHandler
{
	struct SaveState
	{
		bool bSave = true;
		bool bExisted = false;
		FString Filename;
	};

	UInputSettings* GetSettings(FString& OutError)
	{
		UInputSettings* Settings = UInputSettings::GetInputSettings();
		if (!Settings)
		{
			OutError = TEXT("Input settings are not available");
		}
		return Settings;
	}

	TArray<FString> ActionNames(const UInputSettings* Settings)
	{
		TArray<FString> Names;
		TSet<FName> Seen;
		for (const FInputActionKeyMapping& Mapping : Settings->GetActionMappings())
		{
			if (!Seen.Contains(Mapping.ActionName))
			{
				Seen.Add(Mapping.ActionName);
				Names.Add(Mapping.ActionName.ToString());
			}
		}
		return Names;
	}

	TArray<FString> AxisNames(const UInputSettings* Settings)
	{
		TArray<FString> Names;
		TSet<FName> Seen;
		for (const FInputAxisKeyMapping& Mapping : Settings->GetAxisMappings())
		{
			if (!Seen.Contains(Mapping.AxisName))
			{
				Seen.Add(Mapping.AxisName);
				Names.Add(Mapping.AxisName.ToString());
			}
		}
		return Names;
	}

	TArray<FString> ActionCandidates(const UInputSettings* Settings, FName Name)
	{
		TArray<FString> Keys;
		for (const FInputActionKeyMapping& Existing : Settings->GetActionMappings())
		{
			if (Existing.ActionName == Name)
			{
				Keys.Add(Existing.Key.ToString());
			}
		}
		return Keys.Num() > 0 ? Keys : ActionNames(Settings);
	}

	TArray<FString> AxisCandidates(const UInputSettings* Settings, FName Name)
	{
		TArray<FString> Keys;
		for (const FInputAxisKeyMapping& Existing : Settings->GetAxisMappings())
		{
			if (Existing.AxisName == Name)
			{
				Keys.Add(Existing.Key.ToString());
			}
		}
		return Keys.Num() > 0 ? Keys : AxisNames(Settings);
	}

	FString ActionNotFoundMessage(const UInputSettings* Settings, FName Name)
	{
		return FString::Printf(TEXT("Action '%s' was not found"), *Name.ToString())
			+ FUnrealMCPUtils::SuggestNames(ActionNames(Settings), Name.ToString());
	}

	FString AxisNotFoundMessage(const UInputSettings* Settings, FName Name)
	{
		return FString::Printf(TEXT("Axis '%s' was not found"), *Name.ToString())
			+ FUnrealMCPUtils::SuggestNames(AxisNames(Settings), Name.ToString());
	}

	FString ActionBindingNotFoundMessage(
		const UInputSettings* Settings,
		FName Name,
		const FInputActionKeyMapping& Mapping)
	{
		TArray<FString> Keys;
		for (const FInputActionKeyMapping& Existing : Settings->GetActionMappings())
		{
			if (Existing.ActionName == Name)
			{
				Keys.Add(Existing.Key.ToString());
			}
		}
		if (Keys.Num() == 0)
		{
			return ActionNotFoundMessage(Settings, Name);
		}
		return FString::Printf(TEXT("Action '%s' does not use this binding"), *Name.ToString())
			+ FUnrealMCPUtils::SuggestNames(Keys, Mapping.Key.ToString());
	}

	FString AxisBindingNotFoundMessage(
		const UInputSettings* Settings,
		FName Name,
		const FInputAxisKeyMapping& Mapping)
	{
		TArray<FString> Keys;
		for (const FInputAxisKeyMapping& Existing : Settings->GetAxisMappings())
		{
			if (Existing.AxisName == Name)
			{
				Keys.Add(Existing.Key.ToString());
			}
		}
		if (Keys.Num() == 0)
		{
			return AxisNotFoundMessage(Settings, Name);
		}
		return FString::Printf(TEXT("Axis '%s' does not use this binding"), *Name.ToString())
			+ FUnrealMCPUtils::SuggestNames(Keys, Mapping.Key.ToString());
	}

	bool ParseName(const TSharedPtr<FJsonObject>& Params, const TCHAR* Field, FName& OutName, FString& OutError)
	{
		const FString Text = FUnrealMCPUtils::GetStringParam(Params, Field).TrimStartAndEnd();
		if (Text.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s is required"), Field);
			return false;
		}
		const FName Name(*Text);
		if (Name.IsNone())
		{
			OutError = FString::Printf(TEXT("%s is required"), Field);
			return false;
		}
		OutName = Name;
		return true;
	}

	bool ParseActionKey(const FString& KeyText, FKey& OutKey, FString& OutError)
	{
		const FString Trimmed = KeyText.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			OutError = TEXT("key is required");
			return false;
		}
		const FKey Key(*Trimmed);
		if (!Key.IsValid() || !Key.IsBindableInBlueprints() || Key.IsAnalog())
		{
			OutError = FString::Printf(TEXT("Key '%s' cannot be used for an action mapping"), *Trimmed);
			return false;
		}
		OutKey = Key;
		return true;
	}

	bool ParseAxisKey(const FString& KeyText, FKey& OutKey, FString& OutError)
	{
		const FString Trimmed = KeyText.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			OutError = TEXT("key is required");
			return false;
		}
		const FKey Key(*Trimmed);
		const bool bDigital = Key.IsValid() && Key.IsBindableInBlueprints() && !Key.IsAnalog();
		const bool bAxis = Key.IsValid() && Key.IsAxis1D();
		if (!bDigital && !bAxis)
		{
			OutError = FString::Printf(TEXT("Key '%s' cannot be used for an axis mapping"), *Trimmed);
			return false;
		}
		OutKey = Key;
		return true;
	}

	bool ReadModifiers(
		const TSharedPtr<FJsonObject>& Object,
		bool& bShift,
		bool& bCtrl,
		bool& bAlt,
		bool& bCmd,
		FString& OutError)
	{
		bShift = false;
		bCtrl = false;
		bAlt = false;
		bCmd = false;
		bool bPresent = false;
		if (!FUnrealMCPUtils::TryReadPresentBool(Object, TEXT("shift"), bPresent, bShift, OutError)
			|| !FUnrealMCPUtils::TryReadPresentBool(Object, TEXT("ctrl"), bPresent, bCtrl, OutError)
			|| !FUnrealMCPUtils::TryReadPresentBool(Object, TEXT("alt"), bPresent, bAlt, OutError)
			|| !FUnrealMCPUtils::TryReadPresentBool(Object, TEXT("cmd"), bPresent, bCmd, OutError))
		{
			return false;
		}
		return true;
	}

	bool ParseActionMapping(
		const TSharedPtr<FJsonObject>& Object,
		const FName ActionName,
		FInputActionKeyMapping& OutMapping,
		FString& OutCode,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("mapping must be an object");
			return false;
		}
		FKey Key;
		if (!ParseActionKey(FUnrealMCPUtils::GetStringParam(Object, TEXT("key")), Key, OutError))
		{
			OutCode = OutError == TEXT("key is required") ? TEXT("InvalidRequest") : TEXT("InvalidKey");
			return false;
		}
		bool bShift = false;
		bool bCtrl = false;
		bool bAlt = false;
		bool bCmd = false;
		if (!ReadModifiers(Object, bShift, bCtrl, bAlt, bCmd, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		OutMapping = FInputActionKeyMapping(ActionName, Key, bShift, bCtrl, bAlt, bCmd);
		return true;
	}

	bool ParseAxisMapping(
		const TSharedPtr<FJsonObject>& Object,
		const FName AxisName,
		FInputAxisKeyMapping& OutMapping,
		FString& OutCode,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("mapping must be an object");
			return false;
		}
		FKey Key;
		if (!ParseAxisKey(FUnrealMCPUtils::GetStringParam(Object, TEXT("key")), Key, OutError))
		{
			OutCode = OutError == TEXT("key is required") ? TEXT("InvalidRequest") : TEXT("InvalidKey");
			return false;
		}
		double Scale = 1.0;
		bool bPresent = false;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Object, TEXT("scale"), bPresent, Scale, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		OutMapping = FInputAxisKeyMapping(AxisName, Key, static_cast<float>(Scale));
		return true;
	}

	FUnrealMCPResult ReadMappingValues(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<TSharedPtr<FJsonValue>>*& OutValues)
	{
		if (!Params.IsValid() || !Params->HasField(TEXT("mappings")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mappings is required"));
		}
		if (!Params->TryGetArrayField(TEXT("mappings"), OutValues) || OutValues == nullptr)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mappings must be an array"));
		}
		constexpr int32 MaxMappings = 100;
		if (OutValues->Num() > MaxMappings)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("max_items"), MaxMappings);
			Details->SetNumberField(TEXT("got"), OutValues->Num());
			return FUnrealMCPResult::Error(
				TEXT("TooManyItems"),
				FString::Printf(TEXT("mappings has %d entries; the limit is %d"), OutValues->Num(), MaxMappings),
				Details);
		}
		return FUnrealMCPResult::Ok();
	}

	bool SameActionMappings(
		const TArray<FInputActionKeyMapping>& Left,
		const TArray<FInputActionKeyMapping>& Right)
	{
		if (Left.Num() != Right.Num())
		{
			return false;
		}
		TArray<int32> Used;
		Used.Init(0, Right.Num());
		for (const FInputActionKeyMapping& Mapping : Left)
		{
			bool bFound = false;
			for (int32 Index = 0; Index < Right.Num(); ++Index)
			{
				if (Used[Index] == 0 && Right[Index] == Mapping)
				{
					Used[Index] = 1;
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				return false;
			}
		}
		return true;
	}

	bool SameAxisMappings(
		const TArray<FInputAxisKeyMapping>& Left,
		const TArray<FInputAxisKeyMapping>& Right)
	{
		if (Left.Num() != Right.Num())
		{
			return false;
		}
		TArray<int32> Used;
		Used.Init(0, Right.Num());
		for (const FInputAxisKeyMapping& Mapping : Left)
		{
			bool bFound = false;
			for (int32 Index = 0; Index < Right.Num(); ++Index)
			{
				if (Used[Index] == 0 && Right[Index] == Mapping)
				{
					Used[Index] = 1;
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				return false;
			}
		}
		return true;
	}

	bool HasDuplicateActions(const TArray<FInputActionKeyMapping>& Mappings)
	{
		for (int32 Index = 0; Index < Mappings.Num(); ++Index)
		{
			for (int32 Other = Index + 1; Other < Mappings.Num(); ++Other)
			{
				if (Mappings[Index] == Mappings[Other])
				{
					return true;
				}
			}
		}
		return false;
	}

	bool HasDuplicateAxes(const TArray<FInputAxisKeyMapping>& Mappings)
	{
		for (int32 Index = 0; Index < Mappings.Num(); ++Index)
		{
			for (int32 Other = Index + 1; Other < Mappings.Num(); ++Other)
			{
				if (Mappings[Index] == Mappings[Other])
				{
					return true;
				}
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> ActionMappingJson(const FInputActionKeyMapping& Mapping)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("key"), Mapping.Key.ToString());
		Json->SetBoolField(TEXT("shift"), Mapping.bShift != 0);
		Json->SetBoolField(TEXT("ctrl"), Mapping.bCtrl != 0);
		Json->SetBoolField(TEXT("alt"), Mapping.bAlt != 0);
		Json->SetBoolField(TEXT("cmd"), Mapping.bCmd != 0);
		return Json;
	}

	TSharedPtr<FJsonObject> AxisMappingJson(const FInputAxisKeyMapping& Mapping)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("key"), Mapping.Key.ToString());
		Json->SetNumberField(TEXT("scale"), Mapping.Scale);
		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> ActionValues(const UInputSettings* Settings, const FName Name)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FInputActionKeyMapping& Mapping : Settings->GetActionMappings())
		{
			if (Mapping.ActionName == Name)
			{
				Values.Add(MakeShareable(new FJsonValueObject(ActionMappingJson(Mapping))));
			}
		}
		return Values;
	}

	TArray<TSharedPtr<FJsonValue>> AxisValues(const UInputSettings* Settings, const FName Name)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FInputAxisKeyMapping& Mapping : Settings->GetAxisMappings())
		{
			if (Mapping.AxisName == Name)
			{
				Values.Add(MakeShareable(new FJsonValueObject(AxisMappingJson(Mapping))));
			}
		}
		return Values;
	}

	TSharedPtr<FJsonObject> ActionPayload(const UInputSettings* Settings, const FName Name)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Name.ToString());
		Payload->SetArrayField(TEXT("mappings"), ActionValues(Settings, Name));
		return Payload;
	}

	TSharedPtr<FJsonObject> AxisPayload(const UInputSettings* Settings, const FName Name)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("name"), Name.ToString());
		Payload->SetArrayField(TEXT("mappings"), AxisValues(Settings, Name));
		return Payload;
	}

	bool PrepareSave(UInputSettings* Settings, bool bSave, SaveState& OutState, FString& OutError)
	{
		OutState.bSave = bSave;
		OutState.Filename = FPaths::ConvertRelativePathToFull(Settings->GetDefaultConfigFilename());
		OutState.bExisted = IFileManager::Get().FileExists(*OutState.Filename);
		if (!bSave)
		{
			return true;
		}

		ISourceControlModule& SourceControl = ISourceControlModule::Get();
		const bool bSourceControl = SourceControl.IsEnabled() && SourceControl.GetProvider().IsAvailable();
		if (bSourceControl)
		{
			if (OutState.bExisted && !USourceControlHelpers::CheckOutOrAddFile(OutState.Filename, true))
			{
				const FString LastError = USourceControlHelpers::LastErrorMsg().ToString();
				OutError = FString::Printf(
					TEXT("Source control checkout failed: %s"),
					LastError.IsEmpty() ? *OutState.Filename : *LastError);
				return false;
			}
			return true;
		}

		if (OutState.bExisted && IFileManager::Get().IsReadOnly(*OutState.Filename))
		{
			OutError = FString::Printf(TEXT("File is read-only and source control is unavailable: %s"), *OutState.Filename);
			return false;
		}
		return true;
	}

	bool FinishSave(UInputSettings* Settings, const SaveState& State, FString& OutError)
	{
		Settings->SaveKeyMappings();
		Settings->UpdateDefaultConfigFile();
		if (!IFileManager::Get().FileExists(*State.Filename))
		{
			OutError = TEXT("Failed to save DefaultInput.ini");
			return false;
		}
		if (!State.bExisted)
		{
			ISourceControlModule& SourceControl = ISourceControlModule::Get();
			if (SourceControl.IsEnabled() && SourceControl.GetProvider().IsAvailable()
				&& !USourceControlHelpers::CheckOutOrAddFile(State.Filename, true))
			{
				const FString LastError = USourceControlHelpers::LastErrorMsg().ToString();
				OutError = FString::Printf(
					TEXT("Source control add failed: %s"),
					LastError.IsEmpty() ? *State.Filename : *LastError);
				return false;
			}
		}
		return true;
	}

	void Publish(UInputSettings* Settings)
	{
		Settings->ForceRebuildKeymaps();
		FEditorDelegates::OnActionAxisMappingsChanged.Broadcast();
	}

	FUnrealMCPResult Apply(
		UInputSettings* Settings,
		bool bSave,
		bool bChanged,
		TFunctionRef<void()> Mutate,
		TFunctionRef<TSharedPtr<FJsonObject>()> MakePayload)
	{
		if (bChanged)
		{
			FString Error;
			SaveState State;
			if (!PrepareSave(Settings, bSave, State, Error))
			{
				return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
			}
			const TArray<FInputActionKeyMapping> ActionSnapshot = Settings->GetActionMappings();
			const TArray<FInputAxisKeyMapping> AxisSnapshot = Settings->GetAxisMappings();
			Mutate();
			if (bSave && !FinishSave(Settings, State, Error))
			{
				const TArray<FInputActionKeyMapping> CurrentActions = Settings->GetActionMappings();
				for (const FInputActionKeyMapping& Mapping : CurrentActions)
				{
					Settings->RemoveActionMapping(Mapping, false);
				}
				for (const FInputActionKeyMapping& Mapping : ActionSnapshot)
				{
					Settings->AddActionMapping(Mapping, false);
				}
				const TArray<FInputAxisKeyMapping> CurrentAxes = Settings->GetAxisMappings();
				for (const FInputAxisKeyMapping& Mapping : CurrentAxes)
				{
					Settings->RemoveAxisMapping(Mapping, false);
				}
				for (const FInputAxisKeyMapping& Mapping : AxisSnapshot)
				{
					Settings->AddAxisMapping(Mapping, false);
				}
				Publish(Settings);
				const FString Code = Error.Contains(TEXT("Source control")) ? TEXT("CheckoutFailed") : TEXT("SaveFailed");
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetBoolField(TEXT("rolled_back"), true);
				return FUnrealMCPResult::Error(Code, Error, Details);
			}
			Publish(Settings);
		}

		TSharedPtr<FJsonObject> Payload = MakePayload();
		Payload->SetBoolField(TEXT("changed"), bChanged);
		Payload->SetBoolField(TEXT("saved"), bChanged && bSave);
		return FUnrealMCPResult::Ok(Payload);
	}

	void RemoveAxisExact(UInputSettings* Settings, const FInputAxisKeyMapping& Mapping)
	{
		TArray<FInputAxisKeyMapping> Existing;
		Settings->GetAxisMappingByName(Mapping.AxisName, Existing);
		TArray<FInputAxisKeyMapping> Restore;
		for (const FInputAxisKeyMapping& ExistingMapping : Existing)
		{
			if (ExistingMapping.Key == Mapping.Key && !(ExistingMapping == Mapping))
			{
				Restore.Add(ExistingMapping);
			}
		}
		Settings->RemoveAxisMapping(Mapping, false);
		for (const FInputAxisKeyMapping& RestoreMapping : Restore)
		{
			Settings->AddAxisMapping(RestoreMapping, false);
		}
	}

	void ReplaceActions(
		UInputSettings* Settings,
		const FName Name,
		const TArray<FInputActionKeyMapping>& Mappings)
	{
		TArray<FInputActionKeyMapping> Existing;
		Settings->GetActionMappingByName(Name, Existing);
		for (const FInputActionKeyMapping& ExistingMapping : Existing)
		{
			Settings->RemoveActionMapping(ExistingMapping, false);
		}
		for (const FInputActionKeyMapping& Mapping : Mappings)
		{
			Settings->AddActionMapping(Mapping, false);
		}
	}

	void ReplaceAxes(
		UInputSettings* Settings,
		const FName Name,
		const TArray<FInputAxisKeyMapping>& Mappings)
	{
		TArray<FInputAxisKeyMapping> Existing;
		Settings->GetAxisMappingByName(Name, Existing);
		TArray<FKey> Keys;
		for (const FInputAxisKeyMapping& ExistingMapping : Existing)
		{
			Keys.AddUnique(ExistingMapping.Key);
		}
		for (const FKey& Key : Keys)
		{
			Settings->RemoveAxisMapping(FInputAxisKeyMapping(Name, Key, 1.f), false);
		}
		for (const FInputAxisKeyMapping& Mapping : Mappings)
		{
			Settings->AddAxisMapping(Mapping, false);
		}
	}

	void RenameActions(UInputSettings* Settings, const FName Name, const FName NewName)
	{
		TArray<FInputActionKeyMapping> Existing;
		Settings->GetActionMappingByName(Name, Existing);
		for (const FInputActionKeyMapping& ExistingMapping : Existing)
		{
			Settings->RemoveActionMapping(ExistingMapping, false);
		}
		for (const FInputActionKeyMapping& ExistingMapping : Existing)
		{
			FInputActionKeyMapping Renamed = ExistingMapping;
			Renamed.ActionName = NewName;
			Settings->AddActionMapping(Renamed, false);
		}
	}

	void RenameAxes(UInputSettings* Settings, const FName Name, const FName NewName)
	{
		TArray<FInputAxisKeyMapping> Existing;
		Settings->GetAxisMappingByName(Name, Existing);
		TArray<FKey> Keys;
		for (const FInputAxisKeyMapping& ExistingMapping : Existing)
		{
			Keys.AddUnique(ExistingMapping.Key);
		}
		for (const FKey& Key : Keys)
		{
			Settings->RemoveAxisMapping(FInputAxisKeyMapping(Name, Key, 1.f), false);
		}
		for (const FInputAxisKeyMapping& ExistingMapping : Existing)
		{
			Settings->AddAxisMapping(FInputAxisKeyMapping(NewName, ExistingMapping.Key, ExistingMapping.Scale), false);
		}
	}

	TSharedPtr<FJsonObject> GroupedActions(const UInputSettings* Settings)
	{
		TArray<FName> Order;
		TMap<FName, TArray<TSharedPtr<FJsonValue>>> Groups;
		for (const FInputActionKeyMapping& Mapping : Settings->GetActionMappings())
		{
			TArray<TSharedPtr<FJsonValue>>& Values = Groups.FindOrAdd(Mapping.ActionName);
			if (Values.Num() == 0)
			{
				Order.Add(Mapping.ActionName);
			}
			Values.Add(MakeShareable(new FJsonValueObject(ActionMappingJson(Mapping))));
		}

		TArray<TSharedPtr<FJsonValue>> Actions;
		for (const FName& Name : Order)
		{
			TSharedPtr<FJsonObject> Group = MakeShared<FJsonObject>();
			Group->SetStringField(TEXT("name"), Name.ToString());
			Group->SetArrayField(TEXT("mappings"), Groups.FindChecked(Name));
			Actions.Add(MakeShareable(new FJsonValueObject(Group)));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("actions"), Actions);
		Payload->SetNumberField(TEXT("count"), Actions.Num());
		return Payload;
	}

	TSharedPtr<FJsonObject> GroupedAxes(const UInputSettings* Settings)
	{
		TArray<FName> Order;
		TMap<FName, TArray<TSharedPtr<FJsonValue>>> Groups;
		for (const FInputAxisKeyMapping& Mapping : Settings->GetAxisMappings())
		{
			TArray<TSharedPtr<FJsonValue>>& Values = Groups.FindOrAdd(Mapping.AxisName);
			if (Values.Num() == 0)
			{
				Order.Add(Mapping.AxisName);
			}
			Values.Add(MakeShareable(new FJsonValueObject(AxisMappingJson(Mapping))));
		}

		TArray<TSharedPtr<FJsonValue>> Axes;
		for (const FName& Name : Order)
		{
			TSharedPtr<FJsonObject> Group = MakeShared<FJsonObject>();
			Group->SetStringField(TEXT("name"), Name.ToString());
			Group->SetArrayField(TEXT("mappings"), Groups.FindChecked(Name));
			Axes.Add(MakeShareable(new FJsonValueObject(Group)));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("axes"), Axes);
		Payload->SetNumberField(TEXT("count"), Axes.Num());
		return Payload;
	}
}

FUnrealMCPResult FUnrealMCPInputHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("list_actions")) return HandleListActions(Params);
	if (Method == TEXT("list_axes")) return HandleListAxes(Params);
	if (Method == TEXT("add_action")) return HandleAddAction(Params);
	if (Method == TEXT("remove_action")) return HandleRemoveAction(Params);
	if (Method == TEXT("set_action")) return HandleSetAction(Params);
	if (Method == TEXT("rename_action")) return HandleRenameAction(Params);
	if (Method == TEXT("add_axis")) return HandleAddAxis(Params);
	if (Method == TEXT("remove_axis")) return HandleRemoveAxis(Params);
	if (Method == TEXT("set_axis")) return HandleSetAxis(Params);
	if (Method == TEXT("rename_axis")) return HandleRenameAxis(Params);
	if (Method == TEXT("save")) return HandleSave(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleSave(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	_InputHandler::SaveState State;
	if (!_InputHandler::PrepareSave(Settings, true, State, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!_InputHandler::FinishSave(Settings, State, Error))
	{
		const FString Code = Error.Contains(TEXT("Source control")) ? TEXT("CheckoutFailed") : TEXT("SaveFailed");
		return FUnrealMCPResult::Error(Code, Error);
	}
	_InputHandler::Publish(Settings);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), State.Filename);
	Payload->SetBoolField(TEXT("saved"), true);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleListActions(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	const UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	TSharedPtr<FJsonObject> Payload = _InputHandler::GroupedActions(Settings);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("actions"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleListAxes(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	const UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	TSharedPtr<FJsonObject> Payload = _InputHandler::GroupedAxes(Settings);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("axes"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleAddAction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FInputActionKeyMapping Mapping;
	FString Code;
	if (!_InputHandler::ParseActionMapping(Params, Name, Mapping, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Settings->GetActionMappings().Contains(Mapping))
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingExists"),
			FString::Printf(TEXT("Action '%s' already uses this binding"), *Name.ToString()));
	}
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		true,
		[Settings, Mapping]()
		{
			Settings->AddActionMapping(Mapping, false);
		},
		[Settings, Name]()
		{
			return _InputHandler::ActionPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleRemoveAction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FInputActionKeyMapping Mapping;
	FString Code;
	if (!_InputHandler::ParseActionMapping(Params, Name, Mapping, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Settings->GetActionMappings().Contains(Mapping))
	{
		const FString KeyName = Mapping.Key.ToString();
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("key"),
			KeyName,
			FUnrealMCPUtils::SuggestNameMatches(
				_InputHandler::ActionCandidates(Settings, Name),
				KeyName));
		Details->SetStringField(TEXT("action"), Name.ToString());
		Details->SetArrayField(
			TEXT("actions"),
			FUnrealMCPUtils::StringArrayToJson(_InputHandler::ActionNames(Settings)));
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::ActionBindingNotFoundMessage(Settings, Name, Mapping),
			Details);
	}
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		true,
		[Settings, Mapping]()
		{
			Settings->RemoveActionMapping(Mapping, false);
		},
		[Settings, Name]()
		{
			return _InputHandler::ActionPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleSetAction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	const FUnrealMCPResult MappingResult = _InputHandler::ReadMappingValues(Params, Values);
	if (!MappingResult.bOk)
	{
		return MappingResult;
	}

	TArray<FInputActionKeyMapping> Mappings;
	Mappings.Reserve(Values->Num());
	for (int32 Index = 0; Index < Values->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Object = (*Values)[Index].IsValid() ? (*Values)[Index]->AsObject() : nullptr;
		FInputActionKeyMapping Mapping;
		FString Code;
		if (!_InputHandler::ParseActionMapping(Object, Name, Mapping, Code, Error))
		{
			if (!Object.IsValid())
			{
				Error = FString::Printf(TEXT("mappings[%d] must be an object"), Index);
			}
			return FUnrealMCPResult::Error(Code, Error);
		}
		Mappings.Add(Mapping);
	}
	if (_InputHandler::HasDuplicateActions(Mappings))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mappings contain a duplicate binding"));
	}

	TArray<FInputActionKeyMapping> Existing;
	Settings->GetActionMappingByName(Name, Existing);
	if (Mappings.Num() == 0 && Existing.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::ActionNotFoundMessage(Settings, Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("action"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_InputHandler::ActionCandidates(Settings, Name), Name.ToString())));
	}
	const bool bChanged = !_InputHandler::SameActionMappings(Existing, Mappings);
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		bChanged,
		[Settings, Name, Mappings]()
		{
			_InputHandler::ReplaceActions(Settings, Name, Mappings);
		},
		[Settings, Name]()
		{
			return _InputHandler::ActionPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleRenameAction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	FName NewName;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error)
		|| !_InputHandler::ParseName(Params, TEXT("new_name"), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TArray<FInputActionKeyMapping> Existing;
	Settings->GetActionMappingByName(Name, Existing);
	if (Existing.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::ActionNotFoundMessage(Settings, Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("action"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_InputHandler::ActionCandidates(Settings, Name), Name.ToString())));
	}
	if (Name != NewName)
	{
		TArray<FInputActionKeyMapping> Destination;
		Settings->GetActionMappingByName(NewName, Destination);
		if (Destination.Num() > 0)
		{
			return FUnrealMCPResult::Error(
				TEXT("MappingExists"),
				FString::Printf(TEXT("Action '%s' already has mappings"), *NewName.ToString()));
		}
	}

	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	const bool bChanged = Name != NewName;
	return _InputHandler::Apply(
		Settings,
		bSave,
		bChanged,
		[Settings, Name, NewName]()
		{
			_InputHandler::RenameActions(Settings, Name, NewName);
		},
		[Settings, NewName]()
		{
			return _InputHandler::ActionPayload(Settings, NewName);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleAddAxis(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FInputAxisKeyMapping Mapping;
	FString Code;
	if (!_InputHandler::ParseAxisMapping(Params, Name, Mapping, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Settings->GetAxisMappings().Contains(Mapping))
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingExists"),
			FString::Printf(TEXT("Axis '%s' already uses this binding"), *Name.ToString()));
	}
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		true,
		[Settings, Mapping]()
		{
			Settings->AddAxisMapping(Mapping, false);
		},
		[Settings, Name]()
		{
			return _InputHandler::AxisPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleRemoveAxis(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FInputAxisKeyMapping Mapping;
	FString Code;
	if (!_InputHandler::ParseAxisMapping(Params, Name, Mapping, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Settings->GetAxisMappings().Contains(Mapping))
	{
		const FString KeyName = Mapping.Key.ToString();
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("key"),
			KeyName,
			FUnrealMCPUtils::SuggestNameMatches(
				_InputHandler::AxisCandidates(Settings, Name),
				KeyName));
		Details->SetStringField(TEXT("axis"), Name.ToString());
		Details->SetArrayField(
			TEXT("axes"),
			FUnrealMCPUtils::StringArrayToJson(_InputHandler::AxisNames(Settings)));
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::AxisBindingNotFoundMessage(Settings, Name, Mapping),
			Details);
	}
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		true,
		[Settings, Mapping]()
		{
			_InputHandler::RemoveAxisExact(Settings, Mapping);
		},
		[Settings, Name]()
		{
			return _InputHandler::AxisPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleSetAxis(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	const FUnrealMCPResult MappingResult = _InputHandler::ReadMappingValues(Params, Values);
	if (!MappingResult.bOk)
	{
		return MappingResult;
	}

	TArray<FInputAxisKeyMapping> Mappings;
	Mappings.Reserve(Values->Num());
	for (int32 Index = 0; Index < Values->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Object = (*Values)[Index].IsValid() ? (*Values)[Index]->AsObject() : nullptr;
		FInputAxisKeyMapping Mapping;
		FString Code;
		if (!_InputHandler::ParseAxisMapping(Object, Name, Mapping, Code, Error))
		{
			if (!Object.IsValid())
			{
				Error = FString::Printf(TEXT("mappings[%d] must be an object"), Index);
			}
			return FUnrealMCPResult::Error(Code, Error);
		}
		Mappings.Add(Mapping);
	}
	if (_InputHandler::HasDuplicateAxes(Mappings))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mappings contain a duplicate binding"));
	}

	TArray<FInputAxisKeyMapping> Existing;
	Settings->GetAxisMappingByName(Name, Existing);
	if (Mappings.Num() == 0 && Existing.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::AxisNotFoundMessage(Settings, Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("axis"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_InputHandler::AxisCandidates(Settings, Name), Name.ToString())));
	}
	const bool bChanged = !_InputHandler::SameAxisMappings(Existing, Mappings);
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	return _InputHandler::Apply(
		Settings,
		bSave,
		bChanged,
		[Settings, Name, Mappings]()
		{
			_InputHandler::ReplaceAxes(Settings, Name, Mappings);
		},
		[Settings, Name]()
		{
			return _InputHandler::AxisPayload(Settings, Name);
		});
}

FUnrealMCPResult FUnrealMCPInputHandler::HandleRenameAxis(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UInputSettings* Settings = _InputHandler::GetSettings(Error);
	if (!Settings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName Name;
	FName NewName;
	if (!_InputHandler::ParseName(Params, TEXT("name"), Name, Error)
		|| !_InputHandler::ParseName(Params, TEXT("new_name"), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TArray<FInputAxisKeyMapping> Existing;
	Settings->GetAxisMappingByName(Name, Existing);
	if (Existing.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("MappingNotFound"),
			_InputHandler::AxisNotFoundMessage(Settings, Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("axis"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_InputHandler::AxisCandidates(Settings, Name), Name.ToString())));
	}
	if (Name != NewName)
	{
		TArray<FInputAxisKeyMapping> Destination;
		Settings->GetAxisMappingByName(NewName, Destination);
		if (Destination.Num() > 0)
		{
			return FUnrealMCPResult::Error(
				TEXT("MappingExists"),
				FString::Printf(TEXT("Axis '%s' already has mappings"), *NewName.ToString()));
		}
	}

	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	const bool bChanged = Name != NewName;
	return _InputHandler::Apply(
		Settings,
		bSave,
		bChanged,
		[Settings, Name, NewName]()
		{
			_InputHandler::RenameAxes(Settings, Name, NewName);
		},
		[Settings, NewName]()
		{
			return _InputHandler::AxisPayload(Settings, NewName);
		});
}
