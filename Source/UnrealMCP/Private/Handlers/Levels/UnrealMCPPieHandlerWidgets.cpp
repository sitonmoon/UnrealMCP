#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Blueprint/IUserListEntry.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetNavigation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ListView.h"
#include "Components/ListViewBase.h"
#include "Components/TileView.h"
#include "Components/TreeView.h"
#include "Components/WidgetComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"

namespace _PieHandler
{
	const TCHAR* NavigationDirectionName(EUINavigation Direction)
	{
		switch (Direction)
		{
		case EUINavigation::Up:
			return TEXT("up");
		case EUINavigation::Down:
			return TEXT("down");
		case EUINavigation::Left:
			return TEXT("left");
		case EUINavigation::Right:
			return TEXT("right");
		case EUINavigation::Next:
			return TEXT("next");
		case EUINavigation::Previous:
			return TEXT("previous");
		default:
			return TEXT("invalid");
		}
	}

	const TCHAR* NavigationRuleName(EUINavigationRule Rule)
	{
		switch (Rule)
		{
		case EUINavigationRule::Escape:
			return TEXT("escape");
		case EUINavigationRule::Explicit:
			return TEXT("explicit");
		case EUINavigationRule::Wrap:
			return TEXT("wrap");
		case EUINavigationRule::Stop:
			return TEXT("stop");
		case EUINavigationRule::Custom:
			return TEXT("custom");
		case EUINavigationRule::CustomBoundary:
			return TEXT("custom_boundary");
		default:
			return TEXT("invalid");
		}
	}

	UWidgetComponent* FindWidgetComponent(UWorld* World, UWidget* Widget)
	{
		if (!Widget || !World)
		{
			return nullptr;
		}
		UUserWidget* OwnerWidget = Cast<UUserWidget>(Widget);
		if (!OwnerWidget)
		{
			OwnerWidget = Widget->GetTypedOuter<UUserWidget>();
		}
		if (!OwnerWidget)
		{
			return nullptr;
		}
		if (UWidgetComponent* Direct = OwnerWidget->GetTypedOuter<UWidgetComponent>())
		{
			return Direct;
		}
		for (TObjectIterator<UWidgetComponent> It; It; ++It)
		{
			UWidgetComponent* Component = *It;
			if (Component && Component->GetWorld() == World
				&& Component->GetUserWidgetObject() == OwnerWidget)
			{
				return Component;
			}
		}
		return nullptr;
	}

