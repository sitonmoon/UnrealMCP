#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class USkeletalMesh;

class FUnrealMCPSkeletalMeshHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("skeletalmesh"); }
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
	FUnrealMCPResult HandleCapture(const TSharedPtr<FJsonObject>& Params) const;
};
