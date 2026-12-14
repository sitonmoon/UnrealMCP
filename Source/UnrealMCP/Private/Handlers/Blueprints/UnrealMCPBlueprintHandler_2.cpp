#include "Handlers/Blueprints/UnrealMCPBlueprintHandler.h"
#include "Handlers/Blueprints/UnrealMCPBlueprintHandlerShared.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphSchema_K2_Actions.h"
#include "EdGraphUtilities.h"
#include "K2Node_Knot.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/InheritableComponentHandler.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "EdGraphNode_Comment.h"
#include "Engine/TimelineTemplate.h"
#include "K2Node_AddPinInterface.h"
#include "K2Node_AssignDelegate.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeContainer.h"
#include "K2Node_Switch.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "GameFramework/Actor.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Animation/AnimBlueprint.h"
#include "Engine/LevelScriptBlueprint.h"
#include "GameFramework/InputSettings.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_InputAction.h"
#include "K2Node_InputAxisEvent.h"
#include "K2Node_InputKey.h"
#include "K2Node_InputTouch.h"
#include "K2Node_GetSubsystem.h"
#include "ComponentAssetBroker.h"
#include "Components/ChildActorComponent.h"
#include "K2Node_AddComponent.h"
#include "K2Node_SpawnActorFromClass.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SplineComponent.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "WidgetBlueprint.h"
#include "JsonObjectConverter.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/ComponentEditorUtils.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ObjectEditorUtils.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Utils/UnrealMCPUtils.h"

namespace _BlueprintHandler
{
bool ValidateRepNotify(UBlueprint* Blueprint, const FName VarName, FString& OutError){
		const FString FuncName = RepNotifyName(VarName);
		if (UEdGraph* Graph = FindNamedGraph(Blueprint->FunctionGraphs, FuncName))
		{
			if (FunctionGraphHasDataPins(Graph))
			{
				OutError = FString::Printf(TEXT("RepNotify function '%s' must have no parameters or return value"), *FuncName);
				return false;
			}
			return true;
		}
		UClass* Class = Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
		if (Class)
		{
			if (UFunction* Function = Class->FindFunctionByName(*FuncName))
			{
				if (Function->NumParms != 0 || Function->GetReturnProperty() != nullptr)
				{
					OutError = FString::Printf(TEXT("RepNotify function '%s' must have no parameters or return value"), *FuncName);
					return false;
				}
				return true;
			}
		}
		if (FindObject<UEdGraph>(Blueprint, *FuncName) || !FBlueprintEditorUtils::IsGraphNameUnique(Blueprint, *FuncName))
		{
			OutError = FString::Printf(TEXT("Name '%s' is already in use"), *FuncName);
			return false;
		}
		return true;
	}

bool EnsureRepNotify(UBlueprint* Blueprint, const FName VarName, FString& OutError){
		const FString FuncName = RepNotifyName(VarName);
		if (FindNamedGraph(Blueprint->FunctionGraphs, FuncName))
		{
			return true;
		}
		UClass* Class = Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
		if (Class && Class->FindFunctionByName(*FuncName))
		{
			return true;
		}
		UEdGraph* Created = FBlueprintEditorUtils::CreateNewGraph(Blueprint, *FuncName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!Created)
		{
			OutError = FString::Printf(TEXT("Failed to create RepNotify function '%s'"), *FuncName);
			return false;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Created, false, static_cast<UClass*>(nullptr));
		return true;
	}

void SetMemberReplication(UBlueprint* Blueprint, const FName VarName, const FString& Mode){
		uint64* Flags = FBlueprintEditorUtils::GetBlueprintVariablePropertyFlags(Blueprint, VarName);
		if (!Flags)
		{
			return;
		}
		FBPVariableDescription* Variable = FindMemberVariable(Blueprint, VarName);
		if (Mode == TEXT("none"))
		{
			*Flags &= ~CPF_Net;
			*Flags &= ~CPF_RepNotify;
			FBlueprintEditorUtils::SetBlueprintVariableRepNotifyFunc(Blueprint, VarName, NAME_None);
			if (Variable)
			{
				Variable->ReplicationCondition = COND_None;
			}
			return;
		}
		if (Mode == TEXT("replicated"))
		{
			*Flags |= CPF_Net;
			*Flags &= ~CPF_RepNotify;
			FBlueprintEditorUtils::SetBlueprintVariableRepNotifyFunc(Blueprint, VarName, NAME_None);
			return;
		}
		*Flags |= CPF_Net | CPF_RepNotify;
		FBlueprintEditorUtils::SetBlueprintVariableRepNotifyFunc(Blueprint, VarName, *RepNotifyName(VarName));
	}

void CollectImplementedOverrideNames(UBlueprint* Blueprint, TSet<FName>& OutNames){
		if (!Blueprint)
		{
			return;
		}
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (Graph)
			{
				OutNames.Add(Graph->GetFName());
			}
		}
		for (UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			if (!Graph)
			{
				continue;
			}
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (const UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
				{
					OutNames.Add(Event->GetFunctionName());
				}
			}
		}
	}

bool IsOverrideImplemented(UBlueprint* Blueprint, const UFunction* Function, const TSet<FName>& ImplementedNames){
		if (!Function)
		{
			return true;
		}
		if (ImplementedNames.Contains(Function->GetFName()))
		{
			return true;
		}
		const UClass* Owner = Cast<UClass>(Function->GetOuter());
		return Owner && FBlueprintEditorUtils::FindOverrideForFunction(Blueprint, Owner, Function->GetFName()) != nullptr;
	}

bool IsListableOverride(const UFunction* Function, const UClass* HiddenFrom){
		if (!Function || Function->HasMetaData(FBlueprintMetadata::MD_AnimBlueprintFunction))
		{
			return false;
		}
		if (!UEdGraphSchema_K2::CanKismetOverrideFunction(Function))
		{
			return false;
		}
		return !HiddenFrom || !FObjectEditorUtils::IsFunctionHiddenFromClass(Function, HiddenFrom);
	}

void AppendFunctionParms(const UFunction* Function, TArray<TSharedPtr<FJsonValue>>& OutParameters, TArray<TSharedPtr<FJsonValue>>& OutReturns){
		if (!Function)
		{
			return;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		for (TFieldIterator<FProperty> It(Function); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			FProperty* Property = *It;
			if (!Property)
			{
				continue;
			}
			FEdGraphPinType PinType;
			if (!Schema->ConvertPropertyToPinType(Property, PinType))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Param = MakeShared<FJsonObject>();
			Param->SetStringField(TEXT("name"), Property->GetName());
			Param->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(PinType));
			Param->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(PinType));
			Param->SetBoolField(TEXT("is_reference"), PinType.bIsReference);
			if (PinType.ContainerType == EPinContainerType::Map)
			{
				Param->SetStringField(TEXT("value_type"), FUnrealMCPUtils::TerminalTypeToString(PinType.PinValueType));
			}
			if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				OutReturns.Add(MakeShareable(new FJsonValueObject(Param)));
			}
			else
			{
				OutParameters.Add(MakeShareable(new FJsonValueObject(Param)));
			}
		}
	}

TSharedPtr<FJsonObject> DescribeOverride(UBlueprint* Blueprint, const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const UClass* Owner = Function ? Cast<UClass>(Function->GetOuter()) : nullptr;
		const auto Wants = [Fields](const TCHAR* Field) { return !Fields || Fields->Matches(Field); };
		if (Wants(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Function ? Function->GetFName().ToString() : FString());
		}
		if (Wants(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Owner ? Owner->GetPathName() : FString());
		}
		if (Wants(TEXT("category")))
		{
			Json->SetStringField(TEXT("category"), Function ? FObjectEditorUtils::GetCategoryText(Function).ToString() : FString());
		}
		if (Wants(TEXT("as_event")))
		{
			const bool bAsEvent = Function
				&& Blueprint
				&& Blueprint->UbergraphPages.Num() > 0
				&& UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(Function);
			Json->SetBoolField(TEXT("as_event"), bAsEvent);
		}
		if (!Wants(TEXT("parameters")) && !Wants(TEXT("returns")))
		{
			return Json;
		}
		TArray<TSharedPtr<FJsonValue>> Parameters;
		TArray<TSharedPtr<FJsonValue>> Returns;
		AppendFunctionParms(Function, Parameters, Returns);
		if (Wants(TEXT("parameters")))
		{
			Json->SetArrayField(TEXT("parameters"), Parameters);
		}
		if (Wants(TEXT("returns")))
		{
			Json->SetArrayField(TEXT("returns"), Returns);
		}
		return Json;
	}

UClass* OverrideParentClass(UBlueprint* Blueprint){
		if (!Blueprint)
		{
			return nullptr;
		}
		if (Blueprint->SkeletonGeneratedClass)
		{
			return Blueprint->SkeletonGeneratedClass->GetSuperClass();
		}
		return Blueprint->ParentClass;
	}

