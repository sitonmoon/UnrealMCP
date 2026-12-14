#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPInputHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("input"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleListActions(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListAxes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSave(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveAction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameAction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddAxis(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveAxis(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAxis(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameAxis(const TSharedPtr<FJsonObject>& Params) const;
};
