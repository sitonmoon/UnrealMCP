#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPImportHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("import"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleFile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFbx(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAudio(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReimport(const TSharedPtr<FJsonObject>& Params) const;
};
