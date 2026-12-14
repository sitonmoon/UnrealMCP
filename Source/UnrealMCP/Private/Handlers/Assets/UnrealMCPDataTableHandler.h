#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPDataTableHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("datatable"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetSchema(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetRowCount(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFindRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleUpdateRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleUpdateRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveRow(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveRows(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleImport(const TSharedPtr<FJsonObject>& Params) const;
};
