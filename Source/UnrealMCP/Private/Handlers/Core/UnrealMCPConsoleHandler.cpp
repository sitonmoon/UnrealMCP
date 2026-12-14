#include "Handlers/Core/UnrealMCPConsoleHandler.h"

#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "IPythonScriptPlugin.h"
#include "Misc/OutputDevice.h"
#include "PythonScriptTypes.h"
#include "Utils/UnrealMCPUtils.h"

namespace _ConsoleHandler
{
	struct PieWorldScope
	{
		UWorld* PreviousWorld = nullptr;

		explicit PieWorldScope(UWorld* PlayWorld)
		{
			if (PlayWorld && PlayWorld->IsPlayInEditor() && !GIsPlayInEditorWorld)
			{
				PreviousWorld = SetPlayInEditorWorld(PlayWorld);
			}
		}

		~PieWorldScope()
		{
			if (PreviousWorld)
			{
				RestoreEditorWorld(PreviousWorld);
			}
		}
	};

	bool IsExitCommand(const FString& Command)
	{
		const TCHAR* Cursor = *Command;
		FString Token;
		if (!FParse::Token(Cursor, Token, false))
		{
			return false;
		}
		return Token.Equals(TEXT("quit"), ESearchCase::IgnoreCase)
			|| Token.Equals(TEXT("exit"), ESearchCase::IgnoreCase);
	}

	FUnrealMCPResult ResolvePlayWorld(const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld)
	{
		OutWorld = nullptr;
		if (!GEditor)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
		}

		const bool bSpecified = Params.IsValid() && Params->HasField(TEXT("pie_instance"));
		if (!bSpecified)
		{
			OutWorld = GEditor->PlayWorld;
			if (!OutWorld)
			{
				return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play world is active"));
			}
			return FUnrealMCPResult::Ok();
		}

		const int32 Requested = FUnrealMCPUtils::GetIntParam(Params, TEXT("pie_instance"));
		bool bAnyPlayWorld = GEditor->PlayWorld != nullptr;
		if (GEngine)
		{
			const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
			for (int32 Index = 0; Index < Contexts.Num(); ++Index)
			{
				const FWorldContext& Context = Contexts[Index];
				UWorld* World = Context.World();
				if (!World || !World->IsPlayInEditor())
				{
					continue;
				}
				bAnyPlayWorld = true;
				if (Context.PIEInstance == Requested)
				{
					OutWorld = World;
					return FUnrealMCPResult::Ok();
				}
			}
		}
		if (!bAnyPlayWorld)
		{
			return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play world is active"));
		}
		return FUnrealMCPResult::Error(
			TEXT("WorldNotFound"),
			FString::Printf(TEXT("PIE world instance %d was not found"), Requested));
	}

	ULocalPlayer* FindLocalPlayer(UWorld* World)
	{
		if (!World || !GEngine)
		{
			return nullptr;
		}

		if (ULocalPlayer* DebugPlayer = GEngine->GetDebugLocalPlayer())
		{
			if (DebugPlayer->GetWorld() == World)
			{
				return DebugPlayer;
			}
		}

		if (UGameInstance* GameInstance = World->GetGameInstance())
		{
			const TArray<ULocalPlayer*>& LocalPlayers = GameInstance->GetLocalPlayers();
			for (ULocalPlayer* LocalPlayer : LocalPlayers)
			{
				if (LocalPlayer && LocalPlayer->GetWorld() == World)
				{
					return LocalPlayer;
				}
			}
		}
		return nullptr;
	}

	ULocalPlayer* SelectPlayer(UWorld* World, bool bEditorTarget, bool bMatchWorldPlayer)
	{
		if (!GEngine)
		{
			return nullptr;
		}

		if (bEditorTarget)
		{
			ULocalPlayer* DebugPlayer = GEngine->GetDebugLocalPlayer();
			UWorld* PlayerWorld = DebugPlayer ? DebugPlayer->GetWorld() : nullptr;
			if (PlayerWorld && !PlayerWorld->IsPlayInEditor() && World == PlayerWorld)
			{
				return DebugPlayer;
			}
			return nullptr;
		}

		if (bMatchWorldPlayer)
		{
			return FindLocalPlayer(World);
		}

		return GEngine->GetDebugLocalPlayer();
	}

	bool Exec(const TCHAR* Input, FOutputDevice& Output, UWorld*& World, bool bEditorTarget, bool bMatchWorldPlayer)
	{
		bool bWasHandled = false;
		ULocalPlayer* Player = SelectPlayer(World, bEditorTarget, bMatchWorldPlayer);
		if (Player)
		{
			UWorld* PlayerWorld = Player->GetWorld();
			if (!World)
			{
				World = PlayerWorld;
			}
			if (PlayerWorld)
			{
				bWasHandled = Player->Exec(PlayerWorld, Input, Output);
			}
		}

		if (!World && GEditor)
		{
			World = GEditor->GetEditorWorldContext().World();
		}

		if (World)
		{
			if (!bWasHandled)
			{
				if (AGameModeBase* GameMode = World->GetAuthGameMode())
				{
					if (GameMode->ProcessConsoleExec(Input, Output, nullptr))
					{
						bWasHandled = true;
					}
				}
				if (!bWasHandled)
				{
					if (AGameStateBase* GameState = World->GetGameState())
					{
						if (GameState->ProcessConsoleExec(Input, Output, nullptr))
						{
							bWasHandled = true;
						}
					}
				}
			}

			if (!bWasHandled && !Player)
			{
				if (GIsEditor && GEditor)
				{
					bWasHandled = GEditor->Exec(World, Input, Output);
				}
				else if (GEngine)
				{
					bWasHandled = GEngine->Exec(World, Input, Output);
				}
			}
		}

		return bWasHandled;
	}
}