const UFunction* FindOverrideCandidate(UBlueprint* Blueprint, const FName Name, bool& bOutImplemented){
		bOutImplemented = false;
		if (!Blueprint || Name.IsNone())
		{
			return nullptr;
		}
		TSet<FName> ImplementedNames;
		CollectImplementedOverrideNames(Blueprint, ImplementedNames);
		const UFunction* Available = nullptr;
		UClass* ParentClass = OverrideParentClass(Blueprint);
		if (ParentClass)
		{
			for (TFieldIterator<UFunction> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				const UFunction* Function = *It;
				if (!Function || Function->GetFName() != Name || !IsListableOverride(Function, ParentClass))
				{
					continue;
				}
				if (IsOverrideImplemented(Blueprint, Function, ImplementedNames))
				{
					bOutImplemented = true;
					continue;
				}
				Available = Function;
				break;
			}
		}
		if (Available)
		{
			return Available;
		}
		for (UClass* TempClass = Blueprint->ParentClass; TempClass; TempClass = TempClass->GetSuperClass())
		{
			for (const FImplementedInterface& Interface : TempClass->Interfaces)
			{
				if (!Interface.Class)
				{
					continue;
				}
				for (TFieldIterator<UFunction> It(Interface.Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
				{
					const UFunction* Function = *It;
					if (!Function || Function->GetFName() != Name || !IsListableOverride(Function, nullptr))
					{
						continue;
					}
					if (IsOverrideImplemented(Blueprint, Function, ImplementedNames))
					{
						bOutImplemented = true;
						continue;
					}
					return Function;
				}
			}
		}
		return nullptr;
	}

bool InterfaceFunctionConflicts(UBlueprint* Blueprint, UClass* InterfaceClass){
		if (!Blueprint || !InterfaceClass)
		{
			return false;
		}
		const bool bAnimBlueprint = Blueprint->IsA<UAnimBlueprint>();
		for (TFieldIterator<UFunction> It(InterfaceClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			UFunction* Function = *It;
			if (!Function)
			{
				continue;
			}
			const bool bAnimFunction = bAnimBlueprint && Function->HasMetaData(FBlueprintMetadata::MD_AnimBlueprintFunction);
			const bool bNeedsGraph = (UEdGraphSchema_K2::CanKismetOverrideFunction(Function) && !UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(Function)) || bAnimFunction;
			if (bNeedsGraph && FindObject<UEdGraph>(Blueprint, *Function->GetName()))
			{
				return true;
			}
		}
		return false;
	}

bool ClassImplementsInterface(UClass* Class, UClass* InterfaceClass){
		if (!Class || !InterfaceClass)
		{
			return false;
		}
		for (const FImplementedInterface& Interface : Class->Interfaces)
		{
			if (Interface.Class == InterfaceClass)
			{
				return true;
			}
		}
		return false;
	}

TSharedPtr<FJsonObject> DescribeInterface(const UClass* InterfaceClass, bool bInherited, const TArray<UEdGraph*>* Graphs){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), InterfaceClass ? InterfaceClass->GetName() : FString());
		Json->SetStringField(TEXT("class"), InterfaceClass ? InterfaceClass->GetPathName() : FString());
		Json->SetBoolField(TEXT("inherited"), bInherited);
		TArray<TSharedPtr<FJsonValue>> GraphNames;
		if (Graphs)
		{
			for (UEdGraph* Graph : *Graphs)
			{
				if (Graph)
				{
					GraphNames.Add(MakeShareable(new FJsonValueString(Graph->GetName())));
				}
			}
		}
		Json->SetArrayField(TEXT("functions"), GraphNames);
		return Json;
	}

USCS_Node* FindScsNodeInParents(UBlueprint* Blueprint, const FName Name){
		UBlueprint* ParentBP = Blueprint ? UBlueprint::GetBlueprintFromClass(Blueprint->ParentClass) : nullptr;
		while (ParentBP)
		{
			if (ParentBP->SimpleConstructionScript)
			{
				if (USCS_Node* Node = ParentBP->SimpleConstructionScript->FindSCSNode(Name))
				{
					return Node;
				}
			}
			ParentBP = UBlueprint::GetBlueprintFromClass(ParentBP->ParentClass);
		}
		return nullptr;
	}

UActorComponent* FindNativeComponent(UBlueprint* Blueprint, const FName Name){
		UClass* Class = Blueprint ? Blueprint->ParentClass : nullptr;
		while (Class && Class->ClassGeneratedBy)
		{
			Class = Class->GetSuperClass();
		}
		AActor* CDO = Class ? Cast<AActor>(Class->GetDefaultObject()) : nullptr;
		if (!CDO)
		{
			return nullptr;
		}
		TArray<UActorComponent*> Components;
		CDO->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (Component && Component->GetFName() == Name)
			{
				return Component;
			}
		}
		return nullptr;
	}

bool IsScsDescendant(const USCS_Node* Ancestor, const USCS_Node* Node){
		if (!Ancestor || !Node)
		{
			return false;
		}
		for (USCS_Node* Child : Ancestor->GetChildNodes())
		{
			if (Child == Node || IsScsDescendant(Child, Node))
			{
				return true;
			}
		}
		return false;
	}

bool IsCallableFunction(const UFunction* Function){
		if (!Function || Function->HasAnyFunctionFlags(FUNC_Delegate | FUNC_UbergraphFunction))
		{
			return false;
		}
		if (!Function->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure))
		{
			return false;
		}
		return !Function->HasMetaData(FBlueprintMetadata::MD_BlueprintInternalUseOnly);
	}

FString CallableSpec(const UFunction* Function, bool bSelf){
		if (!Function)
		{
			return FString();
		}
		if (bSelf)
		{
			return FString::Printf(TEXT("self:%s"), *Function->GetName());
		}
		const UClass* Owner = Function->GetOwnerClass();
		const UClass* Authoritative = Owner ? Owner->GetAuthoritativeClass() : nullptr;
		return FString::Printf(TEXT("%s:%s"), Authoritative ? *Authoritative->GetPathName() : TEXT(""), *Function->GetName());
	}

TSharedPtr<FJsonObject> DescribeCallable(UBlueprint* Blueprint, const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const UClass* Owner = Function ? Function->GetOwnerClass() : nullptr;
		const UClass* Authoritative = Owner ? Owner->GetAuthoritativeClass() : nullptr;
		const UClass* SelfClass = Blueprint ? (Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass) : nullptr;
		const UClass* SelfAuthoritative = SelfClass ? SelfClass->GetAuthoritativeClass() : nullptr;
		const bool bSelf = Authoritative && SelfAuthoritative && Authoritative == SelfAuthoritative;
		const auto Wants = [Fields](const TCHAR* Field) { return !Fields || Fields->Matches(Field); };
		if (Wants(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Function ? Function->GetName() : FString());
		}
		if (Wants(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Authoritative ? Authoritative->GetPathName() : FString());
		}
		if (Wants(TEXT("spec")))
		{
			Json->SetStringField(TEXT("spec"), CallableSpec(Function, bSelf));
		}
		if (Wants(TEXT("category")))
		{
			Json->SetStringField(TEXT("category"), Function ? FObjectEditorUtils::GetCategoryText(Function).ToString() : FString());
		}
		if (Wants(TEXT("pure")))
		{
			Json->SetBoolField(TEXT("pure"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintPure));
		}
		if (Wants(TEXT("const")))
		{
			Json->SetBoolField(TEXT("const"), Function && Function->HasAnyFunctionFlags(FUNC_Const));
		}
		if (Wants(TEXT("static")))
		{
			Json->SetBoolField(TEXT("static"), Function && Function->HasAnyFunctionFlags(FUNC_Static));
		}
		if (Wants(TEXT("inherited")))
		{
			Json->SetBoolField(TEXT("inherited"), !bSelf);
		}
		if (!Wants(TEXT("parameters")) && !Wants(TEXT("returns")))
		{
			return Json;
		}
		TArray<TSharedPtr<FJsonValue>> Parameters;
		TArray<TSharedPtr<FJsonValue>> Returns;
		AppendFunctionParms(Function, Parameters, Returns);
		if (Wants(TEXT("parameters")))
		{
			Json->SetArrayField(TEXT("parameters"), Parameters);
		}
		if (Wants(TEXT("returns")))
		{
			Json->SetArrayField(TEXT("returns"), Returns);
		}
		return Json;
	}

bool CanEditDispatchers(const UBlueprint* Blueprint){
		return Blueprint
			&& Blueprint->BlueprintType != BPTYPE_Interface
			&& Blueprint->BlueprintType != BPTYPE_MacroLibrary
			&& Blueprint->BlueprintType != BPTYPE_FunctionLibrary;
	}

FBPVariableDescription* FindDispatcher(UBlueprint* Blueprint, const FName Name){
		FBPVariableDescription* Variable = FindMemberVariable(Blueprint, Name);
		if (!Variable || Variable->VarType.PinCategory != UEdGraphSchema_K2::PC_MCDelegate)
		{
			return nullptr;
		}
		return Variable;
	}

TArray<FString> DispatcherNames(UBlueprint* Blueprint){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
		{
			if (Variable.VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate)
			{
				Names.Add(Variable.VarName.ToString());
			}
		}
		return Names;
	}

TArray<FString> TimelineNames(UBlueprint* Blueprint){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (const UTimelineTemplate* Timeline : Blueprint->Timelines)
		{
			if (Timeline)
			{
				Names.Add(Timeline->GetVariableName().ToString());
			}
		}
		return Names;
	}

TArray<FString> TrackNames(UTimelineTemplate* Timeline){
		TArray<FString> Names;
		if (!Timeline)
		{
			return Names;
		}
		for (const FTTEventTrack& Track : Timeline->EventTracks)
		{
			Names.Add(Track.GetTrackName().ToString());
		}
		for (const FTTFloatTrack& Track : Timeline->FloatTracks)
		{
			Names.Add(Track.GetTrackName().ToString());
		}
		for (const FTTVectorTrack& Track : Timeline->VectorTracks)
		{
			Names.Add(Track.GetTrackName().ToString());
		}
		for (const FTTLinearColorTrack& Track : Timeline->LinearColorTracks)
		{
			Names.Add(Track.GetTrackName().ToString());
		}
		return Names;
	}

TArray<FString> ComponentNames(UBlueprint* Blueprint){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (UBlueprint* Current = Blueprint; Current; Current = UBlueprint::GetBlueprintFromClass(Current->ParentClass))
		{
			if (Current->SimpleConstructionScript)
			{
				for (const USCS_Node* Node : Current->SimpleConstructionScript->GetAllNodes())
				{
					if (Node)
					{
						Names.AddUnique(Node->GetVariableName().ToString());
					}
				}
			}
		}
		UClass* Class = Blueprint->ParentClass;
		while (Class && Class->ClassGeneratedBy)
		{
			Class = Class->GetSuperClass();
		}
		if (const AActor* CDO = Class ? Cast<AActor>(Class->GetDefaultObject()) : nullptr)
		{
			TArray<UActorComponent*> Components;
			CDO->GetComponents(Components);
			for (const UActorComponent* Component : Components)
			{
				if (Component)
				{
					Names.AddUnique(Component->GetFName().ToString());
				}
			}
		}
		return Names;
	}

