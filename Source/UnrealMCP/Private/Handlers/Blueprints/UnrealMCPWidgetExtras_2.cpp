#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"
#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"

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
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleRemoveAnimationEvent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	const FString ActionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("action")).ToLower();
	const FString Tag = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	UWidgetAnimation* Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
	if (!Animation || !Animation->GetMovieScene())
	{
		return FUnrealMCPResult::Error(
			TEXT("AnimationNotFound"),
			FUnrealMCPUtils::WidgetAnimationNotFoundMessage(WidgetBlueprint, AnimationName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("animation"),
				AnimationName,
				FUnrealMCPUtils::SuggestNameMatches(
					FUnrealMCPUtils::WidgetAnimationNames(WidgetBlueprint),
					AnimationName,
					5)));
	}
	EWidgetAnimationEvent Action = EWidgetAnimationEvent::Started;
	if (ActionName == TEXT("started"))
	{
		Action = EWidgetAnimationEvent::Started;
	}
	else if (ActionName == TEXT("finished"))
	{
		Action = EWidgetAnimationEvent::Finished;
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("action must be started or finished"));
	}

	const FName AnimationPropertyName = Animation->GetMovieScene()->GetFName();
	const FName UserTag = Tag.IsEmpty() ? NAME_None : FName(*Tag);
	TArray<UK2Node_WidgetAnimationEvent*> Nodes;
	FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_WidgetAnimationEvent>(WidgetBlueprint, Nodes);
	UK2Node_WidgetAnimationEvent* Match = nullptr;
	for (UK2Node_WidgetAnimationEvent* Node : Nodes)
	{
		if (Node && Node->AnimationPropertyName == AnimationPropertyName && Node->Action == Action && Node->UserTag == UserTag)
		{
			Match = Node;
			break;
		}
	}
	if (!Match)
	{
		return FUnrealMCPResult::Error(TEXT("AnimationEventNotFound"), FString::Printf(TEXT("Animation '%s' has no %s event"), *Animation->GetName(), *ActionName));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Remove Widget Animation Event")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		Payload->SetStringField(TEXT("animation"), Animation->GetName());
		Payload->SetStringField(TEXT("action"), ActionName);
		Payload->SetStringField(TEXT("tag"), UserTag.IsNone() ? FString() : UserTag.ToString());
		Payload->SetStringField(TEXT("guid"), Match->NodeGuid.ToString());
		FBlueprintEditorUtils::RemoveNode(WidgetBlueprint, Match, true);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCopy(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* SourceBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!SourceBlueprint || !SourceBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(SourceBlueprint ? TEXT("WidgetTreeMissing") : Code, SourceBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString TargetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
	UObject* TargetAsset = FUnrealMCPUtils::LoadAsset(TargetPath, Error);
	if (!TargetAsset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UWidgetBlueprint* TargetBlueprint = Cast<UWidgetBlueprint>(TargetAsset);
	if (!TargetBlueprint)
	{
		if (UClass* TargetClass = Cast<UClass>(TargetAsset))
		{
			TargetBlueprint = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(TargetClass));
		}
	}
	if (!TargetBlueprint || !TargetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(TargetBlueprint ? TEXT("WidgetTreeMissing") : TEXT("NotWidgetBlueprint"), TargetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : FString::Printf(TEXT("Asset is not a Widget Blueprint: %s"), *TargetPath));
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const FString ParentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent"));
	const FString SlotName = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const bool bHasIndex = Params.IsValid() && Params->HasField(TEXT("index"));
	int32 Index = 0;
	if (bHasIndex)
	{
		FUnrealMCPResult IndexError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("index"), 0, 0, MAX_int32, Index, IndexError))
		{
			return IndexError;
		}
	}
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(SourceBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (bHasIndex && Index < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index must be >= 0"));
	}
	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(TargetBlueprint, NewName, NAME_None);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	UWidget* Parent = nullptr;
	bool bInsertAtIndex = bHasIndex;
	int32 InsertIndex = Index;
	if (!ParentName.IsEmpty())
	{
		const FUnrealMCPWidgetLookup ParentLookup = FUnrealMCPUtils::ResolveWidgetForWrite(TargetBlueprint, ParentName);
		if (!ParentLookup.Widget)
		{
			return FUnrealMCPResult::Error(ParentLookup.Code, ParentLookup.Message);
		}
		Parent = ParentLookup.Widget;
	}
	else if (TargetBlueprint == SourceBlueprint)
	{
		if (UPanelWidget* SourceParent = Widget->GetParent())
		{
			Parent = SourceParent;
			if (!bInsertAtIndex)
			{
				bInsertAtIndex = true;
				InsertIndex = SourceParent->GetChildIndex(Widget) + 1;
			}
		}
		else
		{
			return FUnrealMCPResult::Error(TEXT("ParentRequired"), TEXT("parent is required when duplicating a root or named-slot widget"));
		}
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("ParentRequired"), TEXT("parent is required when copying to another Widget Blueprint"));
	}

	bool bCopyAnimations = false;
	TArray<FString> AnimationNames;
	FUnrealMCPResult CopyOptionsError;
	if (!FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("animations"), false, bCopyAnimations, CopyOptionsError)
		|| !FUnrealMCPUtils::ReadStringArrayParam(
			Params,
			TEXT("animation_names"),
			0,
			100,
			false,
			AnimationNames,
			CopyOptionsError))
	{
		return CopyOptionsError;
	}

	if (!FUnrealMCPUtils::CheckoutPackage(TargetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Copy Widget")));
		FUnrealMCPUtils::PrepareTransactional(TargetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(TargetBlueprint->WidgetTree);
		TMap<UWidget*, UWidget*> Copied;
		int32 Count = 0;
		UWidget* Copy = _WidgetHandler::DuplicateSubtree(TargetBlueprint->WidgetTree, Widget, Copied, Count);
		if (!Copy)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to copy '%s'"), *Widget->GetName()));
		}
		const FUnrealMCPStatus Circular = FUnrealMCPUtils::CheckWidgetCircularReference(TargetBlueprint, Copy);
		if (!Circular.bOk)
		{
			Transaction.Cancel();
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				FUnrealMCPUtils::ReleaseToTransient(Pair.Value);
			}
			return FUnrealMCPResult::Error(Circular.Code, Circular.Message);
		}
		Copy->Slot = nullptr;
		const FUnrealMCPStatus Attached = FUnrealMCPUtils::AttachWidgetToParent(TargetBlueprint, Copy, Parent, bInsertAtIndex, InsertIndex, SlotName);
		if (!Attached.bOk)
		{
			Transaction.Cancel();
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				FUnrealMCPUtils::ReleaseToTransient(Pair.Value);
			}
			return FUnrealMCPResult::Error(Attached.Code, Attached.Message);
		}
		_WidgetHandler::CopySlotLayout(Widget->Slot, Copy->Slot);
		if (!NewName.IsEmpty() && Copy->GetName() != NewName)
		{
			if (!Copy->Rename(*NewName, TargetBlueprint->WidgetTree))
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to name the copy '%s'"), *NewName));
			}
			Copy->SetDisplayLabel(NewName);
		}
		int32 BindingCount = 0;
		int32 BindingsSkipped = 0;
		const FUnrealMCPStatus Bound = _WidgetHandler::CopyWidgetBindings(SourceBlueprint, TargetBlueprint, Copied, BindingCount, BindingsSkipped);
		if (!Bound.bOk)
		{
			Transaction.Cancel();
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				FUnrealMCPUtils::ReleaseToTransient(Pair.Value);
			}
			return FUnrealMCPResult::Error(Bound.Code, Bound.Message);
		}
		TArray<TSharedPtr<FJsonValue>> CopiedAnimations;
		TArray<TSharedPtr<FJsonValue>> SkippedAnimations;
		if (bCopyAnimations)
		{
			TMap<FName, FName> Remap;
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				if (Pair.Key && Pair.Value)
				{
					Remap.Add(Pair.Key->GetFName(), Pair.Value->GetFName());
				}
			}
			TSet<FString> Requested;
			for (const FString& Name : AnimationNames)
			{
				Requested.Add(Name);
			}
			TSet<FString> Matched;
			auto AddSkipped = [&SkippedAnimations](
				const FString& Name,
				const FString& Reason,
				const TArray<FString>& Missing)
			{
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("name"), Name);
				Row->SetStringField(TEXT("reason"), Reason);
				if (Missing.Num() > 0)
				{
					TArray<TSharedPtr<FJsonValue>> Values;
					for (const FString& Widget : Missing)
					{
						Values.Add(MakeShared<FJsonValueString>(Widget));
					}
					Row->SetArrayField(TEXT("missing"), Values);
				}
				SkippedAnimations.Add(MakeShared<FJsonValueObject>(Row));
			};
			const TArray<UWidgetAnimation*> SourceAnimations = SourceBlueprint->Animations;
			for (UWidgetAnimation* SourceAnimation : SourceAnimations)
			{
				if (!SourceAnimation)
				{
					continue;
				}
				const FString SourceName = SourceAnimation->GetName();
				if (Requested.Num() > 0 && !Requested.Contains(SourceName))
				{
					continue;
				}
				Matched.Add(SourceName);
				TArray<FString> Missing;
				for (const FWidgetAnimationBinding& Binding : SourceAnimation->AnimationBindings)
				{
					if (Binding.WidgetName.IsNone())
					{
						continue;
					}
					if (!Remap.Contains(Binding.WidgetName))
					{
						Missing.AddUnique(Binding.WidgetName.ToString());
					}
				}
				if (Missing.Num() > 0)
				{
					AddSkipped(SourceName, TEXT("outside_copy"), Missing);
					continue;
				}
				FString NewAnimationName = SourceName;
				for (int32 SuffixIndex = 1; SuffixIndex < 1000; ++SuffixIndex)
				{
					if (_WidgetHandler::ValidateAnimationName(
							TargetBlueprint, NewAnimationName, nullptr).bOk)
					{
						break;
					}
					NewAnimationName = FString::Printf(TEXT("%s_%d"), *SourceName, SuffixIndex);
				}
				FUnrealMCPResult AnimationError;
				UWidgetAnimation* AnimationCopy = _WidgetHandler::DuplicateWidgetAnimation(
					TargetBlueprint,
					SourceAnimation,
					NewAnimationName,
					Remap,
					AnimationError);
				if (!AnimationCopy)
				{
					AddSkipped(SourceName, TEXT("copy_failed"), TArray<FString>());
					continue;
				}
				TArray<TPair<EWidgetAnimationEvent, FName>> SourceEvents;
				_WidgetHandler::CollectAnimationEvents(
					SourceBlueprint, SourceAnimation, SourceEvents);
				int32 EventsSkipped = 0;
				const int32 EventNodes = _WidgetHandler::CopyAnimationEvents(
					TargetBlueprint, AnimationCopy, SourceEvents, EventsSkipped);
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("name"), SourceName);
				Row->SetStringField(TEXT("new_name"), AnimationCopy->GetName());
				Row->SetNumberField(
					TEXT("tracks"), _WidgetHandler::CountTracks(AnimationCopy));
				Row->SetNumberField(TEXT("event_nodes"), EventNodes);
				Row->SetNumberField(TEXT("events_skipped"), EventsSkipped);
				CopiedAnimations.Add(MakeShared<FJsonValueObject>(Row));
			}
			for (const FString& RequestedName : Requested)
			{
				if (!Matched.Contains(RequestedName))
				{
					AddSkipped(RequestedName, TEXT("not_found"), TArray<FString>());
				}
			}
		}
		Payload = _WidgetHandler::DescribeWidget(TargetBlueprint, Copy);
		Payload->SetStringField(TEXT("path"), SourceBlueprint->GetPathName());
		Payload->SetStringField(TEXT("target"), TargetBlueprint->GetPathName());
		Payload->SetNumberField(TEXT("count"), Count);
		Payload->SetNumberField(TEXT("binding_count"), BindingCount);
		Payload->SetNumberField(TEXT("bindings_skipped"), BindingsSkipped);
		Payload->SetArrayField(TEXT("animations_copied"), CopiedAnimations);
		Payload->SetArrayField(TEXT("animations_skipped"), SkippedAnimations);
	}
	return FinishWidgetWrite(TargetBlueprint, Params, Payload);
}

