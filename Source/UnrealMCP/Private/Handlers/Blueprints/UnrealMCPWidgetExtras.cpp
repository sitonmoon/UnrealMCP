#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Algo/Sort.h"
#include "Animation/WidgetAnimation.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetNavigation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/MultiLineEditableText.h"
#include "Components/MultiLineEditableTextBox.h"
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

namespace _WidgetHandler
{
bool IsUsablePaletteClass(UClass* WidgetClass){
		if (!WidgetClass || !WidgetClass->IsChildOf(UWidget::StaticClass()))
		{
			return false;
		}
		if (WidgetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_CompiledFromBlueprint))
		{
			return false;
		}
		if (WidgetClass->GetName().StartsWith(TEXT("SKEL_")) || WidgetClass->GetName().StartsWith(TEXT("REINST_")))
		{
			return false;
		}
		if (WidgetClass->GetOutermost() == GetTransientPackage())
		{
			return false;
		}
		bool bIsExperimental = false;
		bool bIsEarlyAccess = false;
		FString MostDerivedDevelopmentClassName;
		FObjectEditorUtils::GetClassDevelopmentStatus(WidgetClass, bIsExperimental, bIsEarlyAccess, MostDerivedDevelopmentClassName);
		return !bIsExperimental && !bIsEarlyAccess;
	}

bool ReadWidgetPage(
		const TSharedPtr<FJsonObject>& Params,
		int32 DefaultLimit,
		int32 MaxLimit,
		int32& OutOffset,
		int32& OutLimit,
		FUnrealMCPResult& OutError)
	{
		bool bOffsetPresent = false;
		int32 Offset = 0;
		int32 Limit = DefaultLimit;
		if (!FUnrealMCPUtils::ReadOptionalInt(
				Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, OutError)
			|| !FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("limit"), DefaultLimit, 0, MaxLimit, Limit, OutError))
		{
			return false;
		}
		OutOffset = Offset;
		OutLimit = Limit;
		return true;
	}

void CopySlotLayout(UPanelSlot* SourceSlot, UPanelSlot* DestSlot){
		if (!SourceSlot || !DestSlot || SourceSlot->GetClass() != DestSlot->GetClass())
		{
			return;
		}
		UWidget* Content = DestSlot->Content;
		UPanelWidget* Parent = DestSlot->Parent;
		UEngine::CopyPropertiesForUnrelatedObjects(SourceSlot, DestSlot);
		DestSlot->Content = Content;
		DestSlot->Parent = Parent;
	}

TSharedPtr<FJsonObject> DescribeWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Widget)
		{
			return Json;
		}
		UWidget* Parent = Widget->GetParent();
		FName SlotName = NAME_None;
		UWidget* Host = FUnrealMCPUtils::FindNamedSlotHost(WidgetBlueprint->WidgetTree, Widget, SlotName);
		int32 Index = INDEX_NONE;
		if (Parent)
		{
			if (UPanelWidget* Panel = Cast<UPanelWidget>(Parent))
			{
				Index = Panel->GetChildIndex(Widget);
			}
		}
		const bool bRoot = WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->RootWidget == Widget;
		Json->SetStringField(TEXT("name"), Widget->GetName());
		Json->SetStringField(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("parent"), Parent ? Parent->GetName() : (Host ? Host->GetName() : FString()));
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("slot_class"), Widget->Slot && Widget->Slot->GetClass() ? Widget->Slot->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("slot_name"), SlotName.IsNone() ? FString() : SlotName.ToString());
		Json->SetBoolField(TEXT("is_variable"), Widget->bIsVariable != 0);
		Json->SetBoolField(TEXT("is_root"), bRoot);
		Json->SetBoolField(TEXT("inherited"), false);
		Json->SetStringField(TEXT("owner"), WidgetBlueprint->GetPathName());
		Json->SetBoolField(TEXT("nested"), false);
		Json->SetStringField(TEXT("tree_path"), Widget->GetName());
		Json->SetBoolField(TEXT("locked"), Widget->IsLockedInDesigner());
		Json->SetBoolField(TEXT("hidden"), Widget->bHiddenInDesigner != 0);
		return Json;
	}

BindTarget FindBindTarget(UWidget* Widget, const FString& PropertyName){
		BindTarget Target;
		if (!Widget || PropertyName.IsEmpty())
		{
			return Target;
		}
		if (FDelegateProperty* AttributeDelegate = FindFProperty<FDelegateProperty>(Widget->GetClass(), *(PropertyName + TEXT("Delegate"))))
		{
			Target.Delegate = AttributeDelegate;
			Target.bAttribute = true;
			return Target;
		}
		if (FDelegateProperty* DirectDelegate = FindFProperty<FDelegateProperty>(Widget->GetClass(), *PropertyName))
		{
			Target.Delegate = DirectDelegate;
		}
		return Target;
	}

TSharedPtr<FJsonObject> BindingToJson(UWidgetBlueprint* WidgetBlueprint, const FDelegateEditorBinding& Binding){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("widget"), Binding.ObjectName);
		Json->SetStringField(TEXT("property"), Binding.PropertyName.ToString());
		Json->SetStringField(TEXT("kind"), Binding.Kind == EBindingKind::Function ? TEXT("function") : TEXT("property"));

		FName FunctionName = Binding.FunctionName;
		if (Binding.Kind == EBindingKind::Function && Binding.MemberGuid.IsValid() && WidgetBlueprint->SkeletonGeneratedClass)
		{
			const FName FoundName = WidgetBlueprint->GetFieldNameFromClassByGuid<UFunction>(WidgetBlueprint->SkeletonGeneratedClass, Binding.MemberGuid);
			if (!FoundName.IsNone())
			{
				FunctionName = FoundName;
			}
		}
		Json->SetStringField(TEXT("function"), FunctionName.IsNone() ? FString() : FunctionName.ToString());
		Json->SetStringField(TEXT("source_property"), Binding.SourceProperty.IsNone() ? FString() : Binding.SourceProperty.ToString());
		Json->SetStringField(TEXT("display"), Binding.SourcePath.IsEmpty() ? FString() : Binding.SourcePath.GetDisplayText().ToString());

		TArray<TSharedPtr<FJsonValue>> Segments;
		for (const FEditorPropertyPathSegment& Segment : Binding.SourcePath.Segments)
		{
			const FName MemberName = Segment.GetMemberName();
			if (!MemberName.IsNone())
			{
				Segments.Add(MakeShareable(new FJsonValueString(MemberName.ToString())));
			}
		}
		Json->SetArrayField(TEXT("source_path"), Segments);
		return Json;
	}

void StoreBinding(UWidgetBlueprint* WidgetBlueprint, FDelegateEditorBinding Binding){
		WidgetBlueprint->Bindings.Remove(Binding);
		WidgetBlueprint->Bindings.Add(Binding);
	}

UEdGraph* FindBindingGraph(UWidgetBlueprint* WidgetBlueprint, const FDelegateEditorBinding& Binding){
		if (!WidgetBlueprint)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : WidgetBlueprint->FunctionGraphs)
		{
			if (!Graph)
			{
				continue;
			}
			if (Graph->GetFName() == Binding.FunctionName || (Binding.MemberGuid.IsValid() && Graph->GraphGuid == Binding.MemberGuid))
			{
				return Graph;
			}
		}
		return nullptr;
	}

FUnrealMCPStatus CopyWidgetBindings(
		UWidgetBlueprint* SourceBlueprint,
		UWidgetBlueprint* TargetBlueprint,
		const TMap<UWidget*, UWidget*>& Copied,
		int32& OutCount,
		int32& OutSkipped){
		OutCount = 0;
		OutSkipped = 0;
		if (!SourceBlueprint || !TargetBlueprint)
		{
			return FUnrealMCPStatus::Ok();
		}
		const bool bSameBlueprint = SourceBlueprint == TargetBlueprint;
		for (const FDelegateEditorBinding& Binding : SourceBlueprint->Bindings)
		{
			UWidget* const* NewWidget = nullptr;
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				if (Pair.Key && Pair.Value && Pair.Key->GetName() == Binding.ObjectName)
				{
					NewWidget = &Pair.Value;
					break;
				}
			}
			if (!NewWidget || !*NewWidget)
			{
				continue;
			}

			FDelegateEditorBinding Copy = Binding;
			Copy.ObjectName = (*NewWidget)->GetName();
			if (bSameBlueprint)
			{
				StoreBinding(TargetBlueprint, Copy);
				++OutCount;
				continue;
			}
			if (Binding.Kind == EBindingKind::Property)
			{
				if (!TargetBlueprint->ArePropertyBindingsAllowed())
				{
					++OutSkipped;
					continue;
				}
				Copy.FunctionName = NAME_None;
				Copy.MemberGuid.Invalidate();
				StoreBinding(TargetBlueprint, Copy);
				++OutCount;
				continue;
			}

			UEdGraph* SourceGraph = FindBindingGraph(SourceBlueprint, Binding);
			if (!SourceGraph)
			{
				return FUnrealMCPStatus::Fail(TEXT("CreateBindingFailed"), FString::Printf(TEXT("Binding function '%s' was not found"), *Binding.FunctionName.ToString()));
			}
			const FName UniqueName = FBlueprintEditorUtils::FindUniqueKismetName(TargetBlueprint, SourceGraph->GetName());
			UEdGraph* NewGraph = DuplicateObject<UEdGraph>(SourceGraph, TargetBlueprint, UniqueName);
			if (!NewGraph)
			{
				return FUnrealMCPStatus::Fail(TEXT("CreateBindingFailed"), FString::Printf(TEXT("Failed to copy binding function '%s'"), *SourceGraph->GetName()));
			}
			NewGraph->ClearFlags(RF_Transient);
			NewGraph->SetFlags(RF_Transactional);
			TargetBlueprint->FunctionGraphs.Add(NewGraph);
			Copy.FunctionName = NewGraph->GetFName();
			Copy.MemberGuid = NewGraph->GraphGuid;
			StoreBinding(TargetBlueprint, Copy);
			++OutCount;
		}
		return FUnrealMCPStatus::Ok();
	}

