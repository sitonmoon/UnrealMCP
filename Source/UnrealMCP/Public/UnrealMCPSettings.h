#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UnrealMCPSettings.generated.h"

UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "UnrealMCP"))
class UNREALMCP_API UUnrealMCPSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUnrealMCPSettings();

	virtual FName GetCategoryName() const override;
	virtual FName GetSectionName() const override;
	virtual FText GetSectionText() const override;

	UPROPERTY(EditAnywhere, config, Category = "Server")
	FString BindAddress;

	UPROPERTY(EditAnywhere, config, Category = "Server")
	bool bAutoStart;

	UPROPERTY(EditAnywhere, config, Category = "Server", meta = (ClampMin = "1.0"))
	float RequestTimeoutSeconds;
};
