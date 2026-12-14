#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPEditorHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("editor"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleQuit(const TSharedPtr<FJsonObject>& Params) const;
};