FUnrealMCPStatus BindToFunction(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& PropertyName, UFunction* Function, UEdGraph* FunctionGraph){
		const BindTarget Target = FindBindTarget(Widget, PropertyName);
		if (!Target.Delegate || !Target.Delegate->SignatureFunction)
		{
			return FUnrealMCPStatus::Fail(TEXT("PropertyNotBindable"), FString::Printf(TEXT("Property '%s' on '%s' cannot be bound"), *PropertyName, *Widget->GetName()));
		}
		if (Target.bAttribute && !WidgetBlueprint->ArePropertyBindingsAllowed())
		{
			return FUnrealMCPStatus::Fail(TEXT("BindingsNotAllowed"), TEXT("Property bindings are disabled for this Widget Blueprint"));
		}
		if (!Function || !Function->IsSignatureCompatibleWith(Target.Delegate->SignatureFunction, UFunction::GetDefaultIgnoredSignatureCompatibilityFlags() | CPF_ReturnParm))
		{
			return FUnrealMCPStatus::Fail(TEXT("SignatureMismatch"), FString::Printf(TEXT("Function '%s' does not match the binding signature for '%s'"), Function ? *Function->GetName() : TEXT("(null)"), *PropertyName));
		}
		if (Target.bAttribute && !Function->HasAnyFunctionFlags(FUNC_Const | FUNC_BlueprintPure))
		{
			return FUnrealMCPStatus::Fail(TEXT("FunctionNotPure"), FString::Printf(TEXT("Property '%s' must be bound to a pure function"), *PropertyName));
		}

		FDelegateEditorBinding Binding;
		Binding.ObjectName = Widget->GetName();
		Binding.PropertyName = *PropertyName;
		Binding.FunctionName = Function->GetFName();
		Binding.Kind = EBindingKind::Function;
		UBlueprint::GetGuidFromClassByFieldName<UFunction>(Function->GetOwnerClass(), Function->GetFName(), Binding.MemberGuid);
		if (!Binding.MemberGuid.IsValid() && FunctionGraph)
		{
			Binding.MemberGuid = FunctionGraph->GraphGuid;
		}
		TArray<FFieldVariant> Chain;
		Chain.Add(FFieldVariant(Function));
		Binding.SourcePath = FEditorPropertyPath(Chain);
		StoreBinding(WidgetBlueprint, Binding);
		return FUnrealMCPStatus::Ok();
	}

FUnrealMCPStatus BindToPropertyPath(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& PropertyName, const FString& SourcePath){
		const BindTarget Target = FindBindTarget(Widget, PropertyName);
		if (!Target.Delegate)
		{
			return FUnrealMCPStatus::Fail(TEXT("PropertyNotBindable"), FString::Printf(TEXT("Property '%s' on '%s' cannot be bound"), *PropertyName, *Widget->GetName()));
		}
		if (Target.bAttribute && !WidgetBlueprint->ArePropertyBindingsAllowed())
		{
			return FUnrealMCPStatus::Fail(TEXT("BindingsNotAllowed"), TEXT("Property bindings are disabled for this Widget Blueprint"));
		}

		UClass* CurrentClass = WidgetBlueprint->SkeletonGeneratedClass ? WidgetBlueprint->SkeletonGeneratedClass : WidgetBlueprint->GeneratedClass;
		UStruct* CurrentStruct = CurrentClass;
		if (!CurrentStruct)
		{
			return FUnrealMCPStatus::Fail(TEXT("NotCompiled"), TEXT("Widget Blueprint has no generated class"));
		}

		TArray<FString> Parts;
		SourcePath.ParseIntoArray(Parts, TEXT("."), true);
		if (Parts.Num() == 0)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("source is required"));
		}

		TArray<FFieldVariant> Chain;
		FProperty* LastProperty = nullptr;
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			FProperty* Property = FindFProperty<FProperty>(CurrentStruct, *Parts[Index]);
			if (!Property)
			{
				return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' was not found on '%s'"), *Parts[Index], *CurrentStruct->GetName()));
			}
			if (Index + 1 < Parts.Num() && Property->ArrayDim <= 1 && CastField<FArrayProperty>(Property))
			{
				return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Array property '%s' does not support a nested path"), *Property->GetName()));
			}
			Chain.Add(FFieldVariant(Property));
			LastProperty = Property;
			if (Index + 1 == Parts.Num())
			{
				break;
			}
			if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
			{
				if (!ObjectProperty->PropertyClass)
				{
					return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' has no class"), *Property->GetName()));
				}
				if (ObjectProperty->PropertyClass->IsChildOf(UWidget::StaticClass()))
				{
					return FUnrealMCPStatus::Fail(TEXT("WidgetPathNotAllowed"), FString::Printf(TEXT("Property '%s' is a widget and cannot be used in a binding path"), *Property->GetName()));
				}
				CurrentStruct = ObjectProperty->PropertyClass;
			}
			else if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				CurrentStruct = StructProperty->Struct;
			}
			else
			{
				return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' cannot contain '%s'"), *Property->GetName(), *Parts[Index + 1]));
			}
			if (!CurrentStruct)
			{
				return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' has no nested struct"), *Property->GetName()));
			}
		}

		FEditorPropertyPath Path(Chain);
		FText ValidationError;
		if (!Path.Validate(Target.Delegate, ValidationError))
		{
			return FUnrealMCPStatus::Fail(TEXT("BindingInvalid"), ValidationError.ToString());
		}

		FDelegateEditorBinding Binding;
		Binding.ObjectName = Widget->GetName();
		Binding.PropertyName = *PropertyName;
		Binding.SourceProperty = LastProperty->GetFName();
		Binding.Kind = EBindingKind::Property;
		Binding.SourcePath = Path;
		if (CurrentClass)
		{
			UBlueprint::GetGuidFromClassByFieldName<FProperty>(CurrentClass, LastProperty->GetFName(), Binding.MemberGuid);
		}
		StoreBinding(WidgetBlueprint, Binding);
		return FUnrealMCPStatus::Ok();
	}

const TCHAR* TrackKindName(FProperty* Property){
		if (CastField<FFloatProperty>(Property))
		{
			return TEXT("float");
		}
		if (CastField<FBoolProperty>(Property))
		{
			return TEXT("bool");
		}
		if (CastField<FByteProperty>(Property))
		{
			return TEXT("byte");
		}
		if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			return CastField<FByteProperty>(EnumProperty->GetUnderlyingProperty()) ? TEXT("byte") : nullptr;
		}
		if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (StructProperty->Struct == TBaseStructure<FLinearColor>::Get() || StructProperty->Struct == FSlateColor::StaticStruct())
			{
				return TEXT("color");
			}
			if (StructProperty->Struct == FWidgetTransform::StaticStruct())
			{
				return TEXT("transform");
			}
			if (StructProperty->Struct == TBaseStructure<FMargin>::Get())
			{
				return TEXT("margin");
			}
			if (StructProperty->Struct == TBaseStructure<FVector2D>::Get()
				|| StructProperty->Struct == TBaseStructure<FVector>::Get()
				|| StructProperty->Struct == TBaseStructure<FVector4>::Get())
			{
				return TEXT("vector");
			}
			if (StructProperty->Struct == TBaseStructure<FTransform>::Get())
			{
				return TEXT("transform3d");
			}
		}
		if (CastField<FIntProperty>(Property))
		{
			return TEXT("integer");
		}
		if (CastField<FStrProperty>(Property))
		{
			return TEXT("string");
		}
		if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			if (!ObjectProperty->IsA<FClassProperty>() && ObjectProperty->PropertyClass)
			{
				return TEXT("object");
			}
		}
		return nullptr;
	}

void AppendAnimatableProperties(UObject* Object, bool bSlot, TArray<TSharedPtr<FJsonValue>>& OutProperties){
		if (!Object)
		{
			return;
		}
		for (TFieldIterator<FProperty> It(Object->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (!Property || Property->HasAnyPropertyFlags(CPF_Deprecated | CPF_EditorOnly))
			{
				continue;
			}
			if (!Property->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible))
			{
				continue;
			}
			const TCHAR* Kind = TrackKindName(Property);
			if (!Kind)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("property"), Property->GetName());
			Json->SetStringField(TEXT("type"), Kind);
			Json->SetBoolField(TEXT("slot"), bSlot);
			if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				int32 Channels = 0;
				if (StructProperty->Struct == TBaseStructure<FVector2D>::Get())
				{
					Channels = 2;
				}
				else if (StructProperty->Struct == TBaseStructure<FVector>::Get())
				{
					Channels = 3;
				}
				else if (StructProperty->Struct == TBaseStructure<FVector4>::Get())
				{
					Channels = 4;
				}
				if (Channels > 0)
				{
					Json->SetNumberField(TEXT("channels"), Channels);
				}
			}
			if (FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
			{
				if (ByteProperty->Enum)
				{
					Json->SetStringField(TEXT("enum"), ByteProperty->Enum->GetPathName());
				}
			}
			else if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
			{
				if (EnumProperty->GetEnum())
				{
					Json->SetStringField(TEXT("enum"), EnumProperty->GetEnum()->GetPathName());
				}
			}
			if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
			{
				if (!ObjectProperty->IsA<FClassProperty>() && ObjectProperty->PropertyClass)
				{
					Json->SetStringField(TEXT("object_class"), ObjectProperty->PropertyClass->GetPathName());
				}
			}
			OutProperties.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

void ClearDuplicatedPanelChildren(UPanelWidget* CopyPanel){
		if (!CopyPanel)
		{
			return;
		}
		TArray<UObject*> Inners;
		GetObjectsWithOuter(CopyPanel, Inners, false, RF_NoFlags, EInternalObjectFlags::PendingKill);
		for (UObject* Inner : Inners)
		{
			if (UPanelSlot* Slot = Cast<UPanelSlot>(Inner))
			{
				Slot->Content = nullptr;
			}
		}
		while (CopyPanel->GetChildrenCount() > 0)
		{
			CopyPanel->RemoveChildAt(0);
		}
	}

UWidget* DuplicateSubtree(UWidgetTree* WidgetTree, UWidget* Source, TMap<UWidget*, UWidget*>& Copied, int32& OutCount){
		if (!Source)
		{
			return nullptr;
		}
		if (UWidget** Existing = Copied.Find(Source))
		{
			return *Existing;
		}

		TArray<UWidget*> SourceChildren;
		if (UPanelWidget* SourcePanel = Cast<UPanelWidget>(Source))
		{
			for (int32 Index = 0; Index < SourcePanel->GetChildrenCount(); ++Index)
			{
				SourceChildren.Add(SourcePanel->GetChildAt(Index));
			}
		}
		TArray<TPair<FName, UWidget*>> SourceSlots;
		if (INamedSlotInterface* SourceHost = Cast<INamedSlotInterface>(Source))
		{
			TArray<FName> SlotNames;
			SourceHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				SourceSlots.Emplace(SlotName, SourceHost->GetContentForSlot(SlotName));
			}
		}

		FName CopyName = NAME_None;
		if (Source->GetOuter() != WidgetTree)
		{
			CopyName = Source->GetFName();
			if (UWidget* Existing = WidgetTree->FindWidget(CopyName))
			{
				if (Existing != Source)
				{
					CopyName = MakeUniqueObjectName(WidgetTree, Source->GetClass(), Source->GetFName());
				}
			}
		}
		UWidget* Copy = DuplicateObject<UWidget>(Source, WidgetTree, CopyName);
		if (!Copy)
		{
			return nullptr;
		}
		Copy->ClearFlags(RF_Transient);
		Copy->SetFlags(RF_Transactional);
		Copy->Slot = nullptr;
		Copied.Add(Source, Copy);
		++OutCount;

		ClearDuplicatedPanelChildren(Cast<UPanelWidget>(Copy));
		if (UPanelWidget* CopyPanel = Cast<UPanelWidget>(Copy))
		{
			for (UWidget* Child : SourceChildren)
			{
				if (!Child)
				{
					continue;
				}
				UPanelSlot* SourceSlot = Child->Slot;
				UWidget* ChildCopy = DuplicateSubtree(WidgetTree, Child, Copied, OutCount);
				if (!ChildCopy)
				{
					continue;
				}
				ChildCopy->Slot = nullptr;
				if (UPanelSlot* NewSlot = CopyPanel->AddChild(ChildCopy))
				{
					CopySlotLayout(SourceSlot, NewSlot);
				}
			}
		}
		if (INamedSlotInterface* CopyHost = Cast<INamedSlotInterface>(Copy))
		{
			for (const TPair<FName, UWidget*>& SlotContent : SourceSlots)
			{
				UWidget* ContentCopy = SlotContent.Value ? DuplicateSubtree(WidgetTree, SlotContent.Value, Copied, OutCount) : nullptr;
				if (ContentCopy)
				{
					ContentCopy->Slot = nullptr;
				}
				CopyHost->SetContentForSlot(SlotContent.Key, ContentCopy);
			}
		}
		Copy->SetDisplayLabel(Copy->GetName());
		return Copy;
	}

