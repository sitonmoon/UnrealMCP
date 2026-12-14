#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPGasHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("gas"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	// Component level.
	FUnrealMCPResult HandleListComponents(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetComponent(const TSharedPtr<FJsonObject>& Params) const;

	// Abilities.
	FUnrealMCPResult HandleListAbilities(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGiveAbility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClearAbility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleClearAllAbilities(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleActivateAbility(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCancelAbility(const TSharedPtr<FJsonObject>& Params) const;

	// Effects.
	FUnrealMCPResult HandleListEffects(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleApplyEffect(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveEffects(const TSharedPtr<FJsonObject>& Params) const;

	// State.
	FUnrealMCPResult HandleGetAttributes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetAttribute(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleInitActorInfo(const TSharedPtr<FJsonObject>& Params) const;
};
