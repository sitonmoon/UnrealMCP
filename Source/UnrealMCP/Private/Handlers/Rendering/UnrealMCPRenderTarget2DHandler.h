#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPRenderTarget2DHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("rendertarget2d"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
};