bool PlaceWidgetInParent(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, UWidget* Parent, UPanelWidget* PanelParent, int32 Index, UWidget* NamedHost, FName NamedSlot){
		UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
		Widget->Slot = nullptr;
		if (PanelParent)
		{
			FUnrealMCPUtils::PrepareTransactional(PanelParent);
			return PanelParent->ReplaceChildAt(Index, Widget);
		}
		if (NamedHost)
		{
			if (INamedSlotInterface* Host = Cast<INamedSlotInterface>(NamedHost))
			{
				FUnrealMCPUtils::PrepareTransactional(NamedHost);
				Host->SetContentForSlot(NamedSlot, Widget);
				return true;
			}
			return false;
		}
		if (Parent == nullptr && WidgetTree->RootWidget)
		{
			FUnrealMCPUtils::PrepareTransactional(WidgetTree);
			WidgetTree->RootWidget = Widget;
			return true;
		}
		return false;
	}

FUnrealMCPStatus MovePanelChildren(UPanelWidget* SourcePanel, UPanelWidget* DestPanel){
		if (!SourcePanel)
		{
			return FUnrealMCPStatus::Ok();
		}
		if (SourcePanel->GetChildrenCount() > 0 && !DestPanel)
		{
			return FUnrealMCPStatus::Fail(TEXT("ChildrenRemain"), FString::Printf(TEXT("Widget '%s' still has children"), *SourcePanel->GetName()));
		}
		if (DestPanel && !DestPanel->CanHaveMultipleChildren() && SourcePanel->GetChildrenCount() > 1)
		{
			return FUnrealMCPStatus::Fail(TEXT("ChildrenRemain"), FString::Printf(TEXT("Replacement panel cannot hold %d children"), SourcePanel->GetChildrenCount()));
		}

		struct FMovedChild
		{
			UWidget* Widget = nullptr;
			UPanelSlot* Snapshot = nullptr;
		};
		TArray<FMovedChild> Children;
		while (SourcePanel->GetChildrenCount() > 0)
		{
			UWidget* Child = SourcePanel->GetChildAt(0);
			FMovedChild Moved;
			Moved.Widget = Child;
			if (Child && Child->Slot)
			{
				Moved.Snapshot = DuplicateObject<UPanelSlot>(Child->Slot, GetTransientPackage());
			}
			SourcePanel->RemoveChildAt(0);
			Children.Add(Moved);
		}
		for (const FMovedChild& Moved : Children)
		{
			if (!Moved.Widget || !DestPanel)
			{
				continue;
			}
			Moved.Widget->Slot = nullptr;
			if (UPanelSlot* NewSlot = DestPanel->AddChild(Moved.Widget))
			{
				CopySlotLayout(Moved.Snapshot, NewSlot);
			}
			FUnrealMCPUtils::ReleaseToTransient(Moved.Snapshot);
		}
		return FUnrealMCPStatus::Ok();
	}

FUnrealMCPStatus MoveNamedSlotContent(UWidget* Source, UWidget* Dest){
		INamedSlotInterface* SourceHost = Cast<INamedSlotInterface>(Source);
		if (!SourceHost)
		{
			return FUnrealMCPStatus::Ok();
		}
		INamedSlotInterface* DestHost = Cast<INamedSlotInterface>(Dest);
		TArray<FName> SlotNames;
		SourceHost->GetSlotNames(SlotNames);
		TArray<FName> DestSlotNames;
		if (DestHost)
		{
			DestHost->GetSlotNames(DestSlotNames);
		}
		for (const FName& SlotName : SlotNames)
		{
			if (!SourceHost->GetContentForSlot(SlotName))
			{
				continue;
			}
			if (!DestHost || !DestSlotNames.Contains(SlotName))
			{
				return FUnrealMCPStatus::Fail(TEXT("SlotContentRemains"), FString::Printf(TEXT("Named slot '%s' still has content"), *SlotName.ToString()));
			}
		}
		for (const FName& SlotName : SlotNames)
		{
			UWidget* Content = SourceHost->GetContentForSlot(SlotName);
			if (!Content)
			{
				continue;
			}
			SourceHost->SetContentForSlot(SlotName, nullptr);
			DestHost->SetContentForSlot(SlotName, Content);
		}
		return FUnrealMCPStatus::Ok();
	}

bool HasNamedSlotContent(UWidget* Widget){
		if (INamedSlotInterface* Host = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			Host->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (Host->GetContentForSlot(SlotName))
				{
					return true;
				}
			}
		}
		return false;
	}

void ApplyPaletteCategory(UWidgetBlueprint* WidgetBlueprint, const FString& Category){
		WidgetBlueprint->PaletteCategory = Category;
		const FText CategoryText = FText::FromString(Category);
		auto ApplyToClass = [&CategoryText](UClass* Class)
		{
			if (!Class)
			{
				return;
			}
			if (UUserWidget* Defaults = Class->GetDefaultObject<UUserWidget>())
			{
				Defaults->Modify();
				Defaults->PaletteCategory = CategoryText;
			}
		};
		ApplyToClass(WidgetBlueprint->GeneratedClass);
		ApplyToClass(WidgetBlueprint->SkeletonGeneratedClass);
	}

FString ReadPaletteCategory(UWidgetBlueprint* WidgetBlueprint){
		FString Category = WidgetBlueprint->PaletteCategory;
		if (UClass* Class = WidgetBlueprint->GeneratedClass)
		{
			if (UUserWidget* Defaults = Class->GetDefaultObject<UUserWidget>())
			{
				const FString FromDefaults = Defaults->PaletteCategory.ToString();
				if (!FromDefaults.IsEmpty())
				{
					Category = FromDefaults;
				}
			}
		}
		return Category;
	}

