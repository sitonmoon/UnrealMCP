// Shared declarations; definitions live in the .cpp files.
#pragma once

#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Algo/Sort.h"
#include "Animation/WidgetAnimation.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetNavigation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "K2Node_WidgetAnimationEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Layout/Margin.h"
#include "MovieScene.h"
#include "ObjectEditorUtils.h"
#include "Slate/WidgetTransform.h"
#include "Types/SlateEnums.h"
#include "Styling/SlateColor.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"

namespace _WidgetHandler
{
bool IsUsablePaletteClass(UClass* WidgetClass);

bool ReadWidgetPage(
	const TSharedPtr<FJsonObject>& Params,
	int32 DefaultLimit,
	int32 MaxLimit,
	int32& OutOffset,
	int32& OutLimit,
	FUnrealMCPResult& OutError);

void CopySlotLayout(UPanelSlot* SourceSlot, UPanelSlot* DestSlot);

TSharedPtr<FJsonObject> DescribeWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget);

TSharedPtr<FJsonObject> BindingToJson(UWidgetBlueprint* WidgetBlueprint, const FDelegateEditorBinding& Binding);

void StoreBinding(UWidgetBlueprint* WidgetBlueprint, FDelegateEditorBinding Binding);

UEdGraph* FindBindingGraph(UWidgetBlueprint* WidgetBlueprint, const FDelegateEditorBinding& Binding);

FUnrealMCPStatus CopyWidgetBindings(
		UWidgetBlueprint* SourceBlueprint,
		UWidgetBlueprint* TargetBlueprint,
		const TMap<UWidget*, UWidget*>& Copied,
		int32& OutCount,
		int32& OutSkipped);

FUnrealMCPStatus BindToFunction(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& PropertyName, UFunction* Function, UEdGraph* FunctionGraph);

FUnrealMCPStatus BindToPropertyPath(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& PropertyName, const FString& SourcePath);

const TCHAR* TrackKindName(FProperty* Property);

void AppendAnimatableProperties(UObject* Object, bool bSlot, TArray<TSharedPtr<FJsonValue>>& OutProperties);

void ClearDuplicatedPanelChildren(UPanelWidget* CopyPanel);

UWidget* DuplicateSubtree(UWidgetTree* WidgetTree, UWidget* Source, TMap<UWidget*, UWidget*>& Copied, int32& OutCount);

bool PlaceWidgetInParent(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, UWidget* Parent, UPanelWidget* PanelParent, int32 Index, UWidget* NamedHost, FName NamedSlot);

FUnrealMCPStatus MovePanelChildren(UPanelWidget* SourcePanel, UPanelWidget* DestPanel);

FUnrealMCPStatus MoveNamedSlotContent(UWidget* Source, UWidget* Dest);

bool HasNamedSlotContent(UWidget* Widget);

void ApplyPaletteCategory(UWidgetBlueprint* WidgetBlueprint, const FString& Category);

FString ReadPaletteCategory(UWidgetBlueprint* WidgetBlueprint);

bool MatchesQuery(const FString& Query, const FString& Name, const FString& ClassPath, const FString& Category);

const TCHAR* NavigationRuleName(EUINavigationRule Rule);

bool ParseNavigationRule(const FString& Name, EUINavigationRule& OutRule);

bool ParseNavigationDirection(const FString& Name, EUINavigation& OutDirection);

const TCHAR* NavigationDirectionName(EUINavigation Direction);

TSharedPtr<FJsonObject> NavigationDirectionJson(const FWidgetNavigationData& Data);

TSharedPtr<FJsonObject> NavigationToJson(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget);

struct BindTarget
	{
		FDelegateProperty* Delegate = nullptr;
		bool bAttribute = false;
	};

BindTarget FindBindTarget(UWidget* Widget, const FString& PropertyName);
}
