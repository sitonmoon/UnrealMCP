#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UUserDefinedEnum;

class FUnrealMCPEnumHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("enum"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGet(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddValue(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveValue(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameValue(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetBitflags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;

	UUserDefinedEnum* LoadEnum(const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
};
