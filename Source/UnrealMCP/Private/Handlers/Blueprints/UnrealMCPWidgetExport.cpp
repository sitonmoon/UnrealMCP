// Export a Widget Blueprint tree as a widget.build spec.
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ContentWidget.h"
#include "Components/NamedSlot.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "JsonObjectConverter.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprint.h"
#include "Handlers/Blueprints/UnrealMCPWidgetExtrasShared.h"
#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"

namespace _WidgetExportHandler
{
	constexpr int32 MaxDepth = 32;
	constexpr int32 MaxNodes = 500;

	const TSet<FString>& AllowedPropertyKeys(
		UClass* Class,
		TMap<UClass*, TSet<FString>>& Cache)
	{
		if (const TSet<FString>* Cached = Cache.Find(Class))
		{
			return *Cached;
		}
		TSet<FString> Keys;
		for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (!FUnrealMCPUtils::IsEditableObjectProperty(*It)
				|| It->HasAnyPropertyFlags(
					CPF_EditConst | CPF_InstancedReference | CPF_Transient
					| CPF_TextExportTransient | CPF_Deprecated))
			{
				continue;
			}
			Keys.Add(FJsonObjectConverter::StandardizeCase(It->GetName()));
		}
		return Cache.Add(Class, MoveTemp(Keys));
	}

	void PruneToImportableProperties(
		const UObject* Object,
		const TSharedPtr<FJsonObject>& Properties,
		TMap<UClass*, TSet<FString>>& Cache)
	{
		if (!Object || !Properties.IsValid() || !Object->GetClass())
		{
			return;
		}
		const TSet<FString>& Allowed = AllowedPropertyKeys(Object->GetClass(), Cache);
		TArray<FString> RemoveKeys;
		for (const auto& Pair : Properties->Values)
		{
			if (!Allowed.Contains(Pair.Key))
			{
				RemoveKeys.Add(Pair.Key);
			}
		}
		for (const FString& Key : RemoveKeys)
		{
			Properties->Values.Remove(Key);
		}
	}

	TSharedPtr<FJsonObject> WidgetToSpec(
		UWidget* Widget,
		bool bIncludeProperties,
		bool bIncludeSlotProperties,
		int32 Depth,
		int32& NodeCount,
		TMap<UClass*, TSet<FString>>& AllowedCache,
		FString& OutError)
	{
		if (!Widget)
		{
			return nullptr;
		}
		if (Depth > MaxDepth)
		{
			OutError = FString::Printf(
				TEXT("Widget tree is deeper than %d levels at '%s'"),
				MaxDepth,
				*Widget->GetName());
			return nullptr;
		}
		if (++NodeCount > MaxNodes)
		{
			OutError = FString::Printf(TEXT("Widget tree has more than %d widgets"), MaxNodes);
			return nullptr;
		}
		TSharedPtr<FJsonObject> Spec = MakeShared<FJsonObject>();
		Spec->SetStringField(
			TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
		Spec->SetStringField(TEXT("name"), Widget->GetName());
		if (Widget->bIsVariable)
		{
			Spec->SetBoolField(TEXT("is_variable"), true);
		}
		if (bIncludeProperties)
		{
			TSharedPtr<FJsonObject> Properties;
			if (!FUnrealMCPUtils::EditableObjectToJson(Widget, Properties, OutError))
			{
				return nullptr;
			}
			PruneToImportableProperties(Widget, Properties, AllowedCache);
			Spec->SetObjectField(TEXT("properties"), Properties);
		}
		if (bIncludeSlotProperties && Widget->Slot)
		{
			TSharedPtr<FJsonObject> SlotProperties;
			if (!FUnrealMCPUtils::EditableObjectToJson(Widget->Slot, SlotProperties, OutError))
			{
				return nullptr;
			}
			PruneToImportableProperties(Widget->Slot, SlotProperties, AllowedCache);
			Spec->SetObjectField(TEXT("slot_properties"), SlotProperties);
		}

		TArray<TSharedPtr<FJsonValue>> Children;
		auto AddChild = [&](UWidget* Child, const FString& SlotName) -> bool
		{
			if (!Child)
			{
				return true;
			}
			TSharedPtr<FJsonObject> ChildSpec = WidgetToSpec(
				Child,
				bIncludeProperties,
				bIncludeSlotProperties,
				Depth + 1,
				NodeCount,
				AllowedCache,
				OutError);
			if (!ChildSpec)
			{
				return false;
			}
			if (!SlotName.IsEmpty())
			{
				ChildSpec->SetStringField(TEXT("slot"), SlotName);
			}
			Children.Add(MakeShareable(new FJsonValueObject(ChildSpec)));
			return true;
		};

		if (INamedSlotInterface* Host = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			Host->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (!AddChild(Host->GetContentForSlot(SlotName), SlotName.ToString()))
				{
					return nullptr;
				}
			}
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				if (!AddChild(Panel->GetChildAt(Index), FString()))
				{
					return nullptr;
				}
			}
		}
		if (Children.Num() > 0)
		{
			Spec->SetArrayField(TEXT("children"), Children);
		}
		return Spec;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleExport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!WidgetBlueprint->WidgetTree || !WidgetBlueprint->WidgetTree->RootWidget)
	{
		bool bInheritedTree = false;
		UWidgetBlueprint* OwnerBlueprint =
			FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInheritedTree);
		if (OwnerBlueprint && OwnerBlueprint != WidgetBlueprint
			&& OwnerBlueprint->WidgetTree && OwnerBlueprint->WidgetTree->RootWidget)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("owner"), OwnerBlueprint->GetPathName());
			return FUnrealMCPResult::Error(
				TEXT("InheritedTree"),
				TEXT("This Widget Blueprint uses its parent's tree; export the parent instead"),
				Details);
		}
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("The WidgetTree has no root widget"));
	}

	const bool bIncludeProperties =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_properties"), true);
	const bool bIncludeSlotProperties =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_slot_properties"), true);
	bool bIncludeDesigner = false;
	bool bIncludeBindings = false;
	bool bIncludeAnimations = false;
	bool bIncludeTextIdentity = false;
	FUnrealMCPResult OptionsError;
	if (!FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("include_designer"), false, bIncludeDesigner, OptionsError)
		|| !FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("include_bindings"), false, bIncludeBindings, OptionsError)
		|| !FUnrealMCPUtils::ReadBoolParam(
			Params, TEXT("include_animations"), false, bIncludeAnimations, OptionsError)
		|| !FUnrealMCPUtils::ReadBoolParam(
			Params,
			TEXT("include_text_identity"),
			false,
			bIncludeTextIdentity,
			OptionsError))
	{
		return OptionsError;
	}

	int32 NodeCount = 0;
	TMap<UClass*, TSet<FString>> AllowedCache;
	const TSharedPtr<FJsonObject> Root = _WidgetExportHandler::WidgetToSpec(
		WidgetBlueprint->WidgetTree->RootWidget,
		bIncludeProperties,
		bIncludeSlotProperties,
		0,
		NodeCount,
		AllowedCache,
		Error);
	if (!Root)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetObjectField(TEXT("root"), Root);
	Payload->SetNumberField(TEXT("widget_count"), NodeCount);
	Payload->SetBoolField(TEXT("include_properties"), bIncludeProperties);
	Payload->SetBoolField(TEXT("include_slot_properties"), bIncludeSlotProperties);
	Payload->SetBoolField(TEXT("include_designer"), bIncludeDesigner);
	Payload->SetBoolField(TEXT("include_bindings"), bIncludeBindings);
	Payload->SetBoolField(TEXT("include_animations"), bIncludeAnimations);

	if (bIncludeDesigner)
	{
		const FUnrealMCPResult DesignerResult = HandleGetDesigner(Params);
		if (DesignerResult.bOk && DesignerResult.Payload.IsValid())
		{
			Payload->SetObjectField(TEXT("designer"), DesignerResult.Payload);
		}
		TArray<UWidget*> Widgets;
		WidgetBlueprint->WidgetTree->GetAllWidgets(Widgets);
		TArray<TSharedPtr<FJsonValue>> Flags;
		for (UWidget* Widget : Widgets)
		{
			if (!Widget)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Widget->GetName());
			Row->SetStringField(TEXT("object_path"), Widget->GetPathName());
			Row->SetStringField(
				TEXT("parent"),
				Widget->GetParent() ? Widget->GetParent()->GetName() : FString());
			Row->SetBoolField(TEXT("locked"), Widget->IsLockedInDesigner());
			Row->SetBoolField(TEXT("hidden"), Widget->bHiddenInDesigner != 0);
			Flags.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(TEXT("designer_flags"), Flags);
	}

	if (bIncludeBindings)
	{
		TArray<TSharedPtr<FJsonValue>> Bindings;
		for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("object"), Binding.ObjectName);
			Row->SetStringField(TEXT("property"), Binding.PropertyName.ToString());
			Row->SetStringField(TEXT("function"), Binding.FunctionName.ToString());
			Row->SetStringField(
				TEXT("source_property"), Binding.SourceProperty.ToString());
			Row->SetStringField(
				TEXT("kind"),
				Binding.Kind == EBindingKind::Function
					? TEXT("function")
					: TEXT("property"));
			Bindings.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(TEXT("bindings"), Bindings);
	}

	if (bIncludeAnimations)
	{
		TArray<TSharedPtr<FJsonValue>> Animations;
		for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
		{
			if (!Animation)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = _WidgetHandler::AnimationToJson(Animation);
			TArray<TPair<EWidgetAnimationEvent, FName>> Events;
			_WidgetHandler::CollectAnimationEvents(WidgetBlueprint, Animation, Events);
			TArray<TSharedPtr<FJsonValue>> EventRows;
			for (const TPair<EWidgetAnimationEvent, FName>& Event : Events)
			{
				TSharedPtr<FJsonObject> EventRow = MakeShared<FJsonObject>();
				EventRow->SetStringField(
					TEXT("action"),
					Event.Key == EWidgetAnimationEvent::Finished
						? TEXT("finished")
						: TEXT("started"));
				EventRow->SetStringField(
					TEXT("tag"),
					Event.Value.IsNone() ? FString() : Event.Value.ToString());
				EventRows.Add(MakeShared<FJsonValueObject>(EventRow));
			}
			Row->SetArrayField(TEXT("events"), EventRows);
			Animations.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(TEXT("animations"), Animations);
	}

	if (bIncludeTextIdentity)
	{
		TArray<UWidget*> Widgets;
		WidgetBlueprint->WidgetTree->GetAllWidgets(Widgets);
		TArray<TSharedPtr<FJsonValue>> Texts;
		for (UWidget* Widget : Widgets)
		{
			if (!Widget)
			{
				continue;
			}
			FText Value;
			bool bIsText = false;
			if (const UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
			{
				Value = TextBlock->GetText();
				bIsText = true;
			}
			else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
			{
				Value = RichText->GetText();
				bIsText = true;
			}
			if (!bIsText)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("widget"), Widget->GetName());
			Row->SetStringField(
				TEXT("class"),
				Widget->GetClass() ? Widget->GetClass()->GetName() : FString());
			Row->SetStringField(
				TEXT("parent"),
				Widget->GetParent() ? Widget->GetParent()->GetName() : FString());
			Row->SetStringField(TEXT("text"), Value.ToString());
			const TSharedPtr<FJsonObject> Identity =
				FUnrealMCPUtils::TextIdentityToJson(Value);
			if (Identity.IsValid())
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Identity->Values)
				{
					Row->SetField(Pair.Key, Pair.Value);
				}
			}
			Texts.Add(MakeShared<FJsonValueObject>(Row));
		}
		Payload->SetArrayField(TEXT("texts"), Texts);
	}
	return FUnrealMCPResult::Ok(Payload);
}
