#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPDispatcher
{
public:
	void RegisterHandler(TSharedRef<IUnrealMCPHandler> Handler);
	FString Dispatch(const FString& RequestJson) const;
	FString DispatchParsed(const TSharedPtr<FJsonObject>& Request) const;
	FString DispatchOnGameThread(const FString& RequestJson, float TimeoutSeconds) const;

private:
	struct FCachedResponse
	{
		FString Response;
		double CompletedAt = 0.0;
		int32 Chars = 0;
	};

	FUnrealMCPResult HandleEditorPing() const;
	FUnrealMCPResult HandleRequestResult(const TSharedPtr<FJsonObject>& Params) const;
	FString ResultToResponse(const FString& Id, const FUnrealMCPResult& Result) const;
	bool FindCachedResponse(
		const FString& Id, FString& OutResponse, double* OutCompletedAt = nullptr) const;
	void CacheResponse(const FString& Id, const FString& Response) const;

	TMap<FString, TSharedRef<IUnrealMCPHandler>> Handlers;

	// Request ids are idempotency keys: a transport retry that reuses an id must return the
	// original response instead of running the write a second time.
	mutable FCriticalSection ResponseCacheCS;
	mutable TMap<FString, FCachedResponse> ResponseCache;
	mutable TMap<FString, double> InFlightRequests;
	mutable int64 ResponseCacheChars = 0;
};
