// Widget tree walking shared by the PIE widget readers. Panels and nested UUserWidget
// instances are both traversed so runtime trees that place child Widget Blueprints are
// addressable by name and path.
#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"

namespace _PieHandler
{
	FString WidgetPath(const UWidget* Widget)
	{
		TArray<FString> Parts;
		const UWidget* Current = Widget;
		int32 Guard = 0;
		while (Current && Guard++ < 64)
		{
			Parts.Insert(Current->GetName(), 0);
			if (const UPanelWidget* Parent = Current->GetParent())
			{
				Current = Parent;
				continue;
			}
			const UWidgetTree* Tree = Cast<UWidgetTree>(Current->GetOuter());
			if (!Tree || Tree->RootWidget != Current)
			{
				break;
			}
			Current = Cast<UUserWidget>(Tree->GetOuter());
		}
		return FString::Join(Parts, TEXT("/"));
	}

	bool WalkWidgets(
		UWidget* Start,
		const FWidgetWalkBudget& Budget,
		TFunctionRef<bool(UWidget*, UWidget*, int32, const FString&)> Visitor,
		bool& bOutTruncated,
		bool& bOutDepthTruncated,
		FString& OutStopReason)
	{
		bOutTruncated = false;
		bOutDepthTruncated = false;
		OutStopReason.Reset();
		if (!Start)
		{
			return true;
		}

		TSet<const UWidget*> Visited;
		int32 VisitedCount = 0;
		TFunction<void(UWidget*, UWidget*, int32, const FString&)> Walk;
		Walk = [&](UWidget* Widget, UWidget* Parent, int32 Depth, const FString& Owner)
			{
				if (!Widget || bOutTruncated || bOutDepthTruncated)
				{
					return;
				}
				if (Visited.Contains(Widget))
				{
					return;
				}
				if (VisitedCount >= Budget.MaxWidgets)
				{
					bOutTruncated = true;
					OutStopReason = TEXT("budget");
					return;
				}
				Visited.Add(Widget);
				++VisitedCount;
				if (!Visitor(Widget, Parent, Depth, Owner))
				{
					return;
				}
				if (Depth >= Budget.MaxDepth)
				{
					const UPanelWidget* Panel = Cast<UPanelWidget>(Widget);
					const UUserWidget* Nested = Cast<UUserWidget>(Widget);
					const bool bHasChildren =
						(Panel && Panel->GetChildrenCount() > 0)
						|| (Nested && Nested->WidgetTree && Nested->WidgetTree->RootWidget
							&& Nested->WidgetTree->RootWidget != Widget);
					if (bHasChildren)
					{
						bOutDepthTruncated = true;
						OutStopReason = TEXT("depth");
					}
					return;
				}
				if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
				{
					for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
					{
						Walk(Panel->GetChildAt(Index), Widget, Depth + 1, Owner);
					}
				}
				if (UUserWidget* Nested = Cast<UUserWidget>(Widget))
				{
					if (Nested->WidgetTree && Nested->WidgetTree->RootWidget
						&& Nested->WidgetTree->RootWidget != Widget)
					{
						Walk(
							Nested->WidgetTree->RootWidget,
							Widget,
							Depth + 1,
							Nested->GetName());
					}
				}
			};
		Walk(Start, nullptr, 0, FString());
		return true;
	}

	int32 CountWidgets(UUserWidget* Widget)
	{
		if (!Widget || !Widget->WidgetTree || !Widget->WidgetTree->RootWidget)
		{
			return 0;
		}
		int32 Count = 0;
		bool bTruncated = false;
		bool bDepthTruncated = false;
		FString StopReason;
		FWidgetWalkBudget Budget;
		WalkWidgets(
			Widget->WidgetTree->RootWidget,
			Budget,
			[&Count](UWidget*, UWidget*, int32, const FString&)
			{
				++Count;
				return true;
			},
			bTruncated,
			bDepthTruncated,
			StopReason);
		return Count;
	}