TSharedPtr<FJsonObject> DescribeDispatcher(UBlueprint* Blueprint, const FBPVariableDescription& Variable){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Variable.VarName.ToString());
		UEdGraph* Graph = FBlueprintEditorUtils::GetDelegateSignatureGraphByName(Blueprint, Variable.VarName);
		TArray<TSharedPtr<FJsonValue>> Parameters;
		AppendDataPins(FindGraphEntry(Graph), EGPD_Output, Parameters);
		Json->SetArrayField(TEXT("parameters"), Parameters);
		return Json;
	}

void RemoveDispatcherNodes(UBlueprint* Blueprint, const FName Name){
		TArray<UK2Node_BaseMCDelegate*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_BaseMCDelegate>(Blueprint, Nodes);
		for (UK2Node_BaseMCDelegate* Node : Nodes)
		{
			if (Node && Node->GetPropertyName() == Name)
			{
				FBlueprintEditorUtils::RemoveNode(Blueprint, Node, true);
			}
		}
	}

UClass* ComponentClassFromNode(const USCS_Node* Node){
		if (!Node)
		{
			return nullptr;
		}
		if (Node->ComponentClass)
		{
			return Node->ComponentClass;
		}
		return Node->ComponentTemplate ? Node->ComponentTemplate->GetClass() : nullptr;
	}

void CollectComponentClasses(UBlueprint* Blueprint, TMap<FName, UClass*>& OutClasses){
		if (!Blueprint)
		{
			return;
		}
		UBlueprint* Current = Blueprint;
		while (Current)
		{
			if (Current->SimpleConstructionScript)
			{
				for (USCS_Node* Node : Current->SimpleConstructionScript->GetAllNodes())
				{
					if (!Node)
					{
						continue;
					}
					const FName Name = Node->GetVariableName();
					if (!OutClasses.Contains(Name))
					{
						if (UClass* Class = ComponentClassFromNode(Node))
						{
							OutClasses.Add(Name, Class);
						}
					}
				}
			}
			Current = UBlueprint::GetBlueprintFromClass(Current->ParentClass);
		}

		UClass* NativeClass = Blueprint->ParentClass;
		while (NativeClass && NativeClass->ClassGeneratedBy)
		{
			NativeClass = NativeClass->GetSuperClass();
		}
		AActor* NativeCDO = NativeClass ? Cast<AActor>(NativeClass->GetDefaultObject()) : nullptr;
		if (!NativeCDO)
		{
			return;
		}
		TArray<UActorComponent*> Components;
		NativeCDO->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (Component && !OutClasses.Contains(Component->GetFName()))
			{
				OutClasses.Add(Component->GetFName(), Component->GetClass());
			}
		}
	}

FObjectProperty* FindComponentProperty(UBlueprint* Blueprint, const FName Name){
		if (!Blueprint || Name.IsNone())
		{
			return nullptr;
		}
		UClass* Classes[] = {Blueprint->SkeletonGeneratedClass, Blueprint->GeneratedClass};
		for (UClass* Class : Classes)
		{
			if (FObjectProperty* Property = Class ? FindFProperty<FObjectProperty>(Class, Name) : nullptr)
			{
				return Property;
			}
		}
		return nullptr;
	}

FString LengthModeToString(ETimelineLengthMode Mode){
		return Mode == TL_TimelineLength ? TEXT("timeline") : TEXT("last_keyframe");
	}

bool ParseLengthMode(const FString& Text, ETimelineLengthMode& OutMode, FString& OutError){
		const FString Lower = Text.ToLower();
		if (Lower == TEXT("timeline"))
		{
			OutMode = TL_TimelineLength;
			return true;
		}
		if (Lower == TEXT("last_keyframe"))
		{
			OutMode = TL_LastKeyFrame;
			return true;
		}
		OutError = TEXT("length_mode must be timeline or last_keyframe");
		return false;
	}

FString InterpToString(ERichCurveInterpMode Mode){
		switch (Mode)
		{
		case RCIM_Constant: return TEXT("constant");
		case RCIM_Cubic: return TEXT("cubic");
		default: return TEXT("linear");
		}
	}

bool ParseInterp(const FString& Text, ERichCurveInterpMode& OutMode, FString& OutError){
		const FString Lower = Text.ToLower();
		if (Lower.IsEmpty() || Lower == TEXT("linear"))
		{
			OutMode = RCIM_Linear;
			return true;
		}
		if (Lower == TEXT("constant"))
		{
			OutMode = RCIM_Constant;
			return true;
		}
		if (Lower == TEXT("cubic"))
		{
			OutMode = RCIM_Cubic;
			return true;
		}
		OutError = TEXT("interp must be constant, linear, or cubic");
		return false;
	}

bool ReadCurveKeys(const TSharedPtr<FJsonObject>& Params, const TArray<TSharedPtr<FJsonValue>>*& OutKeys, bool& bPresent, FString& OutError){
		bPresent = Params.IsValid() && Params->HasField(TEXT("keys"));
		OutKeys = nullptr;
		if (!bPresent)
		{
			return true;
		}
		if (!Params->TryGetArrayField(TEXT("keys"), OutKeys) || !OutKeys)
		{
			OutError = TEXT("keys must be an array");
			return false;
		}
		return true;
	}

bool ApplyFloatKeys(FRichCurve& Curve, const TArray<TSharedPtr<FJsonValue>>& Keys, const TCHAR* ValueField, FString& OutError){
		Curve.Reset();
		for (const TSharedPtr<FJsonValue>& Value : Keys)
		{
			const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
			{
				OutError = TEXT("keys entries must be objects");
				return false;
			}
			double Time = 0.0;
			if (!(*ObjectPtr)->TryGetNumberField(TEXT("time"), Time))
			{
				OutError = TEXT("key time is required");
				return false;
			}
			double KeyValue = 0.0;
			(*ObjectPtr)->TryGetNumberField(ValueField, KeyValue);
			FString InterpText;
			(*ObjectPtr)->TryGetStringField(TEXT("interp"), InterpText);
			ERichCurveInterpMode Interp = RCIM_Linear;
			if (!ParseInterp(InterpText, Interp, OutError))
			{
				return false;
			}
			const FKeyHandle Handle = Curve.AddKey(static_cast<float>(Time), static_cast<float>(KeyValue));
			Curve.SetKeyInterpMode(Handle, Interp);
		}
		return true;
	}

TArray<TSharedPtr<FJsonValue>> DescribeFloatKeys(const FRichCurve& Curve, const TCHAR* ValueField){
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (auto It = Curve.GetKeyIterator(); It; ++It)
		{
			TSharedPtr<FJsonObject> Key = MakeShared<FJsonObject>();
			Key->SetNumberField(TEXT("time"), It->Time);
			Key->SetNumberField(ValueField, It->Value);
			Key->SetStringField(TEXT("interp"), InterpToString(It->InterpMode));
			Keys.Add(MakeShareable(new FJsonValueObject(Key)));
		}
		return Keys;
	}

int32 FindTrackType(const FString& TypeName, FTTTrackBase::ETrackType& OutType){
		const FString Lower = TypeName.ToLower();
		if (Lower == TEXT("event"))
		{
			OutType = FTTTrackBase::TT_Event;
			return 1;
		}
		if (Lower == TEXT("float"))
		{
			OutType = FTTTrackBase::TT_FloatInterp;
			return 1;
		}
		if (Lower == TEXT("vector"))
		{
			OutType = FTTTrackBase::TT_VectorInterp;
			return 1;
		}
		if (Lower == TEXT("linear_color"))
		{
			OutType = FTTTrackBase::TT_LinearColorInterp;
			return 1;
		}
		return 0;
	}

FString TrackTypeToString(FTTTrackBase::ETrackType Type){
		switch (Type)
		{
		case FTTTrackBase::TT_Event: return TEXT("event");
		case FTTTrackBase::TT_FloatInterp: return TEXT("float");
		case FTTTrackBase::TT_VectorInterp: return TEXT("vector");
		case FTTTrackBase::TT_LinearColorInterp: return TEXT("linear_color");
		default: return TEXT("");
		}
	}

bool FindTimelineTrack(UTimelineTemplate* Timeline, const FName Name, TimelineTrackRef& OutTrack){
		if (!Timeline || Name.IsNone())
		{
			return false;
		}
		auto Match = [&](FTTTrackBase::ETrackType Type, int32 Index, FTTTrackBase& Track) -> bool
		{
			if (Track.GetTrackName() != Name)
			{
				return false;
			}
			OutTrack.Type = Type;
			OutTrack.Index = Index;
			OutTrack.Track = &Track;
			OutTrack.DisplayIndex = INDEX_NONE;
			for (int32 DisplayIndex = 0; DisplayIndex < Timeline->GetNumDisplayTracks(); ++DisplayIndex)
			{
				const FTTTrackId Id = Timeline->GetDisplayTrackId(DisplayIndex);
				if (Id.TrackType == static_cast<int32>(Type) && Id.TrackIndex == Index)
				{
					OutTrack.DisplayIndex = DisplayIndex;
					break;
				}
			}
			return true;
		};
		for (int32 Index = 0; Index < Timeline->EventTracks.Num(); ++Index)
		{
			if (Match(FTTTrackBase::TT_Event, Index, Timeline->EventTracks[Index]))
			{
				return true;
			}
		}
		for (int32 Index = 0; Index < Timeline->FloatTracks.Num(); ++Index)
		{
			if (Match(FTTTrackBase::TT_FloatInterp, Index, Timeline->FloatTracks[Index]))
			{
				return true;
			}
		}
		for (int32 Index = 0; Index < Timeline->VectorTracks.Num(); ++Index)
		{
			if (Match(FTTTrackBase::TT_VectorInterp, Index, Timeline->VectorTracks[Index]))
			{
				return true;
			}
		}
		for (int32 Index = 0; Index < Timeline->LinearColorTracks.Num(); ++Index)
		{
			if (Match(FTTTrackBase::TT_LinearColorInterp, Index, Timeline->LinearColorTracks[Index]))
			{
				return true;
			}
		}
		return false;
	}

