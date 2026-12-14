#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UDataAsset;

class FUnrealMCPDataAssetHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("dataasset"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetSchema(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGet(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
};
