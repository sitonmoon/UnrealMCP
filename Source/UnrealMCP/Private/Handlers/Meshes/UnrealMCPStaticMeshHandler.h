#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class UStaticMesh;

class FUnrealMCPStaticMeshHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("staticmesh"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListLods(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetMaterial(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListSockets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSocket(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
};
