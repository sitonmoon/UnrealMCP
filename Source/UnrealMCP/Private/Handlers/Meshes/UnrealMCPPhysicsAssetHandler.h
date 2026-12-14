#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPPhysicsAssetHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("physicsasset"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
};
