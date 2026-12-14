#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UUserDefinedStruct;

class FUnrealMCPStructHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("struct"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGet(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddField(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveField(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetField(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;

	UUserDefinedStruct* LoadStruct(const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
};
