#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPBlackboardHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("blackboard"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListKeys(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListKeyTypes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddKeysMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetParent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBuild(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetKeysMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveKeysMany(const TSharedPtr<FJsonObject>& Params) const;
};
