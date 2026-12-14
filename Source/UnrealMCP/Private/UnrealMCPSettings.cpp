#include "UnrealMCPSettings.h"

UUnrealMCPSettings::UUnrealMCPSettings()
	: BindAddress(TEXT("127.0.0.1"))
	, bAutoStart(true)
	, RequestTimeoutSeconds(120.f)
{
}

FName UUnrealMCPSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FName UUnrealMCPSettings::GetSectionName() const
{
	return TEXT("UnrealMCP");
}

FText UUnrealMCPSettings::GetSectionText() const
{
	return NSLOCTEXT("UnrealMCP", "SettingsSection", "UnrealMCP");
}
