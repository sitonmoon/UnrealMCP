#include "Server/UnrealMCPDispatcher.h"

#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/ThreadSafeCounter.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Templates/Function.h"
#include "Utils/UnrealMCPUtils.h"

namespace _Dispatcher
{
	TAutoConsoleVariable<int32> CVarSpillBytes(
		TEXT("UnrealMCP.SpillBytes"),
		8 * 1024 * 1024,
		TEXT("Responses larger than this many UTF-8 bytes are written to Saved/UnrealMCP_Results. 0 disables spilling."),
		ECVF_Default);

	const double GResponseCacheSeconds = 120.0;
	const int32 GMaxCachedResponses = 256;
	const double GMaxInFlightSeconds = 1800.0;
	// Large payloads are read results; replaying a read is harmless, so do not keep them.
	const int32 GMaxCachedResponseChars = 1024 * 1024;
	const int64 GMaxCacheChars = 8 * 1024 * 1024;

	// Keep the cached envelope intact but expose that this was a replay. Inserting the flag
	// after the opening brace avoids parsing and re-serializing a potentially large payload.
	FString MarkDeduplicated(const FString& Response)
	{
		if (!Response.StartsWith(TEXT("{")))
		{
			return Response;
		}
		return FString(TEXT("{\"deduplicated\":true,")) + Response.RightChop(1);
	}

	void LogToolBegin(const FString& Id, const FString& Method)
	{
		UE_LOG(LogUnrealMCP, Log, TEXT("Begin id=%s method=%s"), *Id, *Method);
	}

	void LogToolEnd(const FString& Id, const FString& Method, double StartSeconds, const FUnrealMCPResult& Result)
	{
		const double ElapsedMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
		if (Result.bOk)
		{
			UE_LOG(LogUnrealMCP, Log, TEXT("End id=%s method=%s ok=1 elapsed_ms=%.0f"), *Id, *Method, ElapsedMs);
			return;
		}

		UE_LOG(
			LogUnrealMCP,
			Warning,
			TEXT("End id=%s method=%s ok=0 elapsed_ms=%.0f code=%s msg=%s"),
			*Id,
			*Method,
			ElapsedMs,
			*Result.ErrorCode,
			*Result.ErrorMessage);
	}
}

void FUnrealMCPDispatcher::RegisterHandler(TSharedRef<IUnrealMCPHandler> Handler)
{
	Handlers.Add(Handler->GetNamespace(), Handler);
}

