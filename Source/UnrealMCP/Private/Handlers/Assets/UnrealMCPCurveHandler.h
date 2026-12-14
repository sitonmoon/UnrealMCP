#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UCurveBase;

class FUnrealMCPCurveHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("curve"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleEval(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
};