FUnrealMCPResult FUnrealMCPConsoleHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("exec"))
	{
		return HandleExec(Params);
	}
	if (Method == TEXT("python_exec"))
	{
		return HandlePythonExec(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPConsoleHandler::HandleExec(const TSharedPtr<FJsonObject>& Params) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}

	FString Command = FUnrealMCPUtils::GetStringParam(Params, TEXT("command"));
	Command.TrimStartAndEndInline();
	if (Command.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("command is required"));
	}
	if (_ConsoleHandler::IsExitCommand(Command))
	{
		return FUnrealMCPResult::Error(TEXT("CommandRejected"), TEXT("quit and exit are not allowed"));
	}

	FString Target = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"), TEXT("auto"));
	Target.TrimStartAndEndInline();
	if (Target.IsEmpty())
	{
		Target = TEXT("auto");
	}

	const bool bAuto = Target.Equals(TEXT("auto"), ESearchCase::IgnoreCase);
	const bool bEditor = Target.Equals(TEXT("editor"), ESearchCase::IgnoreCase);
	const bool bPie = Target.Equals(TEXT("pie"), ESearchCase::IgnoreCase);
	if (!bAuto && !bEditor && !bPie)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target must be auto, editor, or pie"));
	}

	const bool bHasInstance = Params.IsValid() && Params->HasField(TEXT("pie_instance"));
	if (bHasInstance && !bPie)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("pie_instance is only valid when target is pie"));
	}

	UWorld* World = nullptr;
	bool bSwitchPlayWorld = false;
	if (bPie)
	{
		const FUnrealMCPResult WorldResult = _ConsoleHandler::ResolvePlayWorld(Params, World);
		if (!WorldResult.bOk)
		{
			return WorldResult;
		}
		bSwitchPlayWorld = true;
	}
	else if (bEditor)
	{
		World = GEditor->GetEditorWorldContext().World();
		if (!World)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("No editor world is active"));
		}
	}
	else if (GEditor->PlayWorld && !GIsPlayInEditorWorld)
	{
		World = GEditor->PlayWorld;
		bSwitchPlayWorld = true;
	}

	FStringOutputDevice Output;
	bool bHandled = false;
	{
		_ConsoleHandler::PieWorldScope PlayWorldScope(bSwitchPlayWorld ? World : nullptr);
		bHandled = _ConsoleHandler::Exec(*Command, Output, World, bEditor, bPie);
	}

	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("No editor world is active"));
	}
	if (!bHandled)
	{
		return FUnrealMCPResult::Error(
			TEXT("CommandNotFound"),
			FString::Printf(TEXT("Console command was not recognized: %s"), *Command));
	}

	int32 PieInstance = INDEX_NONE;
	if (World && World->IsPlayInEditor() && GEngine)
	{
		if (const FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
		{
			PieInstance = Context->PIEInstance;
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("command"), Command);
	Payload->SetStringField(TEXT("target"), World->IsPlayInEditor() ? TEXT("pie") : TEXT("editor"));
	if (PieInstance != INDEX_NONE)
	{
		Payload->SetNumberField(TEXT("pie_instance"), PieInstance);
	}
	Payload->SetBoolField(TEXT("handled"), true);
	int32 MaxOutputChars = 64000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_output_chars"), 64000, 1000, 1000000, MaxOutputChars, ParamReadError0))
	{
		return ParamReadError0;
	}
	FString OutputText = Output;
	const int32 TotalChars = OutputText.Len();
	const bool bOutputTruncated = OutputText.Len() > MaxOutputChars;
	if (bOutputTruncated)
	{
		OutputText = OutputText.Left(MaxOutputChars);
	}
	Payload->SetStringField(TEXT("output"), OutputText);
	Payload->SetNumberField(TEXT("output_chars"), OutputText.Len());
	Payload->SetNumberField(TEXT("output_total_chars"), TotalChars);
	Payload->SetBoolField(TEXT("output_truncated"), bOutputTruncated);
	Payload->SetNumberField(TEXT("max_output_chars"), MaxOutputChars);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPConsoleHandler::HandlePythonExec(const TSharedPtr<FJsonObject>& Params) const
{
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}

	FString Code = FUnrealMCPUtils::GetStringParam(Params, TEXT("code"));
	if (Code.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("code is required"));
	}

	FString Target = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"), TEXT("editor"));
	Target.TrimStartAndEndInline();
	if (Target.IsEmpty())
	{
		Target = TEXT("editor");
	}
	const bool bAuto = Target.Equals(TEXT("auto"), ESearchCase::IgnoreCase);
	const bool bEditor = Target.Equals(TEXT("editor"), ESearchCase::IgnoreCase);
	const bool bPie = Target.Equals(TEXT("pie"), ESearchCase::IgnoreCase);
	if (!bAuto && !bEditor && !bPie)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target must be auto, editor, or pie"));
	}
	const bool bHasInstance = Params.IsValid() && Params->HasField(TEXT("pie_instance"));
	if (bHasInstance && !bPie)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("pie_instance is only valid when target is pie"));
	}

	UWorld* World = nullptr;
	bool bSwitchPlayWorld = false;
	if (bPie)
	{
		const FUnrealMCPResult WorldResult = _ConsoleHandler::ResolvePlayWorld(Params, World);
		if (!WorldResult.bOk)
		{
			return WorldResult;
		}
		bSwitchPlayWorld = true;
	}
	else if (bEditor)
	{
		World = GEditor->GetEditorWorldContext().World();
		if (!World)
		{
			return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("No editor world is active"));
		}
	}
	else if (GEditor->PlayWorld && !GIsPlayInEditorWorld)
	{
		World = GEditor->PlayWorld;
		bSwitchPlayWorld = true;
	}

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (!PythonPlugin || !PythonPlugin->IsPythonAvailable())
	{
		return FUnrealMCPResult::Error(TEXT("PythonUnavailable"), TEXT("Python scripting is not available in this editor"));
	}

	FPythonCommandEx Command;
	Command.Command = Code;
	Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	Command.FileExecutionScope = EPythonFileExecutionScope::Private;

	bool bSucceeded = false;
	{
		_ConsoleHandler::PieWorldScope PlayWorldScope(bSwitchPlayWorld ? World : nullptr);
		bSucceeded = PythonPlugin->ExecPythonCommandEx(Command);
	}

	int32 MaxOutputChars = 64000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_output_chars"), 64000, 1000, 1000000, MaxOutputChars, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 Remaining = MaxOutputChars;
	int32 TotalChars = 0;
	bool bLogTruncated = false;
	TArray<TSharedPtr<FJsonValue>> LogValues;
	TArray<FString> OutputLines;
	for (const FPythonLogOutputEntry& Entry : Command.LogOutput)
	{
		TotalChars += Entry.Output.Len();
		FString Text = Entry.Output;
		if (Remaining <= 0)
		{
			bLogTruncated = true;
			continue;
		}
		if (Text.Len() > Remaining)
		{
			Text = Text.Left(Remaining);
			bLogTruncated = true;
		}
		Remaining -= Text.Len();
		TSharedPtr<FJsonObject> EntryJson = MakeShared<FJsonObject>();
		const TCHAR* TypeText = TEXT("info");
		switch (Entry.Type)
		{
		case EPythonLogOutputType::Warning:
			TypeText = TEXT("warning");
			break;
		case EPythonLogOutputType::Error:
			TypeText = TEXT("error");
			break;
		default:
			break;
		}
		EntryJson->SetStringField(TEXT("type"), TypeText);
		EntryJson->SetStringField(TEXT("output"), Text);
		LogValues.Add(MakeShareable(new FJsonValueObject(EntryJson)));
		OutputLines.Add(Text);
	}

	int32 PieInstance = INDEX_NONE;
	if (World && World->IsPlayInEditor() && GEngine)
	{
		if (const FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
		{
			PieInstance = Context->PIEInstance;
		}
	}
	FString ResultText = Command.CommandResult;
	const int32 ResultTotalChars = ResultText.Len();
	bool bResultTruncated = false;
	if (ResultText.Len() > Remaining)
	{
		ResultText = ResultText.Left(Remaining);
		bResultTruncated = true;
	}
	const FString OutputText = FString::Join(OutputLines, TEXT("\n"));

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("target"), World && World->IsPlayInEditor() ? TEXT("pie") : TEXT("editor"));
	if (PieInstance != INDEX_NONE)
	{
		Payload->SetNumberField(TEXT("pie_instance"), PieInstance);
	}
	Payload->SetBoolField(TEXT("succeeded"), bSucceeded);
	Payload->SetStringField(TEXT("result"), ResultText);
	Payload->SetArrayField(TEXT("log"), LogValues);
	Payload->SetStringField(TEXT("output"), OutputText);
	Payload->SetNumberField(TEXT("output_chars"), OutputText.Len());
	Payload->SetNumberField(TEXT("output_total_chars"), TotalChars);
	Payload->SetBoolField(TEXT("output_truncated"), bLogTruncated);
	Payload->SetNumberField(TEXT("log_entries"), LogValues.Num());
	Payload->SetBoolField(TEXT("log_truncated"), bLogTruncated);
	Payload->SetBoolField(TEXT("result_truncated"), bResultTruncated);
	Payload->SetNumberField(TEXT("result_total_chars"), ResultTotalChars);
	Payload->SetNumberField(TEXT("max_output_chars"), MaxOutputChars);
	return FUnrealMCPResult::Ok(Payload);
}
