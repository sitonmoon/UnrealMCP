#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPPerfHandler : public IUnrealMCPHandler
{
public:
	FUnrealMCPPerfHandler();
	virtual ~FUnrealMCPPerfHandler() override;

	virtual FString GetNamespace() const override { return TEXT("perf"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	bool Tick(float DeltaSeconds);
	void FinishCapture(const FString& Reason);
	void RemoveSamplingTicker();

	FUnrealMCPResult HandleSnapshot(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCaptureStart(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCaptureStatus(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCaptureSeries(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCapturePhases(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCaptureStop(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCsvStart(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleCsvStop(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleStatStart(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleStatStop(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleStatGroup(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleWorldStats(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleAssetMemory(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleMarker(const TSharedPtr<FJsonObject>& Params);
	FUnrealMCPResult HandleLevelMemory(const TSharedPtr<FJsonObject>& Params);

	struct FState;
	TUniquePtr<FState> State;
	FDelegateHandle TickerHandle;
};