FString FUnrealMCPDispatcher::ResultToResponse(const FString& Id, const FUnrealMCPResult& Result) const
{
	if (!Result.bOk)
	{
		return FUnrealMCPUtils::MakeErrorJson(Id, Result.ErrorCode, Result.ErrorMessage, Result.Payload);
	}

	const FString Response = FUnrealMCPUtils::MakeOkJson(Id, Result.Payload);
	const int32 SpillBytes = _Dispatcher::CVarSpillBytes.GetValueOnGameThread();
	if (SpillBytes <= 0 || Response.Len() <= SpillBytes / 3)
	{
		return Response;
	}

	const int32 ResponseBytes = FTCHARToUTF8(*Response).Length();
	if (ResponseBytes <= SpillBytes)
	{
		return Response;
	}

	const FString PayloadJson = FUnrealMCPUtils::JsonToString(Result.Payload);
	FString SafeName;
	SafeName.Reserve(64);
	for (const TCHAR Ch : Id)
	{
		if (SafeName.Len() >= 64)
		{
			break;
		}
		SafeName.AppendChar((FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-')) ? Ch : TEXT('_'));
	}
	if (SafeName.IsEmpty())
	{
		SafeName = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	const FString Directory = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), TEXT("UnrealMCP_Results"));
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString FullPath = FPaths::Combine(Directory, SafeName + TEXT(".json"));
	if (!FFileHelper::SaveStringToFile(PayloadJson, *FullPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("bytes"), ResponseBytes);
		Details->SetStringField(TEXT("path"), FullPath);
		return FUnrealMCPUtils::MakeErrorJson(
			Id,
			TEXT("ResponseTooLarge"),
			TEXT("Response exceeds the inline limit and could not be written to disk"),
			Details);
	}

	UE_LOG(LogUnrealMCP, Log, TEXT("Spilled response id=%s bytes=%d path=%s"), *Id, ResponseBytes, *FullPath);
	TSharedPtr<FJsonObject> Spill = MakeShared<FJsonObject>();
	Spill->SetBoolField(TEXT("spilled"), true);
	Spill->SetStringField(TEXT("path"), FullPath);
	Spill->SetNumberField(TEXT("bytes"), ResponseBytes);
	Spill->SetStringField(TEXT("preview"), PayloadJson.Left(4000));
	return FUnrealMCPUtils::MakeOkJson(Id, Spill);
}

bool FUnrealMCPDispatcher::FindCachedResponse(
	const FString& Id, FString& OutResponse, double* OutCompletedAt) const
{
	if (Id.IsEmpty())
	{
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	FScopeLock Lock(&ResponseCacheCS);
	const FCachedResponse* Found = ResponseCache.Find(Id);
	if (!Found)
	{
		return false;
	}
	if (Now - Found->CompletedAt > _Dispatcher::GResponseCacheSeconds)
	{
		ResponseCacheChars -= Found->Chars;
		ResponseCache.Remove(Id);
		return false;
	}
	OutResponse = Found->Response;
	if (OutCompletedAt)
	{
		*OutCompletedAt = Found->CompletedAt;
	}
	return true;
}

void FUnrealMCPDispatcher::CacheResponse(const FString& Id, const FString& Response) const
{
	if (Id.IsEmpty() || Response.IsEmpty())
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const int32 Chars = Response.Len();
	FScopeLock Lock(&ResponseCacheCS);
	InFlightRequests.Remove(Id);

	for (auto It = ResponseCache.CreateIterator(); It; ++It)
	{
		if (Now - It.Value().CompletedAt > _Dispatcher::GResponseCacheSeconds)
		{
			ResponseCacheChars -= It.Value().Chars;
			It.RemoveCurrent();
		}
	}
	if (Chars > _Dispatcher::GMaxCachedResponseChars)
	{
		return;
	}

	while (ResponseCache.Num() >= _Dispatcher::GMaxCachedResponses || ResponseCacheChars + Chars > _Dispatcher::GMaxCacheChars)
	{
		FString OldestKey;
		double OldestTime = Now;
		for (const TPair<FString, FCachedResponse>& Pair : ResponseCache)
		{
			if (OldestKey.IsEmpty() || Pair.Value.CompletedAt <= OldestTime)
			{
				OldestTime = Pair.Value.CompletedAt;
				OldestKey = Pair.Key;
			}
		}
		if (OldestKey.IsEmpty())
		{
			break;
		}
		ResponseCacheChars -= ResponseCache.FindChecked(OldestKey).Chars;
		ResponseCache.Remove(OldestKey);
	}

	if (const FCachedResponse* Existing = ResponseCache.Find(Id))
	{
		ResponseCacheChars -= Existing->Chars;
	}
	ResponseCache.Add(Id, FCachedResponse{Response, Now, Chars});
	ResponseCacheChars += Chars;
}

FUnrealMCPResult FUnrealMCPDispatcher::HandleEditorPing() const
{
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("project"), FApp::GetProjectName());
	Payload->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
	Payload->SetStringField(TEXT("plugin_version"), TEXT("0.1.0"));
	Payload->SetStringField(TEXT("configuration"), LexToString(FApp::GetBuildConfiguration()));
	Payload->SetBoolField(TEXT("game_thread"), IsInGameThread());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPDispatcher::HandleRequestResult(const TSharedPtr<FJsonObject>& Params) const
{
	const FString RequestId = FUnrealMCPUtils::GetStringParam(Params, TEXT("request_id"));
	if (RequestId.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("request_id is required"));
	}

	FString Cached;
	double CompletedAt = 0.0;
	if (FindCachedResponse(RequestId, Cached, &CompletedAt))
	{
		FString ParseError;
		const TSharedPtr<FJsonObject> Envelope = FUnrealMCPUtils::StringToJson(Cached, ParseError);
		if (!Envelope.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidResponse"), TEXT("The cached response could not be parsed"));
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("request_id"), RequestId);
		Payload->SetBoolField(TEXT("found"), true);
		Payload->SetBoolField(TEXT("ok"), Envelope->GetBoolField(TEXT("ok")));
		Payload->SetNumberField(
			TEXT("age_ms"), FMath::Max(0.0, (FPlatformTime::Seconds() - CompletedAt) * 1000.0));
		const TSharedPtr<FJsonObject>* Nested = nullptr;
		if (Envelope->TryGetObjectField(TEXT("result"), Nested) && Nested)
		{
			Payload->SetObjectField(TEXT("result"), *Nested);
		}
		else if (Envelope->TryGetObjectField(TEXT("error"), Nested) && Nested)
		{
			Payload->SetObjectField(TEXT("error"), *Nested);
		}
		return FUnrealMCPResult::Ok(Payload);
	}

	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetStringField(TEXT("request_id"), RequestId);
	Details->SetStringField(
		TEXT("hint"),
		TEXT("Responses are kept for 120 seconds. Use error.details.request_id from a Timeout or EditorUnavailable error."));
	return FUnrealMCPResult::Error(
		TEXT("RequestNotFound"), TEXT("No cached response for this request id"), Details);
}

FString FUnrealMCPDispatcher::Dispatch(const FString& RequestJson) const
{
	FString ParseError;
	TSharedPtr<FJsonObject> Request = FUnrealMCPUtils::StringToJson(RequestJson, ParseError);
	if (!Request.IsValid())
	{
		UE_LOG(LogUnrealMCP, Warning, TEXT("InvalidJson: %s"), *ParseError);
		return FUnrealMCPUtils::MakeErrorJson(TEXT(""), TEXT("InvalidJson"), ParseError);
	}
	return DispatchParsed(Request);
}

FString FUnrealMCPDispatcher::DispatchParsed(const TSharedPtr<FJsonObject>& Request) const
{
	const FString Id = FUnrealMCPUtils::GetStringParam(Request, TEXT("id"));
	const FString Method = FUnrealMCPUtils::GetStringParam(Request, TEXT("method"));
	TSharedPtr<FJsonObject> Params = FUnrealMCPUtils::GetObjectParam(Request, TEXT("params"));
	if (!Params.IsValid())
	{
		Params = MakeShared<FJsonObject>();
	}

	if (Method.IsEmpty())
	{
		UE_LOG(LogUnrealMCP, Warning, TEXT("InvalidRequest id=%s Missing method"), *Id);
		return ResultToResponse(Id, FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Missing method")));
	}

	FString Namespace = Method;
	FString LocalMethod = Method;
	int32 DotIndex = INDEX_NONE;
	if (Method.FindChar(TEXT('.'), DotIndex))
	{
		Namespace = Method.Left(DotIndex);
		LocalMethod = Method.Mid(DotIndex + 1);
	}

	const auto ExecuteTool = [&](TFunction<FUnrealMCPResult()> ToolFn) -> FString
	{
		const double StartSeconds = FPlatformTime::Seconds();
		_Dispatcher::LogToolBegin(Id, Method);
		FUnrealMCPUtils::BeginCheckoutJournal();
		const FUnrealMCPResult Result = ToolFn();
		if (Result.bOk)
		{
			FUnrealMCPUtils::CommitCheckoutJournal();
		}
		else
		{
			FUnrealMCPUtils::RollbackCheckoutJournal();
		}
		_Dispatcher::LogToolEnd(Id, Method, StartSeconds, Result);
		return ResultToResponse(Id, Result);
	};

	if (Namespace == TEXT("editor") && LocalMethod == TEXT("ping"))
	{
		return ExecuteTool([this]() { return HandleEditorPing(); });
	}
	if (Namespace == TEXT("editor") && LocalMethod == TEXT("request_result"))
	{
		return ExecuteTool([this, &Params]() { return HandleRequestResult(Params); });
	}

	const TSharedRef<IUnrealMCPHandler>* Handler = Handlers.Find(Namespace);
	if (!Handler)
	{
		UE_LOG(
			LogUnrealMCP,
			Warning,
			TEXT("MethodNotFound id=%s method=%s Unknown namespace '%s'"),
			*Id,
			*Method,
			*Namespace);
		TArray<FString> Namespaces;
		Handlers.GetKeys(Namespaces);
		const TArray<FString> Matches = FUnrealMCPUtils::SuggestNameMatches(Namespaces, Namespace, 5);
		FString Message = FString::Printf(TEXT("Unknown namespace '%s'"), *Namespace);
		if (Matches.Num() > 0)
		{
			Message += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
		}
		return ResultToResponse(
			Id,
			FUnrealMCPResult::Error(
				TEXT("MethodNotFound"),
				Message,
				FUnrealMCPUtils::NotFoundDetails(TEXT("namespace"), Namespace, Matches)));
	}

	return ExecuteTool([Handler, &LocalMethod, &Params]() { return (*Handler)->Handle(LocalMethod, Params); });
}

FString FUnrealMCPDispatcher::DispatchOnGameThread(const FString& RequestJson, float TimeoutSeconds) const
{
	if (IsInGameThread())
	{
		return Dispatch(RequestJson);
	}

	float EffectiveTimeout = TimeoutSeconds;
	FString RequestId;
	FString RequestMethod;
	FString ParseError;
	const TSharedPtr<FJsonObject> Request = FUnrealMCPUtils::StringToJson(RequestJson, ParseError);
	if (Request.IsValid())
	{
		RequestId = FUnrealMCPUtils::GetStringParam(Request, TEXT("id"));
		RequestMethod = FUnrealMCPUtils::GetStringParam(Request, TEXT("method"));
		if (RequestMethod == TEXT("editor.cancel_request"))
		{
			// Handled on the client thread: the game thread is busy running the scan we cancel.
			const TSharedPtr<FJsonObject> CancelParams = FUnrealMCPUtils::GetObjectParam(Request, TEXT("params"));
			const FString TargetId = FUnrealMCPUtils::GetStringParam(CancelParams, TEXT("request_id"));
			if (TargetId.IsEmpty())
			{
				return ResultToResponse(
					RequestId,
					FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("request_id is required")));
			}
			const bool bRequested = FUnrealMCPUtils::RequestCancel(TargetId);
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("request_id"), TargetId);
			Payload->SetBoolField(TEXT("requested"), bRequested);
			Payload->SetBoolField(TEXT("in_flight"), bRequested);
			if (!bRequested)
			{
				Payload->SetStringField(
					TEXT("hint"),
					TEXT("The request is not running; it either finished or never started. Check editor_get_request_result."));
			}
			return ResultToResponse(RequestId, FUnrealMCPResult::Ok(Payload));
		}
		const double RequestTimeout = FUnrealMCPUtils::GetNumberParam(Request, TEXT("timeout"), 0.0);
		if (RequestTimeout > 0.0)
		{
			EffectiveTimeout = static_cast<float>(RequestTimeout);
		}
		UE_LOG(LogUnrealMCP, Log, TEXT("Recv id=%s method=%s"), *RequestId, *RequestMethod);

		FString CachedResponse;
		if (FindCachedResponse(RequestId, CachedResponse))
		{
			UE_LOG(LogUnrealMCP, Log, TEXT("Deduplicated id=%s method=%s"), *RequestId, *RequestMethod);
			return _Dispatcher::MarkDeduplicated(CachedResponse);
		}

		const double Now = FPlatformTime::Seconds();
		bool bInFlight = false;
		{
			FScopeLock Lock(&ResponseCacheCS);
			for (auto It = InFlightRequests.CreateIterator(); It; ++It)
			{
				if (Now - It.Value() > _Dispatcher::GMaxInFlightSeconds)
				{
					It.RemoveCurrent();
				}
			}
			bInFlight = InFlightRequests.Contains(RequestId);
			if (!bInFlight)
			{
				InFlightRequests.Add(RequestId, Now);
			}
		}
		if (bInFlight)
		{
			UE_LOG(LogUnrealMCP, Warning, TEXT("RequestInFlight id=%s method=%s"), *RequestId, *RequestMethod);
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("request_id"), RequestId);
			Details->SetStringField(TEXT("method"), RequestMethod);
			Details->SetStringField(
				TEXT("hint"),
				TEXT("A request with this id is still running. Poll the matching state tool before resending a write."));
			return ResultToResponse(
				RequestId,
				FUnrealMCPResult::Error(
					TEXT("RequestInFlight"),
					TEXT("A request with this id is already running"),
					Details));
		}
	}
	else
	{
		UE_LOG(LogUnrealMCP, Warning, TEXT("Recv invalid json: %s"), *ParseError);
	}

	struct FPendingDispatch
	{
		FString RequestJson;
		TSharedPtr<FJsonObject> ParsedRequest;
		FString Response;
		FEvent* CompletionEvent = nullptr;
		FThreadSafeBool bFinished;
		FThreadSafeBool bAbandoned;
		FThreadSafeCounter EventReleased;
	};

	const auto ReleaseEvent = [](const TSharedRef<FPendingDispatch>& Pending)
	{
		if (Pending->EventReleased.Increment() == 1 && Pending->CompletionEvent)
		{
			FPlatformProcess::ReturnSynchEventToPool(Pending->CompletionEvent);
			Pending->CompletionEvent = nullptr;
		}
	};

	TSharedRef<FPendingDispatch> Pending = MakeShared<FPendingDispatch>();
	Pending->RequestJson = RequestJson;
	Pending->ParsedRequest = Request;
	Pending->CompletionEvent = FPlatformProcess::GetSynchEventFromPool(true);

	AsyncTask(ENamedThreads::GameThread, [this, Pending, ReleaseEvent, RequestId]()
	{
		FUnrealMCPUtils::SetCurrentRequestId(RequestId);
		Pending->Response = Pending->ParsedRequest.IsValid()
			? DispatchParsed(Pending->ParsedRequest)
			: Dispatch(Pending->RequestJson);
		FUnrealMCPUtils::ClearCurrentRequestId();
		// Cache the real result even when the requesting client already gave up, so a retry
		// with the same id replays the response instead of running the request again.
		CacheResponse(RequestId, Pending->Response);
		Pending->bFinished = true;
		if (Pending->CompletionEvent)
		{
			Pending->CompletionEvent->Trigger();
		}
		if (Pending->bAbandoned)
		{
			ReleaseEvent(Pending);
		}
	});

	const uint32 WaitMs = FMath::Max(1000, FMath::RoundToInt(EffectiveTimeout * 1000.f));
	Pending->CompletionEvent->Wait(WaitMs);

	if (Pending->bFinished)
	{
		ReleaseEvent(Pending);
		return Pending->Response;
	}

	Pending->bAbandoned = true;
	if (Pending->bFinished)
	{
		ReleaseEvent(Pending);
		return Pending->Response;
	}

	UE_LOG(
		LogUnrealMCP,
		Warning,
		TEXT("Abandoned id=%s method=%s timeout_ms=%u (editor still running)"),
		*RequestId,
		*RequestMethod,
		WaitMs);
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetBoolField(TEXT("still_running"), true);
	Details->SetStringField(TEXT("method"), RequestMethod);
	Details->SetNumberField(TEXT("timeout_ms"), WaitMs);
	Details->SetStringField(TEXT("request_id"), RequestId);
	Details->SetStringField(
		TEXT("hint"),
		TEXT("The editor keeps executing this request on the game thread and caches the response when it finishes. ")
		TEXT("Call editor_get_request_result with request_id to collect it instead of sending the request again; ")
		TEXT("poll the matching state tool before retrying a write."));
	return ResultToResponse(
		RequestId,
		FUnrealMCPResult::Error(TEXT("Timeout"), TEXT("Editor request timed out"), Details));
}
