#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UNiagaraEmitter;
class UNiagaraSystem;
class UObject;

class FUnrealMCPNiagaraHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("niagara"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreateSystem(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateEmitter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListEmitters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddEmitter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEmitter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEmitter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCompile(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListParameters(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveParameter(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListDataInterfaces(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetDataInterfaceAsset(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRepointAsset(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListModules(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListModuleInputs(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddModule(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveModule(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetModule(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetModuleInput(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListRenderers(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddRenderer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveRenderer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRenderer(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListRendererBindings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRendererBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetMaterialBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveMaterialBinding(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleLinkModuleInput(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetDynamicInput(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetModuleCurve(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetModuleData(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListEvents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEvent(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSimulationStages(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddSimulationStage(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSimulationStage(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveSimulationStage(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleScriptGetInfo(const TSharedPtr<FJsonObject>& Params) const;

	UObject* LoadObjectAsset(const TSharedPtr<FJsonObject>& Params, FString& OutError) const;
	UNiagaraSystem* LoadSystem(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const;
};