	UWidget* ResolveWidgetTarget(
		UWorld* World,
		const FString& WidgetName,
		const FString& OwnerName,
		FUnrealMCPResult& OutError)
	{
		if (WidgetName.IsEmpty())
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("widget must not be empty"));
			return nullptr;
		}
		if (!OwnerName.IsEmpty())
		{
			UUserWidget* OwnerWidget = nullptr;
			if (!FindPlayWidget(World, OwnerName, OwnerWidget, OutError))
			{
				return nullptr;
			}
			return FindDescendantWidget(OwnerWidget, WidgetName, OutError);
		}
		UUserWidget* RootWidget = nullptr;
		FUnrealMCPResult RootError;
		if (FindPlayWidget(World, WidgetName, RootWidget, RootError))
		{
			return RootWidget->WidgetTree ? RootWidget->WidgetTree->RootWidget : RootWidget;
		}
		TArray<UUserWidget*> Widgets;
		bool bScanTruncated = false;
		CollectPlayWidgets(World, 2000, Widgets, bScanTruncated);
		TArray<UWidget*> Matches;
		for (UUserWidget* Candidate : Widgets)
		{
			FUnrealMCPResult CandidateError;
			UWidget* Found = FindDescendantWidget(Candidate, WidgetName, CandidateError);
			if (Found)
			{
				Matches.AddUnique(Found);
			}
		}
		if (Matches.Num() == 1)
		{
			return Matches[0];
		}
		if (Matches.Num() > 1)
		{
			TArray<TSharedPtr<FJsonValue>> Paths;
			for (const UWidget* Match : Matches)
			{
				Paths.Add(MakeShared<FJsonValueString>(WidgetPath(Match)));
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetArrayField(TEXT("paths"), Paths);
			OutError = FUnrealMCPResult::Error(
				TEXT("WidgetAmbiguous"),
				FString::Printf(
					TEXT("'%s' matches %d widgets; pass widget_owner"),
					*WidgetName,
					Matches.Num()),
				Details);
			return nullptr;
		}
		TArray<FString> Candidates;
		for (const UUserWidget* Candidate : Widgets)
		{
			Candidates.Add(Candidate->GetName());
		}
		OutError = FUnrealMCPResult::Error(
			TEXT("WidgetNotFound"),
			FString::Printf(TEXT("No play-world widget named '%s'"), *WidgetName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("widget"),
				WidgetName,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, WidgetName, 5)));
		return nullptr;
	}

	TSharedPtr<FJsonObject> WidgetGeometryToJson(UWorld* World, UWidget* Widget)
	{
		if (!Widget)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Geometry = MakeShared<FJsonObject>();
		const UWidgetComponent* Component = FindWidgetComponent(World, Widget);
		if (Component && Component->GetWidgetSpace() == EWidgetSpace::World)
		{
			const FVector2D LocalSize = Widget->GetCachedGeometry().GetLocalSize();
			Geometry->SetStringField(TEXT("space"), TEXT("world"));
			Geometry->SetNumberField(TEXT("width"), LocalSize.X);
			Geometry->SetNumberField(TEXT("height"), LocalSize.Y);
			Geometry->SetBoolField(TEXT("on_screen"), false);
			return Geometry;
		}
		FVector2D Center(0.0, 0.0);
		FVector2D Size(0.0, 0.0);
		bool bOnScreen = false;
		if (!WidgetGeometryToViewport(
				World, Widget->GetCachedGeometry(), Center, Size, bOnScreen))
		{
			return nullptr;
		}
		Geometry->SetStringField(TEXT("space"), TEXT("screen"));
		Geometry->SetNumberField(TEXT("x"), Center.X);
		Geometry->SetNumberField(TEXT("y"), Center.Y);
		Geometry->SetNumberField(TEXT("width"), Size.X);
		Geometry->SetNumberField(TEXT("height"), Size.Y);
		Geometry->SetNumberField(TEXT("left"), Center.X - Size.X * 0.5);
		Geometry->SetNumberField(TEXT("top"), Center.Y - Size.Y * 0.5);
		Geometry->SetNumberField(TEXT("right"), Center.X + Size.X * 0.5);
		Geometry->SetNumberField(TEXT("bottom"), Center.Y + Size.Y * 0.5);
		Geometry->SetBoolField(TEXT("on_screen"), bOnScreen);
		return Geometry;
	}

	TSharedPtr<FJsonObject> WidgetComponentToJson(UWidget* Widget)
	{
		UWidgetComponent* Component = FindWidgetComponent(
			Widget ? Widget->GetWorld() : nullptr, Widget);
		if (!Component)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(
			TEXT("name"), Component->GetName());
		Json->SetStringField(
			TEXT("class"), Component->GetClass() ? Component->GetClass()->GetName() : FString());
		const AActor* Owner = Component->GetOwner();
		Json->SetStringField(TEXT("owner"), Owner ? Owner->GetName() : FString());
		Json->SetStringField(TEXT("owner_label"), Owner ? Owner->GetActorLabel() : FString());
		Json->SetStringField(
			TEXT("space"),
			Component->GetWidgetSpace() == EWidgetSpace::World ? TEXT("world") : TEXT("screen"));
		Json->SetStringField(
			TEXT("geometry_mode"),
			Component->GetGeometryMode() == EWidgetGeometryMode::Cylinder
				? TEXT("cylinder")
				: TEXT("plane"));
		const FVector2D DrawSize = Component->GetDrawSize();
		TSharedPtr<FJsonObject> DrawSizeJson = MakeShared<FJsonObject>();
		DrawSizeJson->SetNumberField(TEXT("x"), DrawSize.X);
		DrawSizeJson->SetNumberField(TEXT("y"), DrawSize.Y);
		Json->SetObjectField(TEXT("draw_size"), DrawSizeJson);
		const FVector2D Pivot = Component->GetPivot();
		TSharedPtr<FJsonObject> PivotJson = MakeShared<FJsonObject>();
		PivotJson->SetNumberField(TEXT("x"), Pivot.X);
		PivotJson->SetNumberField(TEXT("y"), Pivot.Y);
		Json->SetObjectField(TEXT("pivot"), PivotJson);
		Json->SetBoolField(TEXT("draw_at_desired_size"), Component->GetDrawAtDesiredSize());
		Json->SetBoolField(TEXT("two_sided"), Component->GetTwoSided());
		Json->SetBoolField(TEXT("tick_when_offscreen"), Component->GetTickWhenOffscreen());
		Json->SetBoolField(TEXT("manually_redraw"), Component->GetManuallyRedraw());
		Json->SetNumberField(TEXT("redraw_time"), Component->GetRedrawTime());
		Json->SetStringField(
			TEXT("widget_class"),
			Component->GetWidgetClass() ? Component->GetWidgetClass()->GetPathName() : FString());
		const FTransform Transform = Component->GetComponentTransform();
		TSharedPtr<FJsonObject> TransformJson = MakeShared<FJsonObject>();
		TransformJson->SetObjectField(
			TEXT("location"), FUnrealMCPUtils::VectorToJson(Transform.GetLocation()));
		TransformJson->SetObjectField(
			TEXT("rotation"), FUnrealMCPUtils::RotatorToJson(Transform.Rotator()));
		TransformJson->SetObjectField(
			TEXT("scale"), FUnrealMCPUtils::VectorToJson(Transform.GetScale3D()));
		Json->SetObjectField(TEXT("world_transform"), TransformJson);
		return Json;
	}

	TSharedPtr<FJsonObject> WidgetFocusToJson(UWorld* World, UWidget* Widget)
	{
		if (!Widget)
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetBoolField(TEXT("has_keyboard_focus"), Widget->HasKeyboardFocus());
		Json->SetBoolField(TEXT("has_focused_descendants"), Widget->HasFocusedDescendants());
		APlayerController* PlayerController = Widget->GetOwningPlayer();
		Json->SetBoolField(
			TEXT("has_user_focus"),
			PlayerController ? Widget->HasUserFocus(PlayerController) : false);
		Json->SetBoolField(
			TEXT("has_user_focused_descendants"),
			PlayerController ? Widget->HasUserFocusedDescendants(PlayerController) : false);
		const TSharedPtr<SWidget> FocusedWidget =
			FSlateApplication::Get().GetKeyboardFocusedWidget();
		if (FocusedWidget.IsValid())
		{
			TMap<const SWidget*, UWidget*> WidgetMap;
			CollectSlateWidgetMap(World, 2000, WidgetMap);
			if (UWidget* const* Found = WidgetMap.Find(FocusedWidget.Get()))
			{
				const UUserWidget* FocusedOwner = (*Found)->GetTypedOuter<UUserWidget>();
				Json->SetStringField(TEXT("focused_widget"), (*Found)->GetName());
				Json->SetStringField(TEXT("focused_widget_path"), WidgetPath(*Found));
				Json->SetStringField(
					TEXT("focused_owner"), FocusedOwner ? FocusedOwner->GetName() : FString());
			}
		}
		return Json;
	}

	TSharedPtr<FJsonObject> WidgetNavigationToJson(UWidget* Widget)
	{
		if (!Widget)
		{
			return nullptr;
		}
		const EUINavigation Directions[] = {
			EUINavigation::Up,
			EUINavigation::Down,
			EUINavigation::Left,
			EUINavigation::Right,
			EUINavigation::Next,
			EUINavigation::Previous};
		UWidgetTree* WidgetTree =
			Widget->GetTypedOuter<UUserWidget>() ? Widget->GetTypedOuter<UUserWidget>()->WidgetTree : nullptr;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		for (EUINavigation Direction : Directions)
		{
			FWidgetNavigationData Data;
			if (Widget->Navigation)
			{
				Data = Widget->Navigation->GetNavigationData(Direction);
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("rule"), NavigationRuleName(Data.Rule));
			const FString Target = Data.WidgetToFocus.ToString();
			if (!Target.IsEmpty())
			{
				Row->SetStringField(TEXT("target"), Target);
			}
			UWidget* Resolved = Data.Widget.Get();
			if (!Resolved && WidgetTree && !Target.IsEmpty())
			{
				Resolved = WidgetTree->FindWidget(Data.WidgetToFocus);
			}
			if (Resolved)
			{
				Row->SetStringField(TEXT("resolved_widget"), Resolved->GetName());
				Row->SetStringField(TEXT("resolved_path"), WidgetPath(Resolved));
			}
			Json->SetObjectField(NavigationDirectionName(Direction), Row);
		}
		return Json;
	}

	TSharedPtr<FJsonObject> ListViewToJson(
		UWorld* World,
		UWidget* Widget,
		int32 Offset,
		int32 Limit,
		int32 MaxEntries,
		bool bIncludeGeometry,
		bool& bOutTruncated)
	{
		UListView* List = Cast<UListView>(Widget);
		if (!List)
		{
			return nullptr;
		}
		const TArray<UObject*>& Items = List->GetListItems();
		UObject* SelectedItem = List->GetSelectedItem<UObject>();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(
			TEXT("list_kind"),
			Cast<UTreeView>(Widget) ? TEXT("tree") : (Cast<UTileView>(Widget) ? TEXT("tile") : TEXT("list")));
		UClass* EntryClass = Cast<UListViewBase>(Widget)->GetEntryWidgetClass().Get();
		Json->SetStringField(
			TEXT("entry_widget_class"), EntryClass ? EntryClass->GetPathName() : FString());
		Json->SetBoolField(
			TEXT("entry_implements_user_list_entry"),
			EntryClass && EntryClass->ImplementsInterface(UUserListEntry::StaticClass()));
		Json->SetNumberField(TEXT("num_items"), Items.Num());
		Json->SetNumberField(TEXT("item_count"), Items.Num());
		Json->SetNumberField(
			TEXT("selected_index"), SelectedItem ? Items.IndexOfByKey(SelectedItem) : -1);
		if (SelectedItem)
		{
			Json->SetStringField(TEXT("selected_item"), SelectedItem->GetName());
			Json->SetStringField(
				TEXT("selected_item_class"),
				SelectedItem->GetClass() ? SelectedItem->GetClass()->GetName() : FString());
		}
		const TArray<UUserWidget*>& Displayed = List->GetDisplayedEntryWidgets();
		const int32 Total = Displayed.Num();
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 PageLimit = Limit <= 0 ? MaxEntries : FMath::Min(Limit, MaxEntries);
		const int32 End = FMath::Min(Total, Start + PageLimit);
		TArray<TSharedPtr<FJsonValue>> Entries;
		for (int32 Index = Start; Index < End; ++Index)
		{
			UUserWidget* EntryWidget = Displayed[Index];
			IUserObjectListEntry* EntryInterface =
				EntryWidget ? Cast<IUserObjectListEntry>(EntryWidget) : nullptr;
			UObject* Item = EntryInterface ? EntryInterface->GetListItem<UObject>() : nullptr;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("entry_index"), Index);
			Row->SetNumberField(
				TEXT("index"), Item ? Items.IndexOfByKey(Item) : INDEX_NONE);
			if (Item)
			{
				Row->SetNumberField(TEXT("item_index"), Items.IndexOfByKey(Item));
				Row->SetStringField(TEXT("item"), Item->GetName());
				Row->SetStringField(TEXT("item_name"), Item->GetName());
				Row->SetStringField(
					TEXT("item_class"), Item->GetClass() ? Item->GetClass()->GetName() : FString());
			}
			Row->SetBoolField(TEXT("is_displayed"), true);
			if (EntryWidget)
			{
				Row->SetStringField(TEXT("entry_widget"), EntryWidget->GetName());
				Row->SetStringField(
					TEXT("entry_class"),
					EntryWidget->GetClass() ? EntryWidget->GetClass()->GetName() : FString());
			}
			Row->SetBoolField(TEXT("is_selected"), Item && Item == SelectedItem);
			if (bIncludeGeometry && EntryWidget)
			{
				const TSharedPtr<FJsonObject> Geometry = WidgetGeometryToJson(World, EntryWidget);
				if (Geometry.IsValid())
				{
					Row->SetObjectField(TEXT("geometry"), Geometry);
				}
			}
			Entries.Add(MakeShared<FJsonValueObject>(Row));
		}
		Json->SetArrayField(TEXT("entries"), Entries);
		Json->SetNumberField(TEXT("entries_total"), Total);
		Json->SetNumberField(TEXT("entries_offset"), Start);
		Json->SetNumberField(TEXT("entries_count"), Entries.Num());
		Json->SetBoolField(TEXT("entries_generated"), Total > 0);
		const bool bTruncated = Start + Entries.Num() < Total || Total > MaxEntries;
		Json->SetBoolField(TEXT("entries_truncated"), bTruncated);
		bOutTruncated = bTruncated;
		return Json;
	}
}
