#pragma once

#include "CoreMinimal.h"

class UClass;
class UWidget;

namespace _WidgetCaps
{
	enum class EWidgetLevel : uint8
	{
		Identify = 0,
		DesignRead,
		DesignStyle,
		Runtime,
		Interactive,
	};

	struct FWidgetCaps
	{
		const TCHAR* ClassName = nullptr;
		const TCHAR* StyleKind = nullptr;
		const TCHAR* ControlKind = nullptr;
		EWidgetLevel Level = EWidgetLevel::Identify;
		bool bInteractive = false;
		bool bSafeToPatch = false;
	};

	const FWidgetCaps* FindByClassName(const FString& ClassName);
	const FWidgetCaps* FindForClass(const UClass* Class);
	const FWidgetCaps* FindForWidget(const UWidget* Widget);

	FString StyleKindFor(const UWidget* Widget);
	FString ControlKindFor(const UWidget* Widget);
	bool IsInteractive(const UWidget* Widget);
	bool IsUmgOrCommonUiClass(const UClass* Class);

	TArray<FString> AllStyleKinds();
	TArray<FString> AllControlKinds();
	bool IsExtendedStyleKind(const FString& Kind);

	TArray<FString> SlotKeysFor(const FString& SlotClassName);
}
