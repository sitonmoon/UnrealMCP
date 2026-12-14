#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPMessageLogHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("messagelog"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleListLogs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleList(const TSharedPtr<FJsonObject>& Params) const;
};