namespace _WidgetHandler
{
const TCHAR* NavigationRuleName(EUINavigationRule Rule){
		switch (Rule)
		{
		case EUINavigationRule::Explicit: return TEXT("explicit");
		case EUINavigationRule::Wrap: return TEXT("wrap");
		case EUINavigationRule::Stop: return TEXT("stop");
		case EUINavigationRule::Custom: return TEXT("custom");
		case EUINavigationRule::CustomBoundary: return TEXT("custom_boundary");
		case EUINavigationRule::Escape:
		default:
			return TEXT("escape");
		}
	}

bool ParseNavigationRule(const FString& Name, EUINavigationRule& OutRule){
		if (Name == TEXT("escape"))
		{
			OutRule = EUINavigationRule::Escape;
			return true;
		}
		if (Name == TEXT("explicit"))
		{
			OutRule = EUINavigationRule::Explicit;
			return true;
		}
		if (Name == TEXT("wrap"))
		{
			OutRule = EUINavigationRule::Wrap;
			return true;
		}
		if (Name == TEXT("stop"))
		{
			OutRule = EUINavigationRule::Stop;
			return true;
		}
		if (Name == TEXT("custom"))
		{
			OutRule = EUINavigationRule::Custom;
			return true;
		}
		if (Name == TEXT("custom_boundary"))
		{
			OutRule = EUINavigationRule::CustomBoundary;
			return true;
		}
		return false;
	}

bool ParseNavigationDirection(const FString& Name, EUINavigation& OutDirection){
		if (Name == TEXT("up"))
		{
			OutDirection = EUINavigation::Up;
			return true;
		}
		if (Name == TEXT("down"))
		{
			OutDirection = EUINavigation::Down;
			return true;
		}
		if (Name == TEXT("left"))
		{
			OutDirection = EUINavigation::Left;
			return true;
		}
		if (Name == TEXT("right"))
		{
			OutDirection = EUINavigation::Right;
			return true;
		}
		if (Name == TEXT("next"))
		{
			OutDirection = EUINavigation::Next;
			return true;
		}
		if (Name == TEXT("previous"))
		{
			OutDirection = EUINavigation::Previous;
			return true;
		}
		return false;
	}

const TCHAR* NavigationDirectionName(EUINavigation Direction){
		switch (Direction)
		{
		case EUINavigation::Down: return TEXT("down");
		case EUINavigation::Left: return TEXT("left");
		case EUINavigation::Right: return TEXT("right");
		case EUINavigation::Next: return TEXT("next");
		case EUINavigation::Previous: return TEXT("previous");
		case EUINavigation::Up:
		default:
			return TEXT("up");
		}
	}

TSharedPtr<FJsonObject> NavigationDirectionJson(const FWidgetNavigationData& Data){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("rule"), NavigationRuleName(Data.Rule));
		Json->SetStringField(TEXT("target"), Data.WidgetToFocus.IsNone() ? FString() : Data.WidgetToFocus.ToString());
		return Json;
	}

