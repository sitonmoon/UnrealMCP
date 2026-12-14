#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPTextureLightProfileHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("texturelightprofile"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleImport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReimport(const TSharedPtr<FJsonObject>& Params) const;
};
