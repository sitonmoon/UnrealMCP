#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPVectorFieldHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("vectorfield"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
};