UCurveBase* GetTrackCurve(UTimelineTemplate* Timeline, const TimelineTrackRef& TrackRef){
		if (!Timeline || TrackRef.Index == INDEX_NONE)
		{
			return nullptr;
		}
		if (TrackRef.Type == FTTTrackBase::TT_Event)
		{
			return Timeline->EventTracks[TrackRef.Index].CurveKeys;
		}
		if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			return Timeline->FloatTracks[TrackRef.Index].CurveFloat;
		}
		if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			return Timeline->VectorTracks[TrackRef.Index].CurveVector;
		}
		return Timeline->LinearColorTracks[TrackRef.Index].CurveLinearColor;
	}

void AssignTrackCurve(UTimelineTemplate* Timeline, TimelineTrackRef& TrackRef, UCurveBase* Curve, bool bExternal){
		if (!Timeline || !TrackRef.Track)
		{
			return;
		}
		TrackRef.Track->bIsExternalCurve = bExternal;
		if (TrackRef.Type == FTTTrackBase::TT_Event)
		{
			Timeline->EventTracks[TrackRef.Index].CurveKeys = Cast<UCurveFloat>(Curve);
		}
		else if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			Timeline->FloatTracks[TrackRef.Index].CurveFloat = Cast<UCurveFloat>(Curve);
		}
		else if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			Timeline->VectorTracks[TrackRef.Index].CurveVector = Cast<UCurveVector>(Curve);
		}
		else
		{
			Timeline->LinearColorTracks[TrackRef.Index].CurveLinearColor = Cast<UCurveLinearColor>(Curve);
		}
	}

bool LoadTrackCurve(const FString& Path, FTTTrackBase::ETrackType Type, UCurveBase*& OutCurve, FString& OutCode, FString& OutError){
		OutCurve = nullptr;
		UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Asset)
		{
			OutCode = TEXT("AssetNotFound");
			return false;
		}
		const bool bFloat = Type == FTTTrackBase::TT_Event || Type == FTTTrackBase::TT_FloatInterp;
		const UClass* Expected = bFloat ? UCurveFloat::StaticClass() : (Type == FTTTrackBase::TT_VectorInterp ? UCurveVector::StaticClass() : UCurveLinearColor::StaticClass());
		if (!Asset->IsA(Expected))
		{
			OutCode = TEXT("CurveTypeMismatch");
			OutError = FString::Printf(TEXT("Curve '%s' is not a %s"), *Path, *Expected->GetName());
			return false;
		}
		OutCurve = Cast<UCurveBase>(Asset);
		return OutCurve != nullptr;
	}

bool CopyTrackToInternalCurve(UClass* OwnerClass, UTimelineTemplate* Timeline, TimelineTrackRef& TrackRef, FString& OutError){
		if (!TrackRef.Track || !TrackRef.Track->bIsExternalCurve)
		{
			return true;
		}
		if (!OwnerClass)
		{
			OutError = TEXT("Blueprint has no generated class; compile it first");
			return false;
		}
		UCurveBase* Source = GetTrackCurve(Timeline, TrackRef);
		if (TrackRef.Type == FTTTrackBase::TT_Event || TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			UCurveFloat* Dest = NewObject<UCurveFloat>(OwnerClass, NAME_None, RF_Public);
			if (const UCurveFloat* Src = Cast<UCurveFloat>(Source))
			{
				Dest->FloatCurve = Src->FloatCurve;
			}
			if (TrackRef.Type == FTTTrackBase::TT_Event)
			{
				Dest->bIsEventCurve = true;
			}
			AssignTrackCurve(Timeline, TrackRef, Dest, false);
			return true;
		}
		if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			UCurveVector* Dest = NewObject<UCurveVector>(OwnerClass, NAME_None, RF_Public);
			if (const UCurveVector* Src = Cast<UCurveVector>(Source))
			{
				for (int32 Channel = 0; Channel < 3; ++Channel)
				{
					Dest->FloatCurves[Channel] = Src->FloatCurves[Channel];
				}
			}
			AssignTrackCurve(Timeline, TrackRef, Dest, false);
			return true;
		}
		UCurveLinearColor* Dest = NewObject<UCurveLinearColor>(OwnerClass, NAME_None, RF_Public);
		if (const UCurveLinearColor* Src = Cast<UCurveLinearColor>(Source))
		{
			for (int32 Channel = 0; Channel < 4; ++Channel)
			{
				Dest->FloatCurves[Channel] = Src->FloatCurves[Channel];
			}
		}
		AssignTrackCurve(Timeline, TrackRef, Dest, false);
		return true;
	}

TSharedPtr<FJsonObject> DescribeTimelineTrack(const TimelineTrackRef& TrackRef, UTimelineTemplate* Timeline){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), TrackRef.Track ? TrackRef.Track->GetTrackName().ToString() : FString());
		Json->SetStringField(TEXT("type"), TrackTypeToString(TrackRef.Type));
		Json->SetBoolField(TEXT("external"), TrackRef.Track && TrackRef.Track->bIsExternalCurve);
		if (TrackRef.Track && TrackRef.Track->bIsExternalCurve)
		{
			const UCurveBase* Curve = GetTrackCurve(Timeline, TrackRef);
			Json->SetStringField(TEXT("curve"), Curve ? Curve->GetPathName() : FString());
		}
		TArray<TSharedPtr<FJsonValue>> Keys;
		if (TrackRef.Type == FTTTrackBase::TT_Event)
		{
			const FTTEventTrack& Track = Timeline->EventTracks[TrackRef.Index];
			if (Track.CurveKeys && !Track.bIsExternalCurve)
			{
				Keys = DescribeFloatKeys(Track.CurveKeys->FloatCurve, TEXT("value"));
			}
		}
		else if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			const FTTFloatTrack& Track = Timeline->FloatTracks[TrackRef.Index];
			if (Track.CurveFloat && !Track.bIsExternalCurve)
			{
				Keys = DescribeFloatKeys(Track.CurveFloat->FloatCurve, TEXT("value"));
			}
		}
		else if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			const FTTVectorTrack& Track = Timeline->VectorTracks[TrackRef.Index];
			if (Track.CurveVector && !Track.bIsExternalCurve)
			{
				const FRichCurve& Curve = Track.CurveVector->FloatCurves[0];
				for (auto It = Curve.GetKeyIterator(); It; ++It)
				{
					const FVector Value = Track.CurveVector->GetVectorValue(It->Time);
					TSharedPtr<FJsonObject> Key = MakeShared<FJsonObject>();
					Key->SetNumberField(TEXT("time"), It->Time);
					Key->SetNumberField(TEXT("x"), Value.X);
					Key->SetNumberField(TEXT("y"), Value.Y);
					Key->SetNumberField(TEXT("z"), Value.Z);
					Key->SetStringField(TEXT("interp"), InterpToString(It->InterpMode));
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (TrackRef.Type == FTTTrackBase::TT_LinearColorInterp)
		{
			const FTTLinearColorTrack& Track = Timeline->LinearColorTracks[TrackRef.Index];
			if (Track.CurveLinearColor && !Track.bIsExternalCurve)
			{
				const FRichCurve& Curve = Track.CurveLinearColor->FloatCurves[0];
				for (auto It = Curve.GetKeyIterator(); It; ++It)
				{
					const FLinearColor Value = Track.CurveLinearColor->GetLinearColorValue(It->Time);
					TSharedPtr<FJsonObject> Key = MakeShared<FJsonObject>();
					Key->SetNumberField(TEXT("time"), It->Time);
					Key->SetNumberField(TEXT("r"), Value.R);
					Key->SetNumberField(TEXT("g"), Value.G);
					Key->SetNumberField(TEXT("b"), Value.B);
					Key->SetNumberField(TEXT("a"), Value.A);
					Key->SetStringField(TEXT("interp"), InterpToString(It->InterpMode));
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		Json->SetArrayField(TEXT("keys"), Keys);
		return Json;
	}

TSharedPtr<FJsonObject> DescribeTimeline(UBlueprint* Blueprint, UTimelineTemplate* Timeline){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Timeline)
		{
			return Json;
		}
		Json->SetStringField(TEXT("name"), Timeline->GetVariableName().ToString());
		Json->SetNumberField(TEXT("length"), Timeline->TimelineLength);
		Json->SetStringField(TEXT("length_mode"), LengthModeToString(Timeline->LengthMode));
		Json->SetBoolField(TEXT("auto_play"), Timeline->bAutoPlay != 0);
		Json->SetBoolField(TEXT("loop"), Timeline->bLoop != 0);
		Json->SetBoolField(TEXT("replicated"), Timeline->bReplicated != 0);
		Json->SetBoolField(TEXT("ignore_time_dilation"), Timeline->bIgnoreTimeDilation != 0);
		UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline);
		Json->SetStringField(TEXT("node"), Node ? Node->NodeGuid.ToString() : FString());
		TArray<TSharedPtr<FJsonValue>> Tracks;
		auto Append = [&](FTTTrackBase::ETrackType Type, int32 Index, FTTTrackBase& Track)
		{
			TimelineTrackRef Ref;
			Ref.Type = Type;
			Ref.Index = Index;
			Ref.Track = &Track;
			Tracks.Add(MakeShareable(new FJsonValueObject(DescribeTimelineTrack(Ref, Timeline))));
		};
		for (int32 Index = 0; Index < Timeline->EventTracks.Num(); ++Index)
		{
			Append(FTTTrackBase::TT_Event, Index, Timeline->EventTracks[Index]);
		}
		for (int32 Index = 0; Index < Timeline->FloatTracks.Num(); ++Index)
		{
			Append(FTTTrackBase::TT_FloatInterp, Index, Timeline->FloatTracks[Index]);
		}
		for (int32 Index = 0; Index < Timeline->VectorTracks.Num(); ++Index)
		{
			Append(FTTTrackBase::TT_VectorInterp, Index, Timeline->VectorTracks[Index]);
		}
		for (int32 Index = 0; Index < Timeline->LinearColorTracks.Num(); ++Index)
		{
			Append(FTTTrackBase::TT_LinearColorInterp, Index, Timeline->LinearColorTracks[Index]);
		}
		Json->SetArrayField(TEXT("tracks"), Tracks);
		return Json;
	}

bool ApplyTrackKeys(UTimelineTemplate* Timeline, const TimelineTrackRef& TrackRef, const TArray<TSharedPtr<FJsonValue>>& Keys, FString& OutError){
		if (!TrackRef.Track || TrackRef.Track->bIsExternalCurve)
		{
			OutError = TEXT("External curves cannot be edited");
			return false;
		}
		if (TrackRef.Type == FTTTrackBase::TT_Event)
		{
			FTTEventTrack& Track = Timeline->EventTracks[TrackRef.Index];
			return Track.CurveKeys && ApplyFloatKeys(Track.CurveKeys->FloatCurve, Keys, TEXT("value"), OutError);
		}
		if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			FTTFloatTrack& Track = Timeline->FloatTracks[TrackRef.Index];
			return Track.CurveFloat && ApplyFloatKeys(Track.CurveFloat->FloatCurve, Keys, TEXT("value"), OutError);
		}
		if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			FTTVectorTrack& Track = Timeline->VectorTracks[TrackRef.Index];
			if (!Track.CurveVector)
			{
				OutError = TEXT("Track has no curve");
				return false;
			}
			const TCHAR* Fields[] = {TEXT("x"), TEXT("y"), TEXT("z")};
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				if (!ApplyFloatKeys(Track.CurveVector->FloatCurves[Channel], Keys, Fields[Channel], OutError))
				{
					return false;
				}
			}
			return true;
		}
		FTTLinearColorTrack& Track = Timeline->LinearColorTracks[TrackRef.Index];
		if (!Track.CurveLinearColor)
		{
			OutError = TEXT("Track has no curve");
			return false;
		}
		const TCHAR* Fields[] = {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")};
		for (int32 Channel = 0; Channel < 4; ++Channel)
		{
			if (!ApplyFloatKeys(Track.CurveLinearColor->FloatCurves[Channel], Keys, Fields[Channel], OutError))
			{
				return false;
			}
		}
		return true;
	}

