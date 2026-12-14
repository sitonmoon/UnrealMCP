#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPVolumeTextureHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("volumetexture"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetSource(const TSharedPtr<FJsonObject>& Params) const;
};
