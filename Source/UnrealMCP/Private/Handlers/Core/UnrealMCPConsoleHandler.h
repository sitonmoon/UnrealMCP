#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPConsoleHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("console"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleExec(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandlePythonExec(const TSharedPtr<FJsonObject>& Params) const;
};