bool ReadCommentColor(const TSharedPtr<FJsonObject>& Params, bool& bPresent, FLinearColor& OutColor, FString& OutError){
		bPresent = Params.IsValid() && Params->HasField(TEXT("color"));
		if (!bPresent)
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (!Params->TryGetObjectField(TEXT("color"), Color) || !Color || !Color->IsValid())
		{
			OutError = TEXT("color must be an object with r, g, b, and a");
			return false;
		}
		double R = 1.0;
		double G = 1.0;
		double B = 1.0;
		double A = 1.0;
		(*Color)->TryGetNumberField(TEXT("r"), R);
		(*Color)->TryGetNumberField(TEXT("g"), G);
		(*Color)->TryGetNumberField(TEXT("b"), B);
		(*Color)->TryGetNumberField(TEXT("a"), A);
		OutColor = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		return true;
	}

bool IsReadOnlyMethod(const FString& Method){
		return Method == TEXT("find_nodes")
			|| Method == TEXT("find_node_references")
			|| Method == TEXT("trace_flow")
			|| Method == TEXT("open_function")
			|| Method == TEXT("compile")
			|| Method == TEXT("delete")
			|| Method.StartsWith(TEXT("get_"))
			|| Method.StartsWith(TEXT("list_"));
	}

bool IsWorldPackage(const FUnrealMCPAssetPath& Parsed){
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		const FName WorldClassName = UWorld::StaticClass()->GetFName();
		const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(*Parsed.ObjectPath);
		if (AssetData.IsValid())
		{
			return AssetData.AssetClass == WorldClassName;
		}

		TArray<FAssetData> AssetsInPackage;
		AssetRegistry.GetAssetsByPackageName(*Parsed.PackageName, AssetsInPackage);
		for (const FAssetData& Candidate : AssetsInPackage)
		{
			if (Candidate.AssetClass == WorldClassName)
			{
				return true;
			}
		}
		return false;
	}

UBlueprint* TryResolveLevelBlueprint(const FString& Path, bool bCreate, FString& OutCode, FString& OutError){
		OutCode.Reset();
		OutError.Reset();
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			return nullptr;
		}

		FString AssetPath = Path;
		int32 ColonIndex = INDEX_NONE;
		if (Path.FindChar(TEXT(':'), ColonIndex))
		{
			AssetPath = Path.Left(ColonIndex);
		}

		FString ParseError;
		FUnrealMCPAssetPath Parsed;
		if (!FUnrealMCPUtils::ParseAssetPath(AssetPath, Parsed, ParseError))
		{
			return nullptr;
		}

		FString WorldError;
		UWorld* World = FUnrealMCPUtils::GetEditorWorld(WorldError);
		if (World)
		{
			bool bSpecified = false;
			FString LevelError;
			if (ULevel* Level = FUnrealMCPUtils::FindLoadedLevel(World, Parsed.PackageName, bSpecified, LevelError))
			{
				if (ULevelScriptBlueprint* Existing = Level->GetLevelScriptBlueprint(true))
				{
					return Existing;
				}
				if (!bCreate)
				{
					OutCode = TEXT("LevelBlueprintNotFound");
					OutError = TEXT("The level has no level Blueprint");
					return nullptr;
				}
				if (!FUnrealMCPUtils::CheckoutPackage(Level->GetOutermost(), OutError))
				{
					OutCode = TEXT("CheckoutFailed");
					return nullptr;
				}
				if (ULevelScriptBlueprint* Created = Level->GetLevelScriptBlueprint(false))
				{
					return Created;
				}
				OutCode = TEXT("LevelBlueprintNotFound");
				OutError = TEXT("The level has no level Blueprint");
				return nullptr;
			}
		}

		if (!IsWorldPackage(Parsed))
		{
			return nullptr;
		}
		if (!World)
		{
			OutCode = TEXT("NoEditorWorld");
			OutError = WorldError.IsEmpty() ? TEXT("No editor world is open") : WorldError;
			return nullptr;
		}
		OutCode = TEXT("LevelNotLoaded");
		OutError = FString::Printf(TEXT("Level '%s' is not loaded in the current editor world"), *Parsed.PackageName);
		return nullptr;
	}

bool ResolveComponentAsset(const TSharedPtr<FJsonObject>& Params, UClass*& OutClass, UObject*& OutAsset, bool bRequireSpawnable, FString& OutCode, FString& OutError){
		OutClass = nullptr;
		OutAsset = nullptr;
		const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
		const FString AssetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("asset")).TrimStartAndEnd();
		if (ClassName.IsEmpty() && AssetPath.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("class or asset is required");
			return false;
		}
		if (!AssetPath.IsEmpty())
		{
			OutAsset = FUnrealMCPUtils::LoadAsset(AssetPath, OutError);
			if (!OutAsset)
			{
				OutCode = TEXT("AssetNotFound");
				return false;
			}
		}
		if (ClassName.IsEmpty())
		{
			OutClass = FComponentAssetBrokerage::GetPrimaryComponentForAsset(OutAsset->GetClass());
			if (!OutClass)
			{
				OutCode = TEXT("InvalidClass");
				OutError = FString::Printf(TEXT("'%s' has no primary component class"), *AssetPath);
				return false;
			}
		}
		else
		{
			OutClass = FUnrealMCPUtils::ResolveClass(ClassName, OutError);
			if (!OutClass || !OutClass->IsChildOf(UActorComponent::StaticClass()))
			{
				OutCode = TEXT("InvalidClass");
				OutError = OutError.IsEmpty() ? TEXT("class must be a UActorComponent") : OutError;
				return false;
			}
		}
		if (bRequireSpawnable
			&& (OutClass->HasAnyClassFlags(CLASS_Abstract)
				|| !FKismetEditorUtilities::IsClassABlueprintSpawnableComponent(OutClass)
				|| (OutClass->ClassWithin && OutClass->ClassWithin != UObject::StaticClass())))
		{
			OutCode = TEXT("InvalidClass");
			OutError = FString::Printf(TEXT("'%s' is not a spawnable component class"), *OutClass->GetPathName());
			return false;
		}
		return true;
	}

bool AssignComponentAsset(UActorComponent* Template, UObject* Asset, FString& OutCode, FString& OutError){
		if (!Asset)
		{
			return true;
		}
		if (!Template || !FComponentAssetBrokerage::AssignAssetToComponent(Template, Asset))
		{
			OutCode = TEXT("AssetNotSupported");
			OutError = FString::Printf(TEXT("'%s' cannot be assigned to this component"), *Asset->GetPathName());
			return false;
		}
		return true;
	}

FUnrealMCPResult PinListError(const FString& Error){
		const bool bType = Error.Contains(TEXT("Unknown pin type")) || Error.Contains(TEXT("Unknown map")) || Error.Contains(TEXT("value type"));
		return FUnrealMCPResult::Error(bType ? TEXT("InvalidType") : TEXT("InvalidRequest"), Error);
	}

bool PreparseSignature(const TSharedPtr<FJsonObject>& Params, FString& OutError){
		TArray<SignaturePin> Parameters;
		TArray<SignaturePin> Returns;
		bool bHasParameters = false;
		bool bHasReturns = false;
		return ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, OutError)
			&& ParseSignaturePins(Params, TEXT("returns"), true, Returns, bHasReturns, OutError);
	}

