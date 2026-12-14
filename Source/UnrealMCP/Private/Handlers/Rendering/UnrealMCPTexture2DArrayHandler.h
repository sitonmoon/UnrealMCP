#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPTexture2DArrayHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("texture2darray"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSources(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleImport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReimport(const TSharedPtr<FJsonObject>& Params) const;
};
