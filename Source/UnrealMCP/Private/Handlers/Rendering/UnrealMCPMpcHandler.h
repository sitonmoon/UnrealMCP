#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UMaterialParameterCollection;

class FUnrealMCPMpcHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("mpc"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveParameter(const TSharedPtr<FJsonObject>& Params) const;
};