bool ValidateEventFlags(const TSharedPtr<FJsonObject>& Params, FString& OutError){
		if (!Params.IsValid())
		{
			return true;
		}
		if (Params->HasField(TEXT("access")))
		{
			FString Access;
			int32 Flag = FUNC_Public;
			if (!Params->TryGetStringField(TEXT("access"), Access) || !ParseAccess(Access, Flag, OutError))
			{
				if (OutError.IsEmpty())
				{
					OutError = TEXT("access must be a string");
				}
				return false;
			}
		}
		if (Params->HasField(TEXT("net")))
		{
			FString Net;
			int32 Flag = 0;
			if (!Params->TryGetStringField(TEXT("net"), Net) || !ParseNet(Net, Flag, OutError))
			{
				if (OutError.IsEmpty())
				{
					OutError = TEXT("net must be a string");
				}
				return false;
			}
		}
		if (Params->HasField(TEXT("reliable")))
		{
			bool bReliable = false;
			if (!Params->TryGetBoolField(TEXT("reliable"), bReliable))
			{
				OutError = TEXT("reliable must be a bool");
				return false;
			}
		}
		if (Params->HasField(TEXT("call_in_editor")))
		{
			bool bCallInEditor = false;
			if (!Params->TryGetBoolField(TEXT("call_in_editor"), bCallInEditor))
			{
				OutError = TEXT("call_in_editor must be a bool");
				return false;
			}
		}
		return true;
	}

extern const int32 MaxSplinePoints = 200;

extern const ECollisionChannel CollisionChannels[] = {
		ECC_Visibility, ECC_Camera, ECC_WorldStatic, ECC_WorldDynamic, ECC_Pawn, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible
	};

;

extern const TCHAR* CollisionChannelNames[] = {
		TEXT("visibility"), TEXT("camera"), TEXT("world_static"), TEXT("world_dynamic"), TEXT("pawn"), TEXT("physics_body"), TEXT("vehicle"), TEXT("destructible")
	};

;

FUnrealMCPResult FinishModifiedWrite(UBlueprint* Blueprint, const TSharedPtr<FJsonObject>& Params, TSharedPtr<FJsonObject> Payload){
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		if (!Payload.IsValid())
		{
			Payload = MakeShared<FJsonObject>();
		}
		if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true))
		{
			Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(Blueprint));
		}
		Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
		return FUnrealMCPUtils::FinishAssetWrite(Blueprint, Params, Payload);
	}

USCS_Node* FindLocalSceneRoot(USimpleConstructionScript* SCS){
		if (!SCS)
		{
			return nullptr;
		}
		for (USCS_Node* Root : SCS->GetRootNodes())
		{
			if (Root && Root->ComponentTemplate && Root->ComponentTemplate->IsA<USceneComponent>())
			{
				return Root;
			}
		}
		return nullptr;
	}

bool CheckComponentName(UBlueprint* Blueprint, USCS_Node* Node, const FString& NewName, FString& OutCode, FString& OutError){
		if (!Node || NewName.IsEmpty() || NewName == Node->GetVariableName().ToString())
		{
			return true;
		}
		FKismetNameValidator Validator(Blueprint, Node->GetVariableName());
		const EValidatorResult Result = Validator.IsValid(NewName);
		if (Result == EValidatorResult::Ok || Result == EValidatorResult::ExistingName)
		{
			return true;
		}
		const bool bInUse = Result == EValidatorResult::AlreadyInUse || Result == EValidatorResult::LocallyInUse;
		OutCode = bInUse ? TEXT("NameInUse") : TEXT("InvalidRequest");
		OutError = INameValidatorInterface::GetErrorString(NewName, Result);
		return false;
	}

void CopyTemplate(UActorComponent* Source, UActorComponent* Dest){
		if (!Source || !Dest)
		{
			return;
		}
		TArray<uint8> Saved;
		FObjectWriter Writer(Source, Saved);
		FObjectReader(Dest, Saved);
		if (USceneComponent* Scene = Cast<USceneComponent>(Dest))
		{
			Scene->DetachFromComponent(FDetachmentTransformRules::KeepRelativeTransform);
		}
	}

void ParentClonedNode(USimpleConstructionScript* SCS, USCS_Node* Node, USCS_Node* ParentScs, const USceneComponent* NativeParent){
		if (!SCS || !Node)
		{
			return;
		}
		if (ParentScs && ParentScs->GetSCS() == SCS)
		{
			ParentScs->AddChildNode(Node);
			return;
		}
		SCS->AddNode(Node);
		if (ParentScs)
		{
			Node->SetParent(ParentScs);
		}
		else if (NativeParent)
		{
			Node->SetParent(NativeParent);
		}
	}

bool MakeSceneRoot(UBlueprint* Blueprint, USCS_Node* Node, FString& OutCode, FString& OutError){
		USimpleConstructionScript* SCS = Blueprint ? Blueprint->SimpleConstructionScript : nullptr;
		if (!SCS || !Node || !Node->ComponentClass || !Node->ComponentClass->IsChildOf(USceneComponent::StaticClass()))
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("Only a scene component can become the root");
			return false;
		}
		if (Node == SCS->GetDefaultSceneRootNode())
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("The default scene root is already the root");
			return false;
		}
		USCS_Node* OldRoot = FindLocalSceneRoot(SCS);
		if (!OldRoot)
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("A native scene root cannot be replaced");
			return false;
		}
		if (OldRoot == Node)
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("This component is already the root");
			return false;
		}

		if (USceneComponent* Scene = Cast<USceneComponent>(Node->ComponentTemplate))
		{
			Scene->Modify();
			Scene->SetRelativeLocation(FVector::ZeroVector);
			Scene->SetRelativeRotation(FRotator::ZeroRotator);
		}
		Node->Modify();
		Node->AttachToName = NAME_None;
		const bool bOldWasDefault = OldRoot == SCS->GetDefaultSceneRootNode();
		Blueprint->Modify();
		SCS->RemoveNode(Node, false);
		SCS->RemoveNode(OldRoot, false);
		SCS->AddNode(Node);
		if (!bOldWasDefault)
		{
			Node->AddChildNode(OldRoot);
		}
		SCS->ValidateSceneRootNodes();
		if (bOldWasDefault)
		{
			if (USCS_Node* DefaultRoot = SCS->GetDefaultSceneRootNode())
			{
				SCS->RemoveNode(DefaultRoot, false);
			}
		}
		return true;
	}

USceneComponent* ResolveParentScene(UBlueprint* Blueprint, USCS_Node* ParentScs, const UActorComponent* NativeParent){
		if (ParentScs)
		{
			if (USceneComponent* Scene = Cast<USceneComponent>(ParentScs->ComponentTemplate))
			{
				return Scene;
			}
			return ParentScs->GetParentComponentTemplate(Blueprint);
		}
		return Cast<USceneComponent>(const_cast<UActorComponent*>(NativeParent));
	}

bool SetAttachSocket(UBlueprint* Blueprint, USCS_Node* Node, const FString& Socket, FString& OutCode, FString& OutError){
		USimpleConstructionScript* SCS = Node ? Node->GetSCS() : nullptr;
		if (!Node || !Node->ComponentClass || !Node->ComponentClass->IsChildOf(USceneComponent::StaticClass()) || (SCS && Node == SCS->GetDefaultSceneRootNode()))
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("This component cannot be attached to a socket");
			return false;
		}
		USceneComponent* Parent = Node->GetParentComponentTemplate(Blueprint);
		if (!Parent)
		{
			OutCode = TEXT("ComponentNotMovable");
			OutError = TEXT("This component has no parent scene component");
			return false;
		}
		if (!Socket.IsEmpty() && !Parent->DoesSocketExist(FName(*Socket)))
		{
			OutCode = TEXT("SocketNotFound");
			OutError = FString::Printf(TEXT("Socket '%s' was not found on '%s'"), *Socket, *Parent->GetName());
			return false;
		}
		Node->Modify();
		Node->AttachToName = Socket.IsEmpty() ? NAME_None : FName(*Socket);
		return true;
	}

void AppendSockets(const USceneComponent* Scene, TArray<TSharedPtr<FJsonValue>>& OutSockets){
		if (!Scene)
		{
			return;
		}
		TSet<FName> Seen;
		auto AddName = [&OutSockets, &Seen](const FName Name)
		{
			if (Name.IsNone() || Seen.Contains(Name))
			{
				return;
			}
			Seen.Add(Name);
			OutSockets.Add(MakeShareable(new FJsonValueString(Name.ToString())));
		};
		for (const FName Name : Scene->GetAllSocketNames())
		{
			AddName(Name);
		}
	}

FProperty* FindEditableProperty(UClass* Class, const FString& FieldName, FString& OutError){
		FProperty* Exact = nullptr;
		FProperty* Alias = nullptr;
		for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (!FUnrealMCPUtils::IsEditableObjectProperty(Property))
			{
				continue;
			}
			if (Property->GetName() == FieldName)
			{
				Exact = Property;
				break;
			}
			const FString Authored = Property->GetAuthoredName();
			const bool bAlias = (!Authored.IsEmpty() && Authored == FieldName)
				|| FJsonObjectConverter::StandardizeCase(Property->GetName()) == FieldName
				|| (!Authored.IsEmpty() && FJsonObjectConverter::StandardizeCase(Authored) == FieldName);
			if (!bAlias)
			{
				continue;
			}
			if (Alias && Alias != Property)
			{
				OutError = FString::Printf(TEXT("Field '%s' is ambiguous between '%s' and '%s'"), *FieldName, *Alias->GetName(), *Property->GetName());
				return nullptr;
			}
			Alias = Property;
		}
		if (Exact)
		{
			return Exact;
		}
		if (!OutError.IsEmpty())
		{
			return nullptr;
		}
		if (Alias)
		{
			return Alias;
		}
		OutError = FString::Printf(TEXT("Field '%s' not found"), *FieldName);
		return nullptr;
	}

