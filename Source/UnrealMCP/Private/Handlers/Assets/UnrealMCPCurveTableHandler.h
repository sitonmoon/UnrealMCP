#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UCurveTable;

class FUnrealMCPCurveTableHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("curvetable"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFindRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleEval(const TSharedPtr<FJsonObject>& Params) const;
};