TSharedPtr<FJsonObject> NavigationToJson(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		Payload->SetStringField(TEXT("name"), Widget->GetName());
		const EUINavigation Directions[] = {
			EUINavigation::Up,
			EUINavigation::Down,
			EUINavigation::Left,
			EUINavigation::Right,
			EUINavigation::Next,
			EUINavigation::Previous
		};
		for (EUINavigation Direction : Directions)
		{
			FWidgetNavigationData DefaultData;
			const FWidgetNavigationData& Data = Widget->Navigation
				? Widget->Navigation->GetNavigationData(Direction)
				: DefaultData;
			Payload->SetObjectField(NavigationDirectionName(Direction), NavigationDirectionJson(Data));
		}
		return Payload;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	return FUnrealMCPResult::Ok(_WidgetHandler::NavigationToJson(WidgetBlueprint, Lookup.Widget));
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetNavigation(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString DirectionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("direction")).ToLower();
	const FString RuleName = FUnrealMCPUtils::GetStringParam(Params, TEXT("rule")).ToLower();
	const FString Target = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
	EUINavigation Direction = EUINavigation::Invalid;
	EUINavigationRule Rule = EUINavigationRule::Escape;
	if (!_WidgetHandler::ParseNavigationDirection(DirectionName, Direction))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("direction must be up, down, left, right, next, or previous"));
	}
	if (!_WidgetHandler::ParseNavigationRule(RuleName, Rule))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rule must be escape, explicit, wrap, stop, custom, or custom_boundary"));
	}
	const bool bNeedsTarget = Rule == EUINavigationRule::Explicit || Rule == EUINavigationRule::Custom || Rule == EUINavigationRule::CustomBoundary;
	if (bNeedsTarget && Target.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target is required for explicit, custom, and custom_boundary"));
	}
	if (!bNeedsTarget && !Target.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target is only used by explicit, custom, and custom_boundary"));
	}
	if (Rule == EUINavigationRule::Explicit && !WidgetBlueprint->WidgetTree->FindWidget(*Target))
	{
		TArray<UWidget*> AllWidgets;
		WidgetBlueprint->WidgetTree->GetAllWidgets(AllWidgets);
		TArray<FString> WidgetNames;
		WidgetNames.Reserve(AllWidgets.Num());
		for (const UWidget* Widget : AllWidgets)
		{
			if (Widget)
			{
				WidgetNames.Add(Widget->GetName());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("WidgetNotFound"),
			FString::Printf(TEXT("Widget '%s' was not found"), *Target) + FUnrealMCPUtils::SuggestNames(WidgetNames, Target),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("widget"),
				Target,
				FUnrealMCPUtils::SuggestNameMatches(WidgetNames, Target, 5)));
	}

	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Navigation")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		if (!Widget->Navigation)
		{
			Widget->Navigation = NewObject<UWidgetNavigation>(Widget, NAME_None, RF_Transactional);
		}
		if (!Widget->Navigation)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create widget navigation"));
		}
		FUnrealMCPUtils::PrepareTransactional(Widget->Navigation);
		FWidgetNavigationData& Data = Widget->Navigation->GetNavigationData(Direction);
		Data.Rule = Rule;
		Data.WidgetToFocus = bNeedsTarget ? FName(*Target) : NAME_None;
		Data.Widget = nullptr;
		Payload = _WidgetHandler::NavigationToJson(WidgetBlueprint, Widget);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListBindable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	TArray<TSharedPtr<FJsonValue>> Properties;
	TSet<const FDelegateProperty*> Attributes;
	for (TFieldIterator<FDelegateProperty> It(Widget->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		const FString DelegateName = It->GetName();
		if (!DelegateName.EndsWith(TEXT("Delegate")))
		{
			continue;
		}
		const FString PropertyName = DelegateName.LeftChop(8);
		const _WidgetHandler::BindTarget Target = _WidgetHandler::FindBindTarget(Widget, PropertyName);
		if (!Target.bAttribute || Target.Delegate != *It)
		{
			continue;
		}
		Attributes.Add(*It);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("property"), PropertyName);
		Json->SetStringField(TEXT("kind"), TEXT("property"));
		Json->SetBoolField(TEXT("pure"), true);
		Properties.Add(MakeShareable(new FJsonValueObject(Json)));
	}
	for (TFieldIterator<FDelegateProperty> It(Widget->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (Attributes.Contains(*It))
		{
			continue;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("property"), It->GetName());
		Json->SetStringField(TEXT("kind"), TEXT("event"));
		Json->SetBoolField(TEXT("pure"), false);
		Properties.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult WidgetPageError;
	if (!_WidgetHandler::ReadWidgetPage(
			Params, 0, 2000, Offset, Limit, WidgetPageError))
	{
		return WidgetPageError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Properties, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), Widget->GetName());
	Payload->SetStringField(TEXT("tree_path"), Lookup.TreePath);
	Payload->SetBoolField(TEXT("bindings_allowed"), WidgetBlueprint->ArePropertyBindingsAllowed());
	Payload->SetArrayField(TEXT("properties"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}
