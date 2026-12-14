#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UStringTable;

class FUnrealMCPStringTableHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("stringtable"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListEntries(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFindEntries(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetEntry(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNamespace(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEntry(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEntries(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEntry(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEntries(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameEntry(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
};
