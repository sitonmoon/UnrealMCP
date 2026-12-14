#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPAudioHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("audio"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
};