void CollectDifferentProperties(const UObject* Current, const UObject* Archetype, TArray<FString>& OutNames){
		if (!Current || !Archetype || Current == Archetype)
		{
			return;
		}
		for (TFieldIterator<FProperty> It(Current->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (!FUnrealMCPUtils::IsEditableObjectProperty(Property))
			{
				continue;
			}
			if (!Property->Identical_InContainer(Current, Archetype))
			{
				OutNames.Add(Property->GetName());
			}
		}
	}

FName MakeComponentTemplateName(UBlueprint* Blueprint, UObject* Outer, UClass* ComponentClass){
		int32& Counter = Blueprint->ComponentTemplateNameIndex.FindOrAdd(ComponentClass->GetFName());
		FString ClassName = ComponentClass->GetName();
		if (ComponentClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
		{
			ClassName.RemoveFromEnd(TEXT("_C"));
		}
		FName TemplateName = NAME_None;
		do
		{
			TemplateName = FName(*FString::Printf(TEXT("%s%s-%d"), *UK2Node_AddComponent::ComponentTemplateNamePrefix, *ClassName, Counter++));
			if (StaticFindObjectFast(ComponentClass, Outer, TemplateName) != nullptr)
			{
				TemplateName = NAME_None;
			}
		}
		while (TemplateName == NAME_None);
		return TemplateName;
	}

UEdGraph* FindConstructionScriptGraph(UBlueprint* Blueprint){
		if (!Blueprint)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (IsConstructionScript(Graph))
			{
				return Graph;
			}
		}
		return nullptr;
	}

UActorComponent* FindConstructionTemplate(UBlueprint* Blueprint, const FString& Name){
		if (!Blueprint || Name.IsEmpty())
		{
			return nullptr;
		}
		for (UActorComponent* Template : Blueprint->ComponentTemplates)
		{
			if (Template && Template->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				return Template;
			}
		}
		return nullptr;
	}

TSharedPtr<FJsonObject> CollisionToJson(const UPrimitiveComponent* Primitive){
		TSharedPtr<FJsonObject> Responses = MakeShared<FJsonObject>();
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(CollisionChannels); ++Index)
		{
			Responses->SetStringField(
				CollisionChannelNames[Index],
				FUnrealMCPUtils::CollisionResponseToString(Primitive->GetCollisionResponseToChannel(CollisionChannels[Index])));
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("component"), Primitive->GetName());
		Json->SetStringField(TEXT("profile"), Primitive->GetCollisionProfileName().ToString());
		Json->SetStringField(TEXT("collision_enabled"), FUnrealMCPUtils::CollisionEnabledToString(Primitive->GetCollisionEnabled()));
		Json->SetObjectField(TEXT("responses"), Responses);
		return Json;
	}

TSharedPtr<FJsonObject> SplineToJson(const USplineComponent* Spline){
		TArray<TSharedPtr<FJsonValue>> Points;
		const int32 Count = Spline->GetNumberOfSplinePoints();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			TSharedPtr<FJsonObject> Point = MakeShared<FJsonObject>();
			Point->SetObjectField(TEXT("location"), FUnrealMCPUtils::VectorToJson(Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::Local)));
			Point->SetObjectField(TEXT("arrive"), FUnrealMCPUtils::VectorToJson(Spline->GetArriveTangentAtSplinePoint(Index, ESplineCoordinateSpace::Local)));
			Point->SetObjectField(TEXT("leave"), FUnrealMCPUtils::VectorToJson(Spline->GetLeaveTangentAtSplinePoint(Index, ESplineCoordinateSpace::Local)));
			Point->SetStringField(TEXT("type"), FUnrealMCPUtils::SplinePointTypeToString(Spline->GetSplinePointType(Index)));
			Points.Add(MakeShareable(new FJsonValueObject(Point)));
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("component"), Spline->GetName());
		Json->SetBoolField(TEXT("closed"), Spline->IsClosedLoop());
		Json->SetArrayField(TEXT("points"), Points);
		Json->SetNumberField(TEXT("count"), Points.Num());
		return Json;
	}

bool ResolveComponentSource(UBlueprint* Blueprint, const FString& Name, ComponentSource& Out){
		Out = ComponentSource();
		if (!Blueprint || !Blueprint->SimpleConstructionScript)
		{
			Out.Code = TEXT("InvalidBlueprint");
			Out.Error = TEXT("Blueprint has no SimpleConstructionScript (not an Actor Blueprint)");
			return false;
		}
		if (Name.IsEmpty())
		{
			Out.Code = TEXT("InvalidRequest");
			Out.Error = TEXT("name is required");
			return false;
		}

		USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
		if (USCS_Node* Local = SCS->FindSCSNode(*Name))
		{
			Out.LocalNode = Local;
			Out.Template = Local->ComponentTemplate;
			if (!Out.Template)
			{
				Out.Code = TEXT("ComponentNotFound");
				Out.Error = FString::Printf(TEXT("Component '%s' has no template"), *Name);
				return false;
			}
			return true;
		}
		if (UActorComponent* Construction = FindConstructionTemplate(Blueprint, Name))
		{
			Out.bConstruction = true;
			Out.Template = Construction;
			return true;
		}
		if (USCS_Node* Inherited = FindScsNodeInParents(Blueprint, *Name))
		{
			Out.InheritedNode = Inherited;
			Out.Archetype = Inherited->ComponentTemplate;
			Out.Template = Out.Archetype;
			if (UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(false))
			{
				if (UActorComponent* Override = Handler->GetOverridenComponentTemplate(FComponentKey(Inherited)))
				{
					Out.Template = Override;
					Out.bHasScsOverride = true;
				}
			}
			if (!Out.Template)
			{
				Out.Code = TEXT("ComponentNotFound");
				Out.Error = FString::Printf(TEXT("Component '%s' has no template"), *Name);
				return false;
			}
			return true;
		}

		bool bNotEditable = false;
		if (UActorComponent* Native = FindBlueprintNativeComponent(Blueprint, *Name, bNotEditable))
		{
			Out.bNative = true;
			Out.Template = Native;
			Out.Archetype = Cast<UActorComponent>(Native->GetArchetype());
			if (!Out.Archetype || Out.Archetype == Native)
			{
				Out.Archetype = FindNativeComponent(Blueprint, *Name);
			}
			return true;
		}
		if (bNotEditable)
		{
			Out.Code = TEXT("ComponentNotEditable");
			Out.Error = FString::Printf(TEXT("Native component '%s' is not editable"), *Name);
			return false;
		}
		Out.Code = TEXT("ComponentNotFound");
		Out.Error = FString::Printf(TEXT("Component '%s' not found"), *Name);
		return false;
	}

extern const int32 MaxCloneComponents = 100;

void AppendCloneNode(USCS_Node* Node, TArray<USCS_Node*>& Ordered, TSet<USCS_Node*>& Seen){
		if (!Node || Seen.Contains(Node))
		{
			return;
		}
		Seen.Add(Node);
		Ordered.Add(Node);
		for (USCS_Node* Child : Node->GetChildNodes())
		{
			AppendCloneNode(Child, Ordered, Seen);
		}
	}

UActorComponent* EffectiveTemplate(UBlueprint* Blueprint, USCS_Node* Node, UActorComponent* Fallback){
		if (!Node)
		{
			return Fallback;
		}
		if (Node->GetSCS() && Blueprint && Node->GetSCS()->GetBlueprint() == Blueprint)
		{
			return Node->ComponentTemplate ? Node->ComponentTemplate : Fallback;
		}
		if (Blueprint)
		{
			if (UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(false))
			{
				if (UActorComponent* Override = Handler->GetOverridenComponentTemplate(FComponentKey(Node)))
				{
					return Override;
				}
			}
		}
		return Node->ComponentTemplate ? Node->ComponentTemplate : Fallback;
	}

bool CollectCloneSpecs(UBlueprint* Blueprint, const ComponentSource& Source, TArray<CloneSpec>& OutSpecs, FString& OutCode, FString& OutError){
		OutSpecs.Reset();
		if (!Source.Template)
		{
			OutCode = TEXT("ComponentNotFound");
			OutError = TEXT("Component has no template");
			return false;
		}

		CloneSpec Root;
		Root.Template = Source.Template;
		Root.SourceNode = Source.LocalNode ? Source.LocalNode : Source.InheritedNode;
		Root.ParentIndex = INDEX_NONE;
		if (Source.LocalNode)
		{
			Root.Socket = Source.LocalNode->AttachToName;
		}
		else if (Source.InheritedNode)
		{
			Root.Socket = Source.InheritedNode->AttachToName;
		}
		else if (const USceneComponent* Scene = Cast<USceneComponent>(Source.Template))
		{
			Root.Socket = Scene->GetAttachSocketName();
		}

		TArray<USCS_Node*> Descendants;
		TSet<USCS_Node*> Seen;
		USCS_Node* RootNode = Root.SourceNode;
		if (RootNode)
		{
			for (USCS_Node* Child : RootNode->GetChildNodes())
			{
				AppendCloneNode(Child, Descendants, Seen);
			}
		}

		USimpleConstructionScript* SCS = Blueprint ? Blueprint->SimpleConstructionScript : nullptr;
		if (SCS)
		{
			bool bGrew = true;
			while (bGrew)
			{
				bGrew = false;
				for (USCS_Node* Node : SCS->GetAllNodes())
				{
					if (!Node || Seen.Contains(Node) || Node == RootNode)
					{
						continue;
					}
					bool bAttach = false;
					if (Source.bNative && Source.Template && Node->bIsParentComponentNative && Node->ParentComponentOrVariableName == Source.Template->GetFName())
					{
						bAttach = true;
					}
					if (!bAttach && RootNode && Node->ParentComponentOrVariableName == RootNode->GetVariableName())
					{
						bAttach = true;
					}
					for (USCS_Node* Parent : Descendants)
					{
						if (Parent && Node->ParentComponentOrVariableName == Parent->GetVariableName())
						{
							bAttach = true;
							break;
						}
					}
					if (bAttach)
					{
						AppendCloneNode(Node, Descendants, Seen);
						bGrew = true;
					}
				}
			}
		}

		if (Descendants.Num() + 1 > MaxCloneComponents)
		{
			OutCode = TEXT("TooManyComponents");
			OutError = FString::Printf(TEXT("Component subtree is limited to %d components"), MaxCloneComponents);
			return false;
		}

		OutSpecs.Add(Root);
		TMap<USCS_Node*, int32> IndexOf;
		for (USCS_Node* Node : Descendants)
		{
			CloneSpec Spec;
			Spec.Template = EffectiveTemplate(Blueprint, Node, Node->ComponentTemplate);
			Spec.SourceNode = Node;
			Spec.Socket = Node->AttachToName;
			Spec.ParentIndex = 0;
			IndexOf.Add(Node, OutSpecs.Num());
			OutSpecs.Add(Spec);
		}
		for (int32 Index = 1; Index < OutSpecs.Num(); ++Index)
		{
			USCS_Node* Node = OutSpecs[Index].SourceNode;
			USCS_Node* ParentNode = Node && Node->GetSCS() ? Node->GetSCS()->FindParentNode(Node) : nullptr;
			if (!ParentNode && Node)
			{
				for (USCS_Node* Candidate : Descendants)
				{
					if (Candidate && Node->ParentComponentOrVariableName == Candidate->GetVariableName())
					{
						ParentNode = Candidate;
						break;
					}
				}
			}
			if (ParentNode && ParentNode != RootNode)
			{
				if (const int32* ParentIndex = IndexOf.Find(ParentNode))
				{
					OutSpecs[Index].ParentIndex = *ParentIndex;
				}
			}
		}
		return true;
	}