bool MatchesQuery(const FString& Query, const FString& Name, const FString& ClassPath, const FString& Category){
		if (Query.IsEmpty())
		{
			return true;
		}
		return Name.Contains(Query, ESearchCase::IgnoreCase)
			|| ClassPath.Contains(Query, ESearchCase::IgnoreCase)
			|| Category.Contains(Query, ESearchCase::IgnoreCase);
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListBindings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (!WidgetName.IsEmpty())
	{
		const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
		if (!Lookup.Widget)
		{
			return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
		}
	}

	TArray<const FDelegateEditorBinding*> Listed;
	for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
	{
		if (!WidgetName.IsEmpty() && Binding.ObjectName != WidgetName)
		{
			continue;
		}
		Listed.Add(&Binding);
	}

	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult WidgetPageError;
	if (!_WidgetHandler::ReadWidgetPage(
			Params, 100, 1000, Offset, Limit, WidgetPageError))
	{
		return WidgetPageError;
	}
	const int32 End = Limit > 0 ? FMath::Min(Listed.Num(), Offset + Limit) : Listed.Num();

	TArray<TSharedPtr<FJsonValue>> Bindings;
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Bindings.Add(MakeShareable(new FJsonValueObject(_WidgetHandler::BindingToJson(WidgetBlueprint, *Listed[Index]))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("bindings"), Bindings);
	Payload->SetNumberField(TEXT("total"), Listed.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Bindings.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Listed.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetBinding(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	const FString FunctionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function"));
	const FString SourcePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("source"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (PropertyName.IsEmpty() || FunctionName.IsEmpty() == SourcePath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required, and exactly one of function or source"));
	}

	UFunction* Function = nullptr;
	if (!FunctionName.IsEmpty())
	{
		UClass* SearchClass = WidgetBlueprint->SkeletonGeneratedClass ? WidgetBlueprint->SkeletonGeneratedClass : WidgetBlueprint->GeneratedClass;
		Function = SearchClass ? SearchClass->FindFunctionByName(*FunctionName, EIncludeSuperFlag::IncludeSuper) : nullptr;
		if (!Function)
		{
			TArray<FString> Candidates;
			if (SearchClass)
			{
				for (TFieldIterator<UFunction> It(SearchClass); It; ++It)
				{
					Candidates.AddUnique(It->GetName());
				}
			}
			return FUnrealMCPResult::Error(
				TEXT("FunctionNotFound"),
				FString::Printf(TEXT("Function '%s' was not found"), *FunctionName),
				FUnrealMCPUtils::FunctionNotFoundDetails(
					FunctionName,
					SearchClass ? SearchClass->GetName() : FString(),
					FUnrealMCPUtils::SuggestNameMatches(Candidates, FunctionName, 5)));
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Binding")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		const FUnrealMCPStatus Bound = Function
			? _WidgetHandler::BindToFunction(WidgetBlueprint, Widget, PropertyName, Function, nullptr)
			: _WidgetHandler::BindToPropertyPath(WidgetBlueprint, Widget, PropertyName, SourcePath);
		if (!Bound.bOk)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(Bound.Code, Bound.Message);
		}
		for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			if (Binding.ObjectName == Widget->GetName() && Binding.PropertyName == *PropertyName)
			{
				Payload = _WidgetHandler::BindingToJson(WidgetBlueprint, Binding);
				break;
			}
		}
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleCreateBinding(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("function"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}

	const _WidgetHandler::BindTarget Target = _WidgetHandler::FindBindTarget(Widget, PropertyName);
	if (!Target.Delegate || !Target.Delegate->SignatureFunction)
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotBindable"), FString::Printf(TEXT("Property '%s' on '%s' cannot be bound"), *PropertyName, *Widget->GetName()));
	}
	if (Target.bAttribute && !WidgetBlueprint->ArePropertyBindingsAllowed())
	{
		return FUnrealMCPResult::Error(TEXT("BindingsNotAllowed"), TEXT("Property bindings are disabled for this Widget Blueprint"));
	}

	if (RequestedName.IsEmpty())
	{
		FString Suffix = PropertyName;
		if (Suffix.StartsWith(TEXT("On")))
		{
			Suffix.RemoveFromStart(TEXT("On"));
		}
		if (Suffix.EndsWith(TEXT("Event")))
		{
			Suffix.RemoveFromEnd(TEXT("Event"));
		}
		RequestedName = (Target.bAttribute ? TEXT("Get") : TEXT("On")) + Widget->GetName() + Suffix;
	}
	if (!FName::IsValidXName(RequestedName, INVALID_OBJECTNAME_CHARACTERS))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Function name '%s' contains invalid characters"), *RequestedName));
	}

	TSharedPtr<FJsonObject> Payload;
	FUnrealMCPDirtyGuard Guard(WidgetBlueprint);
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Create Widget Binding")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		UEdGraph* FunctionGraph = FBlueprintEditorUtils::CreateNewGraph(
			WidgetBlueprint,
			FBlueprintEditorUtils::FindUniqueKismetName(WidgetBlueprint, RequestedName),
			UEdGraph::StaticClass(),
			UEdGraphSchema_K2::StaticClass());
		if (!FunctionGraph)
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("CreateBindingFailed"), TEXT("Failed to create a binding function graph"));
		}
		FBlueprintEditorUtils::AddFunctionGraph(WidgetBlueprint, FunctionGraph, true, Target.Delegate->SignatureFunction);
		if (Target.bAttribute)
		{
			if (const UEdGraphSchema_K2* Schema = Cast<UEdGraphSchema_K2>(FunctionGraph->GetSchema()))
			{
				Schema->AddExtraFunctionFlags(FunctionGraph, FUNC_BlueprintPure);
			}
		}

		UClass* SearchClass = WidgetBlueprint->SkeletonGeneratedClass ? WidgetBlueprint->SkeletonGeneratedClass : WidgetBlueprint->GeneratedClass;
		UFunction* Function = SearchClass ? SearchClass->FindFunctionByName(FunctionGraph->GetFName(), EIncludeSuperFlag::IncludeSuper) : nullptr;
		if (!Function)
		{
			FBlueprintEditorUtils::RemoveGraph(WidgetBlueprint, FunctionGraph);
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("CreateBindingFailed"), FString::Printf(TEXT("Binding function '%s' was not created"), *FunctionGraph->GetName()));
		}
		if (Target.bAttribute)
		{
			Function->FunctionFlags |= FUNC_BlueprintPure;
		}
		const FUnrealMCPStatus Bound = _WidgetHandler::BindToFunction(WidgetBlueprint, Widget, PropertyName, Function, FunctionGraph);
		if (!Bound.bOk)
		{
			FBlueprintEditorUtils::RemoveGraph(WidgetBlueprint, FunctionGraph);
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(Bound.Code, Bound.Message);
		}
		if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
		{
			Transaction.Cancel();
			Guard.Restore();
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			if (Binding.ObjectName == Widget->GetName() && Binding.PropertyName == *PropertyName)
			{
				Payload = _WidgetHandler::BindingToJson(WidgetBlueprint, Binding);
				break;
			}
		}
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleClearBinding(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (WidgetName.IsEmpty() || PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name and property are required"));
	}
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}

	const int32 Existing = WidgetBlueprint->Bindings.IndexOfByPredicate([&WidgetName, &PropertyName](const FDelegateEditorBinding& Binding)
	{
		return Binding.ObjectName == WidgetName && Binding.PropertyName == *PropertyName;
	});
	if (Existing == INDEX_NONE)
	{
		TArray<FString> Candidates;
		for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			Candidates.AddUnique(Binding.PropertyName.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("BindingNotFound"),
			FString::Printf(TEXT("Widget '%s' has no binding for '%s'"), *WidgetName, *PropertyName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("binding"),
				PropertyName,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, PropertyName, 5)));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Clear Widget Binding")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FDelegateEditorBinding Binding;
		Binding.ObjectName = WidgetName;
		Binding.PropertyName = *PropertyName;
		WidgetBlueprint->Bindings.Remove(Binding);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("widget"), WidgetName);
	Payload->SetStringField(TEXT("property"), PropertyName);
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListRequired(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	UClass* ParentClass = WidgetBlueprint->ParentClass;
	TArray<TSharedPtr<FJsonValue>> Widgets;
	TArray<TSharedPtr<FJsonValue>> Animations;
	bool bInheritedTree = false;
	UWidgetBlueprint* OwnerBlueprint = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInheritedTree);
	if (ParentClass)
	{
		for (TFieldIterator<FObjectPropertyBase> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FObjectPropertyBase* Property = *It;
			const bool bBindWidget = Property->HasMetaData(TEXT("BindWidget")) || Property->HasMetaData(TEXT("BindWidgetOptional"));
			if (!bBindWidget || !Property->PropertyClass || !Property->PropertyClass->IsChildOf(UWidget::StaticClass()))
			{
				continue;
			}
			const bool bOptional = Property->HasMetaData(TEXT("BindWidgetOptional"))
				|| Property->HasMetaData(TEXT("OptionalWidget"))
				|| Property->GetBoolMetaData(TEXT("OptionalWidget"));
			UWidget* Found = FUnrealMCPUtils::FindWidgetInTree(OwnerBlueprint ? OwnerBlueprint : WidgetBlueprint, Property->GetName());
			const bool bTypeMatch = Found && Found->IsA(Property->PropertyClass);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("index"), Widgets.Num());
			Json->SetStringField(TEXT("name"), Property->GetName());
			Json->SetStringField(TEXT("class"), Property->PropertyClass->GetPathName());
			Json->SetBoolField(TEXT("optional"), bOptional);
			Json->SetStringField(TEXT("actual_class"), Found && Found->GetClass() ? Found->GetClass()->GetPathName() : FString());
			Json->SetStringField(TEXT("status"), bTypeMatch ? TEXT("ok") : (Found ? TEXT("type_mismatch") : TEXT("missing")));
			if (bInheritedTree && Found && OwnerBlueprint)
			{
				Json->SetStringField(TEXT("owner"), OwnerBlueprint->GetPathName());
			}
			Widgets.Add(MakeShareable(new FJsonValueObject(Json)));
		}

		for (TFieldIterator<FObjectPropertyBase> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FObjectPropertyBase* Property = *It;
			const bool bBindAnim = Property->HasMetaData(TEXT("BindWidgetAnim")) || Property->HasMetaData(TEXT("BindWidgetAnimOptional"));
			if (!bBindAnim || !Property->PropertyClass || !Property->PropertyClass->IsChildOf(UWidgetAnimation::StaticClass()))
			{
				continue;
			}
			bool bPresent = false;
			for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
			{
				if (Animation && Animation->GetFName() == Property->GetFName())
				{
					bPresent = true;
					break;
				}
			}
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("index"), Animations.Num());
			Json->SetStringField(TEXT("name"), Property->GetName());
			Json->SetStringField(TEXT("class"), Property->PropertyClass->GetPathName());
			Json->SetBoolField(TEXT("optional"), Property->HasMetaData(TEXT("BindWidgetAnimOptional")));
			Json->SetBoolField(TEXT("is_transient"), Property->HasAnyPropertyFlags(CPF_Transient));
			Json->SetStringField(TEXT("status"), bPresent ? TEXT("ok") : TEXT("missing"));
			Animations.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("parent_class"), ParentClass ? ParentClass->GetPathName() : FString());
	Payload->SetArrayField(TEXT("widgets"), Widgets);
	Payload->SetNumberField(TEXT("widgets_total"), Widgets.Num());
	Payload->SetNumberField(TEXT("widgets_count"), Widgets.Num());
	Payload->SetBoolField(TEXT("widgets_truncated"), false);
	Payload->SetArrayField(TEXT("animations"), Animations);
	Payload->SetNumberField(TEXT("animations_total"), Animations.Num());
	Payload->SetNumberField(TEXT("animations_count"), Animations.Num());
	Payload->SetBoolField(TEXT("animations_truncated"), false);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleWrap(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}

	UClass* WrapperClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!WrapperClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, Error);
	}
	if (!FUnrealMCPUtils::IsInstantiableWidgetClass(WrapperClass, Error) || !WrapperClass->IsChildOf(UPanelWidget::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidWidgetClass"), Error.IsEmpty() ? FString::Printf(TEXT("%s is not a panel class"), *WrapperClass->GetPathName()) : Error);
	}
	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, NewName, NAME_None);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	UPanelWidget* PanelParent = Widget->GetParent();
	const int32 ChildIndex = PanelParent ? PanelParent->GetChildIndex(Widget) : INDEX_NONE;
	FName HostSlot = NAME_None;
	UWidget* NamedHost = PanelParent ? nullptr : FUnrealMCPUtils::FindNamedSlotHost(WidgetBlueprint->WidgetTree, Widget, HostSlot);
	const bool bRoot = WidgetBlueprint->WidgetTree->RootWidget == Widget;
	if (!PanelParent && !NamedHost && !bRoot)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Widget '%s' is not attached to this WidgetTree"), *Widget->GetName()));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Wrap Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		UPanelWidget* Wrapper = WidgetBlueprint->WidgetTree->ConstructWidget<UPanelWidget>(WrapperClass, NewName.IsEmpty() ? NAME_None : FName(*NewName));
		if (!Wrapper)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to construct %s"), *WrapperClass->GetPathName()));
		}
		if (!NewName.IsEmpty())
		{
			Wrapper->SetDisplayLabel(NewName);
		}
		if (!_WidgetHandler::PlaceWidgetInParent(WidgetBlueprint, Wrapper, PanelParent, PanelParent, ChildIndex, NamedHost, HostSlot))
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Wrapper);
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to wrap '%s'"), *Widget->GetName()));
		}
		Widget->Slot = nullptr;
		if (!Wrapper->AddChild(Widget))
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Wrapper);
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), TEXT("Wrapper panel rejected the widget"));
		}
		Payload = _WidgetHandler::DescribeWidget(WidgetBlueprint, Wrapper);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleReplace(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	const FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}

	UClass* ReplacementClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!ReplacementClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ClassName, Error);
	}
	if (!FUnrealMCPUtils::IsInstantiableWidgetClass(ReplacementClass, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidWidgetClass"), Error);
	}

	UPanelWidget* SourcePanel = Cast<UPanelWidget>(Widget);
	UPanelWidget* ReplacementDefaults = ReplacementClass->IsChildOf(UPanelWidget::StaticClass())
		? Cast<UPanelWidget>(ReplacementClass->GetDefaultObject())
		: nullptr;
	const int32 ChildCount = SourcePanel ? SourcePanel->GetChildrenCount() : 0;
	if (ChildCount > 0 && !ReplacementClass->IsChildOf(UPanelWidget::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("ChildrenRemain"), FString::Printf(TEXT("Widget '%s' still has children"), *Widget->GetName()));
	}
	if (ChildCount > 1 && ReplacementDefaults && !ReplacementDefaults->CanHaveMultipleChildren())
	{
		return FUnrealMCPResult::Error(TEXT("ChildrenRemain"), FString::Printf(TEXT("Replacement panel cannot hold %d children"), ChildCount));
	}

	const FString DesiredName = !RequestedName.IsEmpty() ? RequestedName : (Widget->IsGeneratedName() ? FString() : Widget->GetName());
	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, DesiredName, DesiredName == Widget->GetName() ? Widget->GetFName() : NAME_None);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	UPanelWidget* PanelParent = Widget->GetParent();
	const int32 ChildIndex = PanelParent ? PanelParent->GetChildIndex(Widget) : INDEX_NONE;
	FName HostSlot = NAME_None;
	UWidget* NamedHost = PanelParent ? nullptr : FUnrealMCPUtils::FindNamedSlotHost(WidgetBlueprint->WidgetTree, Widget, HostSlot);
	const bool bRoot = WidgetBlueprint->WidgetTree->RootWidget == Widget;
	if (!PanelParent && !NamedHost && !bRoot)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Widget '%s' is not attached to this WidgetTree"), *Widget->GetName()));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Replace Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		UWidget* Replacement = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(ReplacementClass, NAME_None);
		if (!Replacement)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to construct %s"), *ReplacementClass->GetPathName()));
		}
		Replacement->bIsVariable = Widget->bIsVariable;
		const FUnrealMCPStatus Circular = FUnrealMCPUtils::CheckWidgetCircularReference(WidgetBlueprint, Replacement);
		if (!Circular.bOk)
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Replacement);
			return FUnrealMCPResult::Error(Circular.Code, Circular.Message);
		}

		const FUnrealMCPStatus MovedSlots = _WidgetHandler::MoveNamedSlotContent(Widget, Replacement);
		if (!MovedSlots.bOk)
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Replacement);
			return FUnrealMCPResult::Error(MovedSlots.Code, MovedSlots.Message);
		}
		const FUnrealMCPStatus MovedChildren = _WidgetHandler::MovePanelChildren(SourcePanel, Cast<UPanelWidget>(Replacement));
		if (!MovedChildren.bOk)
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Replacement);
			return FUnrealMCPResult::Error(MovedChildren.Code, MovedChildren.Message);
		}
		if (!_WidgetHandler::PlaceWidgetInParent(WidgetBlueprint, Replacement, PanelParent, PanelParent, ChildIndex, NamedHost, HostSlot))
		{
			Transaction.Cancel();
			FUnrealMCPUtils::ReleaseToTransient(Replacement);
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to replace '%s'"), *Widget->GetName()));
		}

		const FName OldName = Widget->GetFName();
		const bool bWasVariable = Widget->bIsVariable != 0;
		Widget->Slot = nullptr;
		FUnrealMCPUtils::ReleaseToTransient(Widget);
		if (!DesiredName.IsEmpty() && Replacement->GetName() != DesiredName)
		{
			if (!Replacement->Rename(*DesiredName, WidgetBlueprint->WidgetTree))
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to name the replacement '%s'"), *DesiredName));
			}
			Replacement->SetDisplayLabel(DesiredName);
		}
		if (OldName != Replacement->GetFName())
		{
			if (bWasVariable)
			{
				FBlueprintEditorUtils::ReplaceVariableReferences(WidgetBlueprint, OldName, Replacement->GetFName());
			}
			for (FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
			{
				if (Binding.ObjectName == OldName.ToString())
				{
					Binding.ObjectName = Replacement->GetName();
				}
			}
			RetargetWidgetAnimations(WidgetBlueprint, OldName, Replacement->GetFName());
		}
		Payload = _WidgetHandler::DescribeWidget(WidgetBlueprint, Replacement);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleReplaceWithChild(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString RequestedSlot = FUnrealMCPUtils::GetStringParam(Params, TEXT("slot"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	UPanelWidget* Panel = Cast<UPanelWidget>(Widget);
	INamedSlotInterface* NamedHost = Cast<INamedSlotInterface>(Widget);
	UWidget* Child = nullptr;
	if (!RequestedSlot.IsEmpty())
	{
		if (!NamedHost)
		{
			return FUnrealMCPResult::Error(TEXT("NotANamedSlot"), FString::Printf(TEXT("Widget '%s' has no named slots"), *Widget->GetName()));
		}
		TArray<FName> SlotNames;
		NamedHost->GetSlotNames(SlotNames);
		if (!SlotNames.Contains(*RequestedSlot))
		{
			TArray<FString> Candidates;
			Candidates.Reserve(SlotNames.Num());
			for (const FName& SlotName : SlotNames)
			{
				Candidates.Add(SlotName.ToString());
			}
			return FUnrealMCPResult::Error(
				TEXT("SlotNotFound"),
				FString::Printf(
					TEXT("Named slot '%s' was not found on '%s'"),
					*RequestedSlot,
					*Widget->GetName()),
				FUnrealMCPUtils::NotFoundDetails(
					TEXT("slot"),
					RequestedSlot,
					FUnrealMCPUtils::SuggestNameMatches(Candidates, RequestedSlot, 5)));
		}
		Child = NamedHost->GetContentForSlot(*RequestedSlot);
		if (!Child)
		{
			return FUnrealMCPResult::Error(TEXT("SlotEmpty"), FString::Printf(TEXT("Named slot '%s' is empty"), *RequestedSlot));
		}
		if (Panel && Panel->GetChildrenCount() > 0)
		{
			return FUnrealMCPResult::Error(TEXT("ChildrenRemain"), FString::Printf(TEXT("Widget '%s' still has panel children"), *Widget->GetName()));
		}
	}
	else if (Panel && Panel->GetChildrenCount() == 1 && !_WidgetHandler::HasNamedSlotContent(Widget))
	{
		Child = Panel->GetChildAt(0);
	}
	else if (!Panel && NamedHost)
	{
		TArray<FName> FilledSlots;
		TArray<FName> SlotNames;
		NamedHost->GetSlotNames(SlotNames);
		for (const FName& SlotName : SlotNames)
		{
			if (NamedHost->GetContentForSlot(SlotName))
			{
				FilledSlots.Add(SlotName);
			}
		}
		if (FilledSlots.Num() != 1)
		{
			return FUnrealMCPResult::Error(TEXT("ChildCount"), TEXT("Pass slot when the widget does not have exactly one filled named slot"));
		}
		Child = NamedHost->GetContentForSlot(FilledSlots[0]);
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("ChildCount"), TEXT("Replace With Child requires a panel with exactly one child, or a single filled named slot"));
	}

	UPanelWidget* PanelParent = Widget->GetParent();
	const int32 ChildIndex = PanelParent ? PanelParent->GetChildIndex(Widget) : INDEX_NONE;
	FName HostSlot = NAME_None;
	UWidget* OuterHost = PanelParent ? nullptr : FUnrealMCPUtils::FindNamedSlotHost(WidgetBlueprint->WidgetTree, Widget, HostSlot);
	const bool bRoot = WidgetBlueprint->WidgetTree->RootWidget == Widget;
	if (!PanelParent && !OuterHost && !bRoot)
	{
		return FUnrealMCPResult::Error(TEXT("RemoveFailed"), FString::Printf(TEXT("Widget '%s' is not attached to this WidgetTree"), *Widget->GetName()));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Replace Widget With Child")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		FUnrealMCPUtils::PrepareTransactional(Child);
		Child->RemoveFromParent();
		if (NamedHost)
		{
			TArray<FName> SlotNames;
			NamedHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (NamedHost->GetContentForSlot(SlotName) == Child)
				{
					NamedHost->SetContentForSlot(SlotName, nullptr);
				}
			}
		}
		if (!_WidgetHandler::PlaceWidgetInParent(WidgetBlueprint, Child, PanelParent, PanelParent, ChildIndex, OuterHost, HostSlot))
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to replace '%s' with its child"), *Widget->GetName()));
		}

		const FName RemovedName = Widget->GetFName();
		const FString RemovedNameString = RemovedName.ToString();
		WidgetBlueprint->Bindings.RemoveAll([&RemovedNameString](const FDelegateEditorBinding& Binding)
		{
			return Binding.ObjectName == RemovedNameString;
		});
		if (FBlueprintEditorUtils::IsVariableUsed(WidgetBlueprint, RemovedName))
		{
			FBlueprintEditorUtils::RemoveVariableNodes(WidgetBlueprint, RemovedName);
		}
		RemoveWidgetFromAnimations(WidgetBlueprint, {RemovedName});
		Widget->Slot = nullptr;
		FUnrealMCPUtils::ReleaseToTransient(Widget);
		Payload = _WidgetHandler::DescribeWidget(WidgetBlueprint, Child);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleDuplicate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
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
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	if (bHasIndex && Index < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("index must be >= 0"));
	}
	const FUnrealMCPStatus NameError = FUnrealMCPUtils::ValidateWidgetName(WidgetBlueprint, NewName, NAME_None);
	if (!NameError.bOk)
	{
		return FUnrealMCPResult::Error(NameError.Code, NameError.Message);
	}

	UWidget* Parent = nullptr;
	bool bInsertAtIndex = bHasIndex;
	int32 InsertIndex = Index;
	FString AttachSlot = SlotName;
	if (!ParentName.IsEmpty())
	{
		const FUnrealMCPWidgetLookup ParentLookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, ParentName);
		if (!ParentLookup.Widget)
		{
			return FUnrealMCPResult::Error(ParentLookup.Code, ParentLookup.Message);
		}
		Parent = ParentLookup.Widget;
	}
	else if (UPanelWidget* SourceParent = Widget->GetParent())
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

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Duplicate Widget")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint->WidgetTree);
		TMap<UWidget*, UWidget*> Copied;
		int32 Count = 0;
		UWidget* Copy = _WidgetHandler::DuplicateSubtree(WidgetBlueprint->WidgetTree, Widget, Copied, Count);
		if (!Copy)
		{
			Transaction.Cancel();
			return FUnrealMCPResult::Error(TEXT("AddWidgetFailed"), FString::Printf(TEXT("Failed to duplicate '%s'"), *Widget->GetName()));
		}
		const FUnrealMCPStatus Circular = FUnrealMCPUtils::CheckWidgetCircularReference(WidgetBlueprint, Copy);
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
		const FUnrealMCPStatus Attached = FUnrealMCPUtils::AttachWidgetToParent(WidgetBlueprint, Copy, Parent, bInsertAtIndex, InsertIndex, AttachSlot);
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
			if (!Copy->Rename(*NewName, WidgetBlueprint->WidgetTree))
			{
				Transaction.Cancel();
				return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to name the duplicate '%s'"), *NewName));
			}
			Copy->SetDisplayLabel(NewName);
		}
		int32 BindingCount = 0;
		int32 BindingsSkipped = 0;
		const FUnrealMCPStatus Bound = _WidgetHandler::CopyWidgetBindings(WidgetBlueprint, WidgetBlueprint, Copied, BindingCount, BindingsSkipped);
		if (!Bound.bOk)
		{
			Transaction.Cancel();
			for (const TPair<UWidget*, UWidget*>& Pair : Copied)
			{
				FUnrealMCPUtils::ReleaseToTransient(Pair.Value);
			}
			return FUnrealMCPResult::Error(Bound.Code, Bound.Message);
		}
		Payload = _WidgetHandler::DescribeWidget(WidgetBlueprint, Copy);
		Payload->SetNumberField(TEXT("count"), Count);
		Payload->SetNumberField(TEXT("binding_count"), BindingCount);
		Payload->SetNumberField(TEXT("bindings_skipped"), BindingsSkipped);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListClasses(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Query = FUnrealMCPUtils::GetStringParam(Params, TEXT("query"));
	int32 Offset = 0;
	int32 Limit = 100;
	if (Params.IsValid() && Params->HasField(TEXT("offset")))
	{
		Offset = FUnrealMCPUtils::GetIntParam(Params, TEXT("offset"), 0);
	}
	if (Params.IsValid() && Params->HasField(TEXT("limit")))
	{
		Limit = FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), 100);
	}
	if (Offset < 0 || Limit < 0 || Limit > 500)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("offset must be >= 0 and limit must be from 0 to 500"));
	}

	struct FPaletteItem
	{
		FString Name;
		FString ClassPath;
		FString Category;
		FString Kind;
	};
	// Native classes and Widget Blueprint assets change rarely; cache the sorted palette for a
	// short window so repeated palette queries do not re-enumerate the Asset Registry.
	static TArray<FPaletteItem> CachedItems;
	static double CachedAt = -1.0;
	static bool bInvalidateHooksInstalled = false;
	if (!bInvalidateHooksInstalled)
	{
		FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
		AssetRegistry.OnAssetAdded().AddLambda([](const FAssetData&) { CachedAt = -1.0; });
		AssetRegistry.OnAssetRemoved().AddLambda([](const FAssetData&) { CachedAt = -1.0; });
		AssetRegistry.OnAssetRenamed().AddLambda(
			[](const FAssetData&, const FString&) { CachedAt = -1.0; });
		bInvalidateHooksInstalled = true;
	}
	const double Now = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 60.0, MaxSeconds, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxClasses = 2000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_classes"), 2000, 1, 20000, MaxClasses, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Deadline = Now + MaxSeconds;
	const bool bCacheHit = CachedItems.Num() > 0 && Now - CachedAt <= 10.0;
	TArray<FPaletteItem> Fresh;
	const TArray<FPaletteItem>* Source = &CachedItems;
	FString Stopped;
	if (!bCacheHit)
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* WidgetClass = *It;
			if (!_WidgetHandler::IsUsablePaletteClass(WidgetClass))
			{
				continue;
			}
			const FString Category = WidgetClass->GetDefaultObject<UWidget>()->GetPaletteCategory().ToString();
			const FString ClassPath = WidgetClass->GetPathName();
			Fresh.Add({WidgetClass->GetName(), ClassPath, Category, TEXT("native")});
			if (FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			if (Fresh.Num() >= MaxClasses)
			{
				Stopped = TEXT("classes");
				break;
			}
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				Stopped = TEXT("cancelled");
				break;
			}
		}

		if (Stopped.IsEmpty())
		{
			FAssetRegistryModule& AssetRegistryModule =
				FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			TArray<FAssetData> Assets;
			AssetRegistryModule.Get().GetAssetsByClass(UWidgetBlueprint::StaticClass()->GetFName(), Assets, true);
			const FString DefaultCategory = UUserWidget::StaticClass()->GetDefaultObject<UUserWidget>()->GetPaletteCategory().ToString();
			for (const FAssetData& Asset : Assets)
			{
				const FString AssetName = Asset.AssetName.ToString();
				if (AssetName.StartsWith(TEXT("SKEL_")) || AssetName.StartsWith(TEXT("REINST_")))
				{
					continue;
				}
				FString Category;
				Asset.GetTagValue(TEXT("PaletteCategory"), Category);
				if (Category.IsEmpty())
				{
					Category = DefaultCategory;
				}
				Fresh.Add({AssetName, Asset.PackageName.ToString(), Category, TEXT("widget_blueprint")});
				if (FPlatformTime::Seconds() > Deadline)
				{
					Stopped = TEXT("time");
					break;
				}
				if (Fresh.Num() >= MaxClasses)
				{
					Stopped = TEXT("classes");
					break;
				}
			}
		}

		Algo::Sort(Fresh, [](const FPaletteItem& Left, const FPaletteItem& Right)
		{
			const int32 CategoryOrder = Left.Category.Compare(Right.Category, ESearchCase::IgnoreCase);
			if (CategoryOrder != 0)
			{
				return CategoryOrder < 0;
			}
			return Left.Name.Compare(Right.Name, ESearchCase::IgnoreCase) < 0;
		});
		if (Stopped.IsEmpty())
		{
			CachedItems = Fresh;
			CachedAt = Now;
			Source = &CachedItems;
		}
		else
		{
			Source = &Fresh;
		}
	}

	TArray<FPaletteItem> Items;
	for (const FPaletteItem& Item : *Source)
	{
		if (_WidgetHandler::MatchesQuery(Query, Item.Name, Item.ClassPath, Item.Category))
		{
			Items.Add(Item);
		}
	}
	if (Items.Num() > MaxClasses)
	{
		Items.SetNum(MaxClasses);
		if (Stopped.IsEmpty())
		{
			Stopped = TEXT("classes");
		}
	}

	TArray<TSharedPtr<FJsonValue>> Classes;
	const int32 End = Limit > 0 ? FMath::Min(Offset + Limit, Items.Num()) : Items.Num();
	for (int32 Index = Offset; Index < End; ++Index)
	{
		const FPaletteItem& Item = Items[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Item.Name);
		Json->SetStringField(TEXT("class"), Item.ClassPath);
		Json->SetStringField(TEXT("category"), Item.Category);
		Json->SetStringField(TEXT("kind"), Item.Kind);
		Classes.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("total"), Items.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Classes.Num());
	Payload->SetBoolField(TEXT("truncated"), Items.Num() > End || !Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetBoolField(TEXT("cached"), bCacheHit);
	Payload->SetNumberField(TEXT("max_classes"), MaxClasses);
	Payload->SetNumberField(TEXT("scanned_classes"), Source ? Source->Num() : 0);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Now) * 1000.0);
	Payload->SetArrayField(TEXT("classes"), Classes);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListTexts(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bIncludeInherited = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_inherited"), false);
	const bool bIncludeEditable =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_editable"), false);
	const bool bIncludeHints =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_hints"), true);
	const bool bIncludeNested =
		FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_nested"), false);
	int32 MaxNesting = 1;
	FUnrealMCPResult NestingError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_nesting"), 1, 1, 8, MaxNesting, NestingError))
	{
		return NestingError;
	}
	TArray<UWidgetBlueprint*> Owners;
	if (bIncludeInherited)
	{
		TSet<FString> Seen;
		UWidgetBlueprint* Scan = WidgetBlueprint;
		while (Scan && !Seen.Contains(Scan->GetPathName()))
		{
			Seen.Add(Scan->GetPathName());
			if (Scan->WidgetTree)
			{
				Owners.Add(Scan);
			}
			Scan = FUnrealMCPUtils::GetParentWidgetBlueprint(Scan);
		}
	}
	else
	{
		bool bInherited = false;
		UWidgetBlueprint* TreeOwner = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInherited);
		Owners.Add(TreeOwner ? TreeOwner : WidgetBlueprint);
	}

	const FString Query = FUnrealMCPUtils::GetStringParam(Params, TEXT("query")).TrimStartAndEnd();
	const FString KeyQuery = FUnrealMCPUtils::GetStringParam(Params, TEXT("key_query")).TrimStartAndEnd();
	const FString NamespaceQuery =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("namespace_query")).TrimStartAndEnd();
	const FString StringTableFilter =
		FUnrealMCPUtils::GetStringParam(Params, TEXT("string_table")).TrimStartAndEnd();
	static const TArray<FString> MatchFields = {TEXT("text"), TEXT("key"), TEXT("namespace")};
	FString MatchField;
	FUnrealMCPResult MatchFieldError;
	if (!FUnrealMCPUtils::ReadEnumParam(
			Params, TEXT("match_field"), MatchFields, TEXT("text"), MatchField, MatchFieldError))
	{
		return MatchFieldError;
	}
	bool bOffsetPresent = false;
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageError)
		|| !FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 0, 0, 2000, Limit, PageError))
	{
		return PageError;
	}

	struct FTextRow
	{
		FString Owner;
		FString Widget;
		FString Class;
		FString Text;
		FString Path;
		FString Namespace;
		FString Key;
		FString StringTable;
		bool bLocalized = false;
		bool bCultureInvariant = false;
		FString TextKind;
		bool bEditable = false;
		bool bPassword = false;
	};
	TArray<FTextRow> Rows;
	auto AddTextRow = [&](UWidgetBlueprint* Owner, UWidget* Widget, const FText& WidgetText,
		const FString& TextKind, bool bEditable, bool bPassword, const FString& PathPrefix)
	{
		const FString Text = WidgetText.ToString();
		const TSharedPtr<FJsonObject> Identity =
			FUnrealMCPUtils::TextIdentityToJson(WidgetText);
		FTextRow Row;
		Row.Owner = Owner ? Owner->GetPathName() : FString();
		Row.Widget = Widget->GetName();
		Row.Class = Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString();
		Row.Text = Text;
		Row.TextKind = TextKind;
		Row.bEditable = bEditable;
		Row.bPassword = bPassword;
		if (Identity.IsValid())
		{
			Identity->TryGetStringField(TEXT("namespace"), Row.Namespace);
			Identity->TryGetStringField(TEXT("key"), Row.Key);
			Identity->TryGetStringField(TEXT("string_table"), Row.StringTable);
			Row.bLocalized = Identity->GetBoolField(TEXT("is_localized"));
			Row.bCultureInvariant =
				Identity->GetBoolField(TEXT("is_culture_invariant"));
		}
		TArray<FString> Parts;
		for (const UWidget* Current = Widget; Current; Current = Current->GetParent())
		{
			Parts.Insert(Current->GetName(), 0);
		}
		const FString RelativePath = FString::Join(Parts, TEXT("/"));
		Row.Path = PathPrefix.IsEmpty()
			? RelativePath
			: PathPrefix + TEXT("/") + RelativePath;
		if (!Query.IsEmpty())
		{
			const FString& Field = MatchField == TEXT("key")
				? Row.Key
				: (MatchField == TEXT("namespace") ? Row.Namespace : Text);
			if (!Field.Contains(Query, ESearchCase::IgnoreCase))
			{
				return;
			}
		}
		if (!KeyQuery.IsEmpty()
			&& !Row.Key.Contains(KeyQuery, ESearchCase::IgnoreCase))
		{
			return;
		}
		if (!NamespaceQuery.IsEmpty()
			&& !Row.Namespace.Contains(NamespaceQuery, ESearchCase::IgnoreCase))
		{
			return;
		}
		if (!StringTableFilter.IsEmpty()
			&& !Row.StringTable.Contains(StringTableFilter, ESearchCase::IgnoreCase))
		{
			return;
		}
		Rows.Add(Row);
	};

	auto CollectWidgetTexts = [&](UWidget* Widget, TArray<FText>& OutTexts,
		TArray<FString>& OutKinds, TArray<bool>& OutEditable, TArray<bool>& OutPassword)
	{
		if (const UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
		{
			OutTexts.Add(TextBlock->GetText());
			OutKinds.Add(TEXT("text"));
			OutEditable.Add(false);
			OutPassword.Add(false);
		}
		else if (const URichTextBlock* RichText = Cast<URichTextBlock>(Widget))
		{
			OutTexts.Add(RichText->GetText());
			OutKinds.Add(TEXT("text"));
			OutEditable.Add(false);
			OutPassword.Add(false);
		}
		else if (bIncludeEditable)
		{
			FText Content;
			FText Hint;
			bool bPassword = false;
			bool bSupported = true;
			if (const UEditableText* EditableText = Cast<UEditableText>(Widget))
			{
				Content = EditableText->GetText();
				Hint = EditableText->HintText;
				bPassword = EditableText->IsPassword;
			}
			else if (const UEditableTextBox* EditableBox = Cast<UEditableTextBox>(Widget))
			{
				Content = EditableBox->GetText();
				Hint = EditableBox->HintText;
				bPassword = EditableBox->IsPassword;
			}
			else if (const UMultiLineEditableTextBox* MultiLineBox =
				Cast<UMultiLineEditableTextBox>(Widget))
			{
				Content = MultiLineBox->GetText();
				Hint = MultiLineBox->GetHintText();
			}
			else if (const UMultiLineEditableText* MultiLineText =
				Cast<UMultiLineEditableText>(Widget))
			{
				Content = MultiLineText->GetText();
				Hint = MultiLineText->GetHintText();
			}
			else
			{
				bSupported = false;
			}
			if (bSupported)
			{
				OutTexts.Add(Content);
				OutKinds.Add(TEXT("text"));
				OutEditable.Add(true);
				OutPassword.Add(bPassword);
				if (bIncludeHints && !Hint.IsEmpty())
				{
					OutTexts.Add(Hint);
					OutKinds.Add(TEXT("hint"));
					OutEditable.Add(true);
					OutPassword.Add(false);
				}
			}
		}
	};

	TFunction<void(UWidgetBlueprint*, UWidget*, int32, const FString&)> VisitTextTree;
	VisitTextTree = [&](UWidgetBlueprint* Owner, UWidget* Widget, int32 Nesting,
		const FString& PathPrefix)
	{
		if (!Widget)
		{
			return;
		}
		TArray<FText> Texts;
		TArray<FString> Kinds;
		TArray<bool> Editables;
		TArray<bool> Passwords;
		CollectWidgetTexts(Widget, Texts, Kinds, Editables, Passwords);
		for (int32 Index = 0; Index < Texts.Num(); ++Index)
		{
			AddTextRow(
				Owner,
				Widget,
				Texts[Index],
				Kinds[Index],
				Editables[Index],
				Passwords[Index],
				PathPrefix);
		}
		if (INamedSlotInterface* NamedSlotHost = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			NamedSlotHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				VisitTextTree(Owner, NamedSlotHost->GetContentForSlot(SlotName), Nesting, PathPrefix);
			}
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				VisitTextTree(Owner, Panel->GetChildAt(Index), Nesting, PathPrefix);
			}
		}
		if (bIncludeNested && Nesting < MaxNesting)
		{
			UUserWidget* Nested = Cast<UUserWidget>(Widget);
			if (Nested && Nested->WidgetTree && Nested->WidgetTree->RootWidget)
			{
				UWidgetBlueprint* NestedBlueprint =
					FUnrealMCPUtils::GetUserWidgetBlueprint(Nested);
				if (NestedBlueprint && NestedBlueprint != Owner)
				{
					const FString NestedPrefix = PathPrefix.IsEmpty()
						? Widget->GetName()
						: PathPrefix + TEXT("/") + Widget->GetName();
					VisitTextTree(
						NestedBlueprint,
						NestedBlueprint->WidgetTree->RootWidget,
						Nesting + 1,
						NestedPrefix);
				}
			}
		}
	};

	for (UWidgetBlueprint* Owner : Owners)
	{
		if (!Owner || !Owner->WidgetTree)
		{
			continue;
		}
		VisitTextTree(Owner, Owner->WidgetTree->RootWidget, 0, FString());
	}
	Algo::Sort(Rows, [](const FTextRow& Left, const FTextRow& Right)
	{
		if (Left.Owner != Right.Owner)
		{
			return Left.Owner < Right.Owner;
		}
		if (Left.Path != Right.Path)
		{
			return Left.Path < Right.Path;
		}
		if (Left.Widget != Right.Widget)
		{
			return Left.Widget < Right.Widget;
		}
		return Left.TextKind < Right.TextKind;
	});

	const int32 Total = Rows.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
	TArray<TSharedPtr<FJsonValue>> Texts;
	Texts.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FTextRow& Row = Rows[Index];
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("widget"), Row.Widget);
		Json->SetStringField(TEXT("class"), Row.Class);
		Json->SetStringField(TEXT("text"), Row.Text);
		Json->SetStringField(TEXT("owner"), Row.Owner);
		Json->SetStringField(TEXT("path"), Row.Path);
		Json->SetStringField(TEXT("namespace"), Row.Namespace);
		Json->SetStringField(TEXT("key"), Row.Key);
		Json->SetStringField(TEXT("string_table"), Row.StringTable);
		Json->SetBoolField(TEXT("is_localized"), Row.bLocalized);
		Json->SetBoolField(TEXT("is_culture_invariant"), Row.bCultureInvariant);
		Json->SetStringField(TEXT("text_kind"), Row.TextKind);
		Json->SetBoolField(TEXT("is_editable"), Row.bEditable);
		Json->SetBoolField(TEXT("is_password"), Row.bPassword);
		Texts.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TArray<TSharedPtr<FJsonValue>> OwnerValues;
	for (UWidgetBlueprint* Owner : Owners)
	{
		if (Owner)
		{
			OwnerValues.Add(MakeShared<FJsonValueString>(Owner->GetPathName()));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(
		TEXT("widget_tree_owner"), Owners.Num() > 0 && Owners[0] ? Owners[0]->GetPathName() : FString());
	Payload->SetArrayField(TEXT("widget_tree_owners"), OwnerValues);
	Payload->SetStringField(TEXT("query"), Query);
	Payload->SetArrayField(TEXT("texts"), Texts);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Texts.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Texts.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleGetCategory(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("category"), _WidgetHandler::ReadPaletteCategory(WidgetBlueprint));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetCategory(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("category")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("category is required"));
	}
	const FString Category = FUnrealMCPUtils::GetStringParam(Params, TEXT("category"));
	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Palette Category")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		_WidgetHandler::ApplyPaletteCategory(WidgetBlueprint, Category);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("category"), Category);
	FUnrealMCPResult Result = FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
	_WidgetHandler::ApplyPaletteCategory(WidgetBlueprint, Category);
	if (Result.bOk && FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true))
	{
		if (!FUnrealMCPUtils::CheckoutAndSave(WidgetBlueprint, true, Error))
		{
			return FUnrealMCPResult::Error(TEXT("SaveFailed"), Error);
		}
	}
	return Result;
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListSlots(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	TArray<TSharedPtr<FJsonValue>> Slots;
	const bool bHost = Cast<INamedSlotInterface>(Widget) != nullptr;
	if (INamedSlotInterface* Host = Cast<INamedSlotInterface>(Widget))
	{
		TArray<FName> SlotNames;
		Host->GetSlotNames(SlotNames);
		for (const FName& SlotName : SlotNames)
		{
			UWidget* Content = Host->GetContentForSlot(SlotName);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("name"), SlotName.ToString());
			Json->SetStringField(TEXT("content"), Content ? Content->GetName() : FString());
			Slots.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), Widget->GetName());
	Payload->SetStringField(TEXT("tree_path"), Lookup.TreePath);
	Payload->SetBoolField(TEXT("inherited"), Lookup.bInherited);
	Payload->SetBoolField(TEXT("nested"), Lookup.bNested);
	Payload->SetStringField(TEXT("owner"), Lookup.Owner ? Lookup.Owner->GetPathName() : WidgetBlueprint->GetPathName());
	Payload->SetBoolField(TEXT("is_named_slot_host"), bHost);
	Payload->SetArrayField(TEXT("slots"), Slots);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("slots"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListAnimatable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}

	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;

	TArray<TSharedPtr<FJsonValue>> Properties;
	_WidgetHandler::AppendAnimatableProperties(Widget, false, Properties);
	_WidgetHandler::AppendAnimatableProperties(Widget->Slot, true, Properties);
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
	Payload->SetBoolField(TEXT("inherited"), Lookup.bInherited);
	Payload->SetBoolField(TEXT("nested"), Lookup.bNested);
	Payload->SetStringField(TEXT("owner"), Lookup.Owner ? Lookup.Owner->GetPathName() : WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("properties"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleAddAnimationEvent(const TSharedPtr<FJsonObject>& Params) const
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
	TArray<UK2Node_WidgetAnimationEvent*> ExistingNodes;
	FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_WidgetAnimationEvent>(WidgetBlueprint, ExistingNodes);
	for (UK2Node_WidgetAnimationEvent* Existing : ExistingNodes)
	{
		if (Existing && Existing->AnimationPropertyName == AnimationPropertyName && Existing->Action == Action && Existing->UserTag == UserTag)
		{
			return FUnrealMCPResult::Error(TEXT("AnimationEventExists"), FString::Printf(TEXT("Animation '%s' already has a %s event"), *Animation->GetName(), *ActionName));
		}
	}

	UEdGraph* Graph = nullptr;
	const FString GraphName = FUnrealMCPUtils::GetStringParam(Params, TEXT("graph"));
	if (GraphName.IsEmpty())
	{
		Graph = WidgetBlueprint->UbergraphPages.Num() > 0 ? WidgetBlueprint->UbergraphPages[0] : nullptr;
	}
	else
	{
		for (UEdGraph* UberGraph : WidgetBlueprint->UbergraphPages)
		{
			if (UberGraph && UberGraph->GetName() == GraphName)
			{
				Graph = UberGraph;
				break;
			}
		}
	}
	if (!Graph)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("GraphNotFound"),
			TEXT("graph"),
			GraphName,
			GraphName.IsEmpty()
				? TEXT("Widget Blueprint has no event graph")
				: FString::Printf(TEXT("Event graph '%s' was not found"), *GraphName),
			FUnrealMCPUtils::BlueprintGraphNames(WidgetBlueprint));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	double X = 0.0;
	double Y = 0.0;
	if (Params.IsValid())
	{
		Params->TryGetNumberField(TEXT("x"), X);
		Params->TryGetNumberField(TEXT("y"), Y);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Add Widget Animation Event")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Graph);
		UK2Node_WidgetAnimationEvent* Event = NewObject<UK2Node_WidgetAnimationEvent>(Graph);
		Event->SourceWidgetBlueprint = WidgetBlueprint;
		Event->AnimationPropertyName = AnimationPropertyName;
		Event->Action = Action;
		Event->UserTag = UserTag;
		Event->bInternalEvent = true;
		Event->NodePosX = FMath::RoundToInt(X);
		Event->NodePosY = FMath::RoundToInt(Y);
		Event->SetFlags(RF_Transactional);
		Graph->AddNode(Event, true, false);
		Event->CreateNewGuid();
		Event->PostPlacedNewNode();
		Event->CustomFunctionName = *FString::Printf(TEXT("WidgetAnimationEvt_%s_%s"), *AnimationPropertyName.ToString(), *Event->GetName());
		Event->AllocateDefaultPins();

		Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("animation"), Animation->GetName());
		Payload->SetStringField(TEXT("action"), ActionName);
		Payload->SetStringField(TEXT("tag"), UserTag.IsNone() ? FString() : UserTag.ToString());
		Payload->SetStringField(TEXT("graph"), Graph->GetName());
		Payload->SetStringField(TEXT("guid"), Event->NodeGuid.ToString());
		Payload->SetStringField(TEXT("function"), Event->CustomFunctionName.ToString());
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleSetDesignerFlags(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree)
	{
		return FUnrealMCPResult::Error(WidgetBlueprint ? TEXT("WidgetTreeMissing") : Code, WidgetBlueprint ? TEXT("Widget Blueprint has no WidgetTree") : Error);
	}
	if (!Params.IsValid() || (!Params->HasField(TEXT("locked")) && !Params->HasField(TEXT("hidden"))))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("locked or hidden is required"));
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, Name);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}
	UWidget* Widget = Lookup.Widget;
	const bool bHasLocked = Params->HasField(TEXT("locked"));
	const bool bHasHidden = Params->HasField(TEXT("hidden"));
	const bool bLocked = FUnrealMCPUtils::GetBoolParam(Params, TEXT("locked"), false);
	const bool bHidden = FUnrealMCPUtils::GetBoolParam(Params, TEXT("hidden"), false);
	if ((!bHasLocked || Widget->IsLockedInDesigner() == bLocked) && (!bHasHidden || (Widget->bHiddenInDesigner != 0) == bHidden))
	{
		TSharedPtr<FJsonObject> Unchanged = _WidgetHandler::DescribeWidget(WidgetBlueprint, Widget);
		Unchanged->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
		return FUnrealMCPResult::Ok(Unchanged);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(WidgetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TSharedPtr<FJsonObject> Payload;
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("UnrealMCP Set Widget Designer Flags")));
		FUnrealMCPUtils::PrepareTransactional(WidgetBlueprint);
		FUnrealMCPUtils::PrepareTransactional(Widget);
		if (bHasLocked)
		{
			Widget->SetLockedInDesigner(bLocked);
		}
		if (bHasHidden)
		{
			Widget->bHiddenInDesigner = bHidden;
		}
		Payload = _WidgetHandler::DescribeWidget(WidgetBlueprint, Widget);
	}
	return FinishWidgetWrite(WidgetBlueprint, Params, Payload, false, false);
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListAnimationEvents(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	FName AnimationPropertyName = NAME_None;
	if (!AnimationName.IsEmpty())
	{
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
		AnimationPropertyName = Animation->GetMovieScene()->GetFName();
	}

	TArray<UK2Node_WidgetAnimationEvent*> Nodes;
	FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_WidgetAnimationEvent>(WidgetBlueprint, Nodes);
	TArray<TSharedPtr<FJsonValue>> Events;
	for (UK2Node_WidgetAnimationEvent* Node : Nodes)
	{
		if (!Node || (!AnimationPropertyName.IsNone() && Node->AnimationPropertyName != AnimationPropertyName))
		{
			continue;
		}
		FString AnimationLabel = Node->AnimationPropertyName.ToString();
		for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
		{
			if (Animation && Animation->GetMovieScene() && Animation->GetMovieScene()->GetFName() == Node->AnimationPropertyName)
			{
				AnimationLabel = Animation->GetName();
				break;
			}
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("animation"), AnimationLabel);
		Json->SetStringField(TEXT("action"), Node->Action == EWidgetAnimationEvent::Finished ? TEXT("finished") : TEXT("started"));
		Json->SetStringField(TEXT("tag"), Node->UserTag.IsNone() ? FString() : Node->UserTag.ToString());
		Json->SetStringField(TEXT("graph"), Node->GetGraph() ? Node->GetGraph()->GetName() : FString());
		Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Json->SetStringField(TEXT("function"), Node->CustomFunctionName.ToString());
		Events.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetArrayField(TEXT("events"), Events);
	Payload->SetNumberField(TEXT("count"), Events.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("events"), Params);
	return FUnrealMCPResult::Ok(Payload);
}
