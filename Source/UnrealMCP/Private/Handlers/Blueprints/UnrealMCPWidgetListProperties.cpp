// Read projected editable properties for every widget in a Widget Blueprint tree.
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelWidget.h"
#include "Components/Widget.h"
#include "JsonObjectConverter.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"

namespace _WidgetPropsHandler
{
	struct FTreeRow
	{
		UWidget* Widget = nullptr;
		FString Parent;
		FString TreePath;
	};

	void VisitTree(
		UWidget* Widget,
		const FString& ParentName,
		const FString& Prefix,
		TArray<FTreeRow>& OutRows)
	{
		if (!Widget)
		{
			return;
		}
		FTreeRow Row;
		Row.Widget = Widget;
		Row.Parent = ParentName;
		Row.TreePath = Prefix.IsEmpty()
			? Widget->GetName()
			: Prefix + TEXT("/") + Widget->GetName();
		OutRows.Add(Row);

		if (INamedSlotInterface* Host = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			Host->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				VisitTree(
					Host->GetContentForSlot(SlotName),
					Widget->GetName(),
					Row.TreePath,
					OutRows);
			}
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				VisitTree(
					Panel->GetChildAt(Index),
					Widget->GetName(),
					Row.TreePath,
					OutRows);
			}
		}
	}

	const TSet<FString>& ClassPropertyKeys(
		UWidget* Widget,
		TMap<UClass*, TSet<FString>>& Cache,
		FString& OutError)
	{
		UClass* Class = Widget ? Widget->GetClass() : nullptr;
		if (const TSet<FString>* Cached = Cache.Find(Class))
		{
			return *Cached;
		}
		TSharedPtr<FJsonObject> Properties;
		if (!FUnrealMCPUtils::EditableObjectToJson(Widget, Properties, OutError))
		{
			return Cache.Add(Class, TSet<FString>());
		}
		TSet<FString> Keys;
		for (const auto& Pair : Properties->Values)
		{
			Keys.Add(Pair.Key);
		}
		return Cache.Add(Class, MoveTemp(Keys));
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListProperties(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const TArray<TSharedPtr<FJsonValue>>* Requested = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("properties"), Requested) || !Requested)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("properties is required"));
	}
	TArray<FString> PropertyNames;
	bool bAllProperties = false;
	for (const TSharedPtr<FJsonValue>& Value : *Requested)
	{
		if (!Value.IsValid() || Value->Type != EJson::String)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("properties must contain strings"));
		}
		const FString Name = Value->AsString();
		if (Name == TEXT("*"))
		{
			bAllProperties = true;
			continue;
		}
		if (Name.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("properties must not contain an empty name"));
		}
		if (PropertyNames.Contains(Name))
		{
			continue;
		}
		PropertyNames.Add(Name);
	}
	if (bAllProperties && PropertyNames.Num() > 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("properties must be [\"*\"] or named fields, not both"));
	}
	if (!bAllProperties && PropertyNames.Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("properties is empty"));
	}
	if (PropertyNames.Num() > 50)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("properties must contain at most 50 names"),
			[&]()
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("properties"));
				Details->SetNumberField(TEXT("max_items"), 50);
				return Details;
			}());
	}

	int32 Offset = 0;
	int32 Limit = 100;
	if (Params.IsValid() && Params->HasField(TEXT("offset")))
	{
		double Number = 0.0;
		if (!Params->TryGetNumberField(TEXT("offset"), Number)
			|| !FMath::IsFinite(Number) || Number != FMath::TruncToDouble(Number)
			|| Number < 0)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("offset"));
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("offset must be an integer >= 0"), Details);
		}
		Offset = static_cast<int32>(Number);
	}
	if (Params.IsValid() && Params->HasField(TEXT("limit")))
	{
		double Number = 0.0;
		if (!Params->TryGetNumberField(TEXT("limit"), Number)
			|| !FMath::IsFinite(Number) || Number != FMath::TruncToDouble(Number)
			|| Number < 0 || Number > 500)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("limit"));
			Details->SetNumberField(TEXT("min"), 0);
			Details->SetNumberField(TEXT("max"), 500);
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("limit must be an integer from 0 to 500"),
				Details);
		}
		Limit = static_cast<int32>(Number);
	}
	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));

	bool bInheritedTree = false;
	UWidgetBlueprint* OwnerBlueprint =
		FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInheritedTree);
	UWidgetBlueprint* TreeOwner = OwnerBlueprint ? OwnerBlueprint : WidgetBlueprint;
	UWidgetTree* Tree = TreeOwner ? TreeOwner->WidgetTree : nullptr;
	if (!Tree || !Tree->RootWidget)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("The WidgetTree has no root widget"));
	}

	TArray<_WidgetPropsHandler::FTreeRow> TreeRows;
	_WidgetPropsHandler::VisitTree(Tree->RootWidget, FString(), FString(), TreeRows);

	TArray<_WidgetPropsHandler::FTreeRow> Matched;
	for (const _WidgetPropsHandler::FTreeRow& Row : TreeRows)
	{
		if (!Row.Widget)
		{
			continue;
		}
		if (!NameFilter.IsEmpty()
			&& !Row.Widget->GetName().Contains(NameFilter, ESearchCase::IgnoreCase)
			&& !Row.TreePath.Contains(NameFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!ClassFilter.IsEmpty())
		{
			const UClass* Class = Row.Widget->GetClass();
			const FString ClassName = Class ? Class->GetName() : FString();
			const FString ClassPath = Class ? Class->GetPathName() : FString();
			if (!ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase)
				&& !ClassPath.Contains(ClassFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
		}
		Matched.Add(Row);
	}

	if (!bAllProperties)
	{
		TMap<UClass*, TSet<FString>> KeyCache;
		TSet<FString> Allowed;
		for (const _WidgetPropsHandler::FTreeRow& Row : TreeRows)
		{
			FString PropertyError;
			const TSet<FString>& Keys =
				_WidgetPropsHandler::ClassPropertyKeys(Row.Widget, KeyCache, PropertyError);
			Allowed.Append(Keys);
		}
		for (const FString& Name : PropertyNames)
		{
			if (Allowed.Contains(Name))
			{
				continue;
			}
			TArray<FString> SortedAllowed = Allowed.Array();
			SortedAllowed.Sort();
			TArray<TSharedPtr<FJsonValue>> Candidates;
			for (int32 Index = 0; Index < SortedAllowed.Num() && Index < 20; ++Index)
			{
				Candidates.Add(MakeShared<FJsonValueString>(SortedAllowed[Index]));
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("properties"));
			Details->SetStringField(TEXT("unknown"), Name);
			Details->SetArrayField(TEXT("allowed"), Candidates);
			return FUnrealMCPResult::Error(
				TEXT("UnknownParameter"),
				FString::Printf(
					TEXT("Property '%s' is not editable on any widget in this tree"), *Name),
				Details);
		}
	}

	const int32 Total = Matched.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (int32 Index = Start; Index < End; ++Index)
	{
		const _WidgetPropsHandler::FTreeRow& Source = Matched[Index];
		UWidget* Widget = Source.Widget;
		TSharedPtr<FJsonObject> FullProperties;
		FString PropertyError;
		if (!FUnrealMCPUtils::EditableObjectToJson(Widget, FullProperties, PropertyError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PropertyError);
		}
		TSharedPtr<FJsonObject> Selected = MakeShared<FJsonObject>();
		if (bAllProperties)
		{
			Selected = FullProperties;
		}
		else
		{
			for (const FString& Name : PropertyNames)
			{
				if (const TSharedPtr<FJsonValue> Value = FullProperties->TryGetField(Name))
				{
					Selected->SetField(Name, Value);
				}
			}
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Widget->GetName());
		Row->SetStringField(
			TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
		Row->SetStringField(TEXT("parent"), Source.Parent);
		Row->SetStringField(TEXT("tree_path"), Source.TreePath);
		if (bInheritedTree)
		{
			Row->SetBoolField(TEXT("inherited"), true);
			Row->SetStringField(TEXT("owner"), TreeOwner->GetPathName());
		}
		Row->SetObjectField(TEXT("properties"), Selected);
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("widget_tree_owner"), TreeOwner->GetPathName());
	Payload->SetBoolField(TEXT("inherited_tree"), bInheritedTree);
	Payload->SetArrayField(TEXT("widgets"), Rows);
	TArray<TSharedPtr<FJsonValue>> RequestedJson;
	if (bAllProperties)
	{
		RequestedJson.Add(MakeShared<FJsonValueString>(TEXT("*")));
	}
	else
	{
		for (const FString& Name : PropertyNames)
		{
			RequestedJson.Add(MakeShared<FJsonValueString>(Name));
		}
	}
	Payload->SetArrayField(TEXT("properties_requested"), RequestedJson);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Rows.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}