bool CreateCloneNodes(
		USimpleConstructionScript* SCS,
		const TArray<CloneSpec>& Specs,
		const FString& RootName,
		USCS_Node* RootParent,
		const USceneComponent* NativeParent,
		bool bResetRootScale,
		bool bClearRootSocket,
		TArray<USCS_Node*>& OutCreated,
		FString& OutCode,
		FString& OutError){
		OutCreated.Reset();
		if (!SCS || Specs.Num() == 0)
		{
			OutCode = TEXT("AddComponentFailed");
			OutError = TEXT("Failed to duplicate component");
			return false;
		}
		for (int32 Index = 0; Index < Specs.Num(); ++Index)
		{
			const CloneSpec& Spec = Specs[Index];
			if (!Spec.Template)
			{
				OutCode = TEXT("AddComponentFailed");
				OutError = TEXT("Failed to duplicate component");
				return false;
			}
			const FName NodeName = (Index == 0 && !RootName.IsEmpty()) ? FName(*RootName) : NAME_None;
			USCS_Node* Created = SCS->CreateNode(Spec.Template->GetClass(), NodeName);
			if (!Created || !Created->ComponentTemplate)
			{
				OutCode = TEXT("AddComponentFailed");
				OutError = TEXT("Failed to duplicate component");
				return false;
			}
			CopyTemplate(Spec.Template, Created->ComponentTemplate);
			if (Index == 0 && bResetRootScale)
			{
				if (USceneComponent* Scene = Cast<USceneComponent>(Created->ComponentTemplate))
				{
					Scene->SetRelativeScale3D(FVector::OneVector);
				}
			}
			Created->AttachToName = (Index == 0 && bClearRootSocket) ? NAME_None : Spec.Socket;
			if (Spec.SourceNode)
			{
				Created->CategoryName = Spec.SourceNode->CategoryName;
			}
			if (Index == 0)
			{
				ParentClonedNode(SCS, Created, RootParent, NativeParent);
			}
			else if (OutCreated.IsValidIndex(Spec.ParentIndex))
			{
				OutCreated[Spec.ParentIndex]->AddChildNode(Created);
			}
			else
			{
				SCS->AddNode(Created);
			}
			OutCreated.Add(Created);
		}
		return true;
	}

void AddCloneNames(const TArray<USCS_Node*>& Created, const TSharedPtr<FJsonObject>& Payload){
		TArray<TSharedPtr<FJsonValue>> Names;
		for (USCS_Node* Node : Created)
		{
			if (Node)
			{
				Names.Add(MakeShareable(new FJsonValueString(Node->GetVariableName().ToString())));
			}
		}
		Payload->SetArrayField(TEXT("components"), Names);
	}

bool ReadSplineEdits(const TSharedPtr<FJsonObject>& Params, TArray<SplineEdit>& OutEdits, FString& OutCode, FString& OutError){
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("points"), Values) || !Values)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("points must be an array");
			return false;
		}
		if (Values->Num() > MaxSplinePoints)
		{
			OutCode = TEXT("TooManyPoints");
			OutError = FString::Printf(TEXT("points is limited to %d entries"), MaxSplinePoints);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("points entries must be objects");
				return false;
			}
			SplineEdit Edit;
			bool bLocation = false;
			if (!FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("location"), Edit.Location, bLocation, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			if (!bLocation)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("location is required");
				return false;
			}
			bool bArrive = false;
			bool bLeave = false;
			if (!FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("arrive"), Edit.Arrive, bArrive, OutError)
				|| !FUnrealMCPUtils::ReadPartialVector(*Object, TEXT("leave"), Edit.Leave, bLeave, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			FString TypeName;
			if ((*Object)->HasField(TEXT("type")))
			{
				if (!(*Object)->TryGetStringField(TEXT("type"), TypeName) || !FUnrealMCPUtils::ParseSplinePointType(TypeName, Edit.Type))
				{
					OutCode = TEXT("InvalidRequest");
					OutError = TEXT("type must be linear, curve, curve_clamped, curve_custom, or constant");
					return false;
				}
			}
			OutEdits.Add(Edit);
		}
		return true;
	}

bool IsPlaceableActor(const UClass* Class){
		return Class
			&& Class->IsChildOf(AActor::StaticClass())
			&& !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_NotPlaceable);
	}

UChildActorComponent* AsChildActor(UObject* Target, const FString& Name, FString& OutCode, FString& OutError){
		UChildActorComponent* Child = Cast<UChildActorComponent>(Target);
		if (!Child)
		{
			if (!Target)
			{
				if (OutCode.IsEmpty())
				{
					OutCode = TEXT("ComponentNotFound");
				}
				if (OutError.IsEmpty())
				{
					OutError = FString::Printf(TEXT("Component '%s' not found"), *Name);
				}
			}
			else
			{
				OutCode = TEXT("ChildActorNotSupported");
				OutError = TEXT("The component is not a child actor component");
			}
		}
		return Child;
	}

bool ApplyTimelineSettings(UTimelineTemplate* Timeline, const TSharedPtr<FJsonObject>& Params, bool& bChanged, FString& OutError){
		bChanged = false;
		if (!Timeline)
		{
			OutError = TEXT("Timeline was not found");
			return false;
		}
		if (Params->HasField(TEXT("length")))
		{
			double Length = 0.0;
			if (!Params->TryGetNumberField(TEXT("length"), Length))
			{
				OutError = TEXT("length must be a number");
				return false;
			}
			Timeline->TimelineLength = static_cast<float>(Length);
			bChanged = true;
		}
		if (Params->HasField(TEXT("length_mode")))
		{
			FString Mode;
			if (!Params->TryGetStringField(TEXT("length_mode"), Mode))
			{
				OutError = TEXT("length_mode must be a string");
				return false;
			}
			ETimelineLengthMode Parsed = TL_LastKeyFrame;
			if (!ParseLengthMode(Mode, Parsed, OutError))
			{
				return false;
			}
			Timeline->LengthMode = Parsed;
			bChanged = true;
		}
		auto ReadFlag = [&](const TCHAR* Key, bool& bOutValue) -> bool
		{
			if (!Params->HasField(Key))
			{
				return true;
			}
			if (!Params->TryGetBoolField(Key, bOutValue))
			{
				OutError = FString::Printf(TEXT("%s must be a bool"), Key);
				return false;
			}
			bChanged = true;
			return true;
		};
		bool bAutoPlay = false;
		bool bLoop = false;
		bool bReplicated = false;
		bool bIgnoreTimeDilation = false;
		const bool bHasAutoPlay = Params->HasField(TEXT("auto_play"));
		const bool bHasLoop = Params->HasField(TEXT("loop"));
		const bool bHasReplicated = Params->HasField(TEXT("replicated"));
		const bool bHasIgnore = Params->HasField(TEXT("ignore_time_dilation"));
		if (!ReadFlag(TEXT("auto_play"), bAutoPlay) || !ReadFlag(TEXT("loop"), bLoop)
			|| !ReadFlag(TEXT("replicated"), bReplicated) || !ReadFlag(TEXT("ignore_time_dilation"), bIgnoreTimeDilation))
		{
			return false;
		}
		if (bHasAutoPlay)
		{
			Timeline->bAutoPlay = bAutoPlay ? 1 : 0;
		}
		if (bHasLoop)
		{
			Timeline->bLoop = bLoop ? 1 : 0;
		}
		if (bHasReplicated)
		{
			Timeline->bReplicated = bReplicated ? 1 : 0;
		}
		if (bHasIgnore)
		{
			Timeline->bIgnoreTimeDilation = bIgnoreTimeDilation ? 1 : 0;
		}
		return true;
	}

FString CompileModeToString(EBlueprintCompileMode Mode){
		switch (Mode)
		{
		case EBlueprintCompileMode::Development: return TEXT("development");
		case EBlueprintCompileMode::FinalRelease: return TEXT("final");
		default: return TEXT("default");
		}
	}

bool ParseCompileMode(const FString& Text, EBlueprintCompileMode& OutMode, FString& OutError){
		const FString Lower = Text.ToLower();
		if (Lower == TEXT("default"))
		{
			OutMode = EBlueprintCompileMode::Default;
			return true;
		}
		if (Lower == TEXT("development"))
		{
			OutMode = EBlueprintCompileMode::Development;
			return true;
		}
		if (Lower == TEXT("final"))
		{
			OutMode = EBlueprintCompileMode::FinalRelease;
			return true;
		}
		OutError = TEXT("compile_mode must be default, development, or final");
		return false;
	}

bool CanReparent(const UBlueprint* Blueprint){
		if (!Blueprint || Blueprint->IsA<UAnimBlueprint>())
		{
			return false;
		}
		return Blueprint->BlueprintType != BPTYPE_Interface
			&& Blueprint->BlueprintType != BPTYPE_FunctionLibrary
			&& Blueprint->BlueprintType != BPTYPE_MacroLibrary
			&& Blueprint->BlueprintType != BPTYPE_LevelScript;
	}
}
