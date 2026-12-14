#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UMaterial;
class UMaterialExpression;
class UMaterialFunction;
class UMaterialInstanceConstant;
class UMaterialInterface;
class UObject;

class FUnrealMCPMaterialHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("material"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateInstance(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateFunction(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetFunctionSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRecompile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetScalar(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetVector(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTexture(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetStaticSwitch(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetStaticComponentMask(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetFont(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRuntimeVirtualTexture(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetStatistics(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClearParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClearParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetParent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListExpressions(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetExpression(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddExpression(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveExpression(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetExpression(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleConnect(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleConnectProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDisconnect(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListPropertyInputs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListFunctionInputs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetFunctionInfo(const TSharedPtr<FJsonObject>& Params) const;

	UObject* LoadObjectAsset(const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
	UMaterialInterface* LoadMaterialInterface(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
	UMaterial* LoadMaterial(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
	UMaterialInstanceConstant* LoadInstance(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
	bool LoadGraphOwner(
		const TSharedPtr<FJsonObject>& Params,
		UMaterial*& OutMaterial,
		UMaterialFunction*& OutFunction,
		UObject*& OutAsset,
		FString& OutCode,
		FString& OutError) const;
};