	void CollectWidgetTree(
		UWidget* Widget,
		const FString& Parent,
		int32 Depth,
		int32 MaxRows,
		TArray<TSharedPtr<FJsonValue>>& Rows,
		bool& bOutTruncated,
		UWorld* GeometryWorld,
		int32 MaxDepth,
		bool& bOutDepthTruncated)
	{
		bOutTruncated = false;
		bOutDepthTruncated = false;
		if (!Widget)
		{
			return;
		}
		FWidgetWalkBudget Budget;
		Budget.MaxWidgets = MaxRows;
		Budget.MaxDepth = MaxDepth;
		FString StopReason;
		WalkWidgets(
			Widget,
			Budget,
			[&](UWidget* Current, UWidget* CurrentParent, int32 CurrentDepth, const FString& Owner)
			{
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("name"), Current->GetName());
				Row->SetStringField(
					TEXT("class"),
					Current->GetClass() ? Current->GetClass()->GetPathName() : FString());
				Row->SetStringField(
					TEXT("parent"),
					CurrentParent ? CurrentParent->GetName() : Parent);
				Row->SetNumberField(TEXT("depth"), Depth + CurrentDepth);
				Row->SetStringField(TEXT("path"), WidgetPath(Current));
				Row->SetStringField(TEXT("owner"), Owner);
				Row->SetBoolField(TEXT("nested"), Cast<UUserWidget>(Current) != nullptr);
				Row->SetStringField(
					TEXT("visibility"), WidgetVisibilityName(Current->GetVisibility()));
				Row->SetBoolField(TEXT("is_enabled"), Current->GetIsEnabled());
				if (GeometryWorld)
				{
					const TSharedPtr<FJsonObject> Geometry =
						WidgetGeometryToJson(GeometryWorld, Current);
					if (Geometry.IsValid())
					{
						Row->SetObjectField(TEXT("geometry"), Geometry);
					}
				}
				Rows.Add(MakeShareable(new FJsonValueObject(Row)));
				return true;
			},
			bOutTruncated,
			bOutDepthTruncated,
			StopReason);
	}

	void CollectTexts(
		UWidget* Widget,
		TArray<TSharedPtr<FJsonValue>>& Rows,
		int32& OutTotal,
		int32 MaxRows,
		bool& bOutTruncated,
		int32 MaxDepth,
		bool& bOutDepthTruncated)
	{
		OutTotal = 0;
		bOutTruncated = false;
		bOutDepthTruncated = false;
		if (!Widget)
		{
			return;
		}
		FWidgetWalkBudget Budget;
		Budget.MaxDepth = MaxDepth;
		FString StopReason;
		bool bWalkTruncated = false;
		WalkWidgets(
			Widget,
			Budget,
			[&](UWidget* Current, UWidget*, int32, const FString& Owner)
			{
				FText WidgetText;
				bool bIsText = false;
				if (const UTextBlock* TextBlock = Cast<UTextBlock>(Current))
				{
					WidgetText = TextBlock->GetText();
					bIsText = true;
				}
				else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Current))
				{
					WidgetText = RichText->GetText();
					bIsText = true;
				}
				if (!bIsText)
				{
					return true;
				}
				++OutTotal;
				if (Rows.Num() >= MaxRows)
				{
					bOutTruncated = true;
					return true;
				}
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("widget"), Current->GetName());
				Row->SetStringField(
					TEXT("class"),
					Current->GetClass() ? Current->GetClass()->GetName() : FString());
				Row->SetStringField(TEXT("text"), WidgetText.ToString());
				Row->SetStringField(TEXT("path"), WidgetPath(Current));
				Row->SetStringField(TEXT("owner"), Owner);
				const TSharedPtr<FJsonObject> Identity =
					FUnrealMCPUtils::TextIdentityToJson(WidgetText);
				if (Identity.IsValid())
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Identity->Values)
					{
						Row->SetField(Pair.Key, Pair.Value);
					}
				}
				Rows.Add(MakeShareable(new FJsonValueObject(Row)));
				return true;
			},
			bWalkTruncated,
			bOutDepthTruncated,
			StopReason);
		bOutTruncated = bOutTruncated || bWalkTruncated;
	}

	void CollectControlWidgets(
		UWidget* Root,
		int32 MaxControls,
		TArray<UWidget*>& OutControls,
		int32 MaxDepth,
		bool& bOutTruncated,
		bool& bOutDepthTruncated)
	{
		bOutTruncated = false;
		bOutDepthTruncated = false;
		if (!Root)
		{
			return;
		}
		FWidgetWalkBudget Budget;
		Budget.MaxWidgets = MaxControls;
		Budget.MaxDepth = MaxDepth;
		FString StopReason;
		WalkWidgets(
			Root,
			Budget,
			[&OutControls](UWidget* Current, UWidget*, int32, const FString&)
			{
				OutControls.Add(Current);
				return true;
			},
			bOutTruncated,
			bOutDepthTruncated,
			StopReason);
	}

	UWidget* FindDescendantWidget(
		UUserWidget* Root,
		const FString& Requested,
		FUnrealMCPResult& OutError)
	{
		if (!Root)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("WidgetNotFound"), TEXT("The widget is null"));
			return nullptr;
		}
		UWidget* RootWidget = Root->WidgetTree ? Root->WidgetTree->RootWidget : nullptr;
		if (Requested.IsEmpty())
		{
			return RootWidget ? RootWidget : Root;
		}

		TArray<UWidget*> Matches;
		TArray<FString> Candidates;
		const FString Normalized = Requested.Replace(TEXT("."), TEXT("/"));
		bool bTruncated = false;
		bool bDepthTruncated = false;
		FString StopReason;
		FWidgetWalkBudget Budget;
		WalkWidgets(
			RootWidget,
			Budget,
			[&](UWidget* Widget, UWidget*, int32, const FString&)
			{
				const FString Path = WidgetPath(Widget);
				Candidates.Add(Widget->GetName());
				if (Widget->GetName().Equals(Requested, ESearchCase::IgnoreCase)
					|| Path.Equals(Requested, ESearchCase::IgnoreCase)
					|| Path.Equals(Normalized, ESearchCase::IgnoreCase))
				{
					Matches.AddUnique(Widget);
				}
				return true;
			},
			bTruncated,
			bDepthTruncated,
			StopReason);
		if (bTruncated || bDepthTruncated)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("widget"));
			Details->SetStringField(TEXT("requested"), Requested);
			Details->SetStringField(
				TEXT("budget"), bDepthTruncated ? TEXT("depth") : TEXT("widgets"));
			Details->SetNumberField(TEXT("max_widgets"), Budget.MaxWidgets);
			Details->SetNumberField(TEXT("max_depth"), Budget.MaxDepth);
			Details->SetNumberField(TEXT("matches"), Matches.Num());
			OutError = FUnrealMCPResult::Error(
				TEXT("WidgetScanTruncated"),
				FString::Printf(
					TEXT("The widget search for '%s' stopped before covering the tree"),
					*Requested),
				Details);
			return nullptr;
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
					TEXT("'%s' matches %d widgets; pass a path"),
					*Requested,
					Matches.Num()),
				Details);
			return nullptr;
		}
		OutError = FUnrealMCPResult::Error(
			TEXT("WidgetNotFound"),
			FString::Printf(
				TEXT("No widget named '%s' inside '%s'"), *Requested, *Root->GetName()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("widget"),
				Requested,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, Requested, 5)));
		return nullptr;
	}
}
