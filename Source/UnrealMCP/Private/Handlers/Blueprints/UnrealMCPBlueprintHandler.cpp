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
EBlueprintType ParseBlueprintType(const FString& TypeName){
		const FString Lower = TypeName.ToLower();
		if (Lower == TEXT("interface"))
		{
			return BPTYPE_Interface;
		}
		if (Lower == TEXT("macro") || Lower == TEXT("macrolibrary"))
		{
			return BPTYPE_MacroLibrary;
		}
		if (Lower == TEXT("function") || Lower == TEXT("functionlibrary"))
		{
			return BPTYPE_FunctionLibrary;
		}
		if (Lower == TEXT("const"))
		{
			return BPTYPE_Const;
		}
		return BPTYPE_Normal;
	}

FUnrealMCPResult FailProperty(const FString& Error, const TCHAR* FallbackCode){
		if (Error.Contains(TEXT("not editable")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotEditable"), Error);
		}
		if (Error.Contains(TEXT("ambiguous")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (Error.Contains(TEXT("not found")))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
		if (Error.Contains(TEXT("cannot be null")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		return FUnrealMCPResult::Error(FallbackCode, Error);
	}

TSharedPtr<FJsonObject> ComponentNodeToJson(USCS_Node* Node, USCS_Node* ParentNode, bool bInherited){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Node)
		{
			return Json;
		}
		Json->SetStringField(TEXT("name"), Node->GetVariableName().ToString());
		Json->SetStringField(TEXT("class"), Node->ComponentClass ? Node->ComponentClass->GetPathName() : FString());
		Json->SetStringField(TEXT("parent"), ParentNode ? ParentNode->GetVariableName().ToString() : Node->ParentComponentOrVariableName.ToString());
		Json->SetBoolField(TEXT("inherited"), bInherited);
		Json->SetBoolField(TEXT("native"), false);
		Json->SetBoolField(TEXT("construction"), false);
		Json->SetBoolField(TEXT("is_root"), Node->IsRootNode());
		Json->SetBoolField(TEXT("is_default_root"), Node->GetSCS() && Node == Node->GetSCS()->GetDefaultSceneRootNode());
		Json->SetStringField(TEXT("socket"), Node->AttachToName.ToString());
		Json->SetStringField(TEXT("category"), Node->CategoryName.ToString());
		return Json;
	}

AActor* GetGeneratedActor(UBlueprint* Blueprint){
		UClass* GeneratedClass = Blueprint ? (Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass) : nullptr;
		return GeneratedClass ? Cast<AActor>(GeneratedClass->GetDefaultObject()) : nullptr;
	}

bool IsActorBlueprint(const UBlueprint* Blueprint){
		return Blueprint && Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(AActor::StaticClass());
	}

bool HasGeneratedClass(const UBlueprint* Blueprint){
		return Blueprint && (Blueprint->GeneratedClass || Blueprint->SkeletonGeneratedClass);
	}

bool HasScsComponent(const UBlueprint* Blueprint, const FName Name){
		const UBlueprint* Current = Blueprint;
		while (Current)
		{
			if (Current->SimpleConstructionScript && Current->SimpleConstructionScript->FindSCSNode(Name))
			{
				return true;
			}
			Current = UBlueprint::GetBlueprintFromClass(Current->ParentClass);
		}
		return false;
	}

bool CompileForActorClass(UBlueprint* Blueprint, FString& OutError){
		const TSharedPtr<FJsonObject> Compile = FUnrealMCPUtils::CompileBlueprint(Blueprint);
		bool bSuccess = false;
		if (Compile.IsValid())
		{
			Compile->TryGetBoolField(TEXT("success"), bSuccess);
		}
		if (bSuccess && HasGeneratedClass(Blueprint))
		{
			return true;
		}

		FString Detail;
		const TArray<TSharedPtr<FJsonValue>>* Messages = nullptr;
		if (Compile.IsValid() && Compile->TryGetArrayField(TEXT("messages"), Messages) && Messages)
		{
			for (const TSharedPtr<FJsonValue>& Item : *Messages)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				FString Message;
				if (Item.IsValid() && Item->TryGetObject(Object) && Object && (*Object)->TryGetStringField(TEXT("message"), Message) && !Message.IsEmpty())
				{
					if (!Detail.IsEmpty())
					{
						Detail += TEXT("\n");
					}
					Detail += Message;
				}
			}
		}
		OutError = Detail.IsEmpty() ? TEXT("Blueprint compile failed") : Detail;
		return false;
	}

bool NeedsActorClass(const UBlueprint* Blueprint, const FString& TargetName){
		if (!IsActorBlueprint(Blueprint) || HasGeneratedClass(Blueprint))
		{
			return false;
		}
		if (TargetName.IsEmpty() || TargetName.Equals(TEXT("Default"), ESearchCase::IgnoreCase) || TargetName.Equals(TEXT("CDO"), ESearchCase::IgnoreCase))
		{
			return true;
		}
		return !HasScsComponent(Blueprint, *TargetName);
	}

bool IsEditableNativeComponent(const UActorComponent* Component){
		return Component
			&& Component->CreationMethod == EComponentCreationMethod::Native
			&& !Component->IsVisualizationComponent()
			&& FComponentEditorUtils::GetPropertyForEditableNativeComponent(Component) != nullptr;
	}

UActorComponent* FindBlueprintNativeComponent(UBlueprint* Blueprint, const FName Name, bool& bOutNotEditable){
		bOutNotEditable = false;
		AActor* Actor = GetGeneratedActor(Blueprint);
		if (!Actor || Name.IsNone())
		{
			return nullptr;
		}

		TArray<UActorComponent*> Components;
		Actor->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (!Component || Component->GetFName() != Name || Component->CreationMethod != EComponentCreationMethod::Native)
			{
				continue;
			}
			if (!IsEditableNativeComponent(Component))
			{
				bOutNotEditable = true;
				return nullptr;
			}
			return Component;
		}
		return nullptr;
	}

TSharedPtr<FJsonObject> NativeComponentToJson(const UActorComponent* Component, const AActor* Owner){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const USceneComponent* Scene = Cast<USceneComponent>(Component);
		const USceneComponent* Parent = Scene ? Scene->GetAttachParent() : nullptr;
		Json->SetStringField(TEXT("name"), Component ? Component->GetName() : FString());
		Json->SetStringField(TEXT("class"), Component && Component->GetClass() ? Component->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("parent"), Parent ? Parent->GetName() : FString());
		Json->SetBoolField(TEXT("inherited"), true);
		Json->SetBoolField(TEXT("native"), true);
		Json->SetBoolField(TEXT("construction"), false);
		Json->SetBoolField(TEXT("is_root"), Owner && Component && Owner->GetRootComponent() == Component);
		Json->SetBoolField(TEXT("is_default_root"), false);
		Json->SetStringField(TEXT("socket"), Scene ? Scene->GetAttachSocketName().ToString() : FString());
		Json->SetStringField(TEXT("category"), FString());
		return Json;
	}

void CollectNativeComponents(UBlueprint* Blueprint, TArray<TSharedPtr<FJsonValue>>& OutComponents){
		AActor* Actor = GetGeneratedActor(Blueprint);
		if (!Actor)
		{
			return;
		}

		TSet<FString> Names;
		for (const TSharedPtr<FJsonValue>& Value : OutComponents)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			FString Name;
			if (Value.IsValid() && Value->TryGetObject(Object) && Object && (*Object)->TryGetStringField(TEXT("name"), Name))
			{
				Names.Add(Name);
			}
		}

		TArray<UActorComponent*> Components;
		Actor->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (!IsEditableNativeComponent(Component) || Names.Contains(Component->GetName()))
			{
				continue;
			}
			OutComponents.Add(MakeShareable(new FJsonValueObject(NativeComponentToJson(Component, Actor))));
		}
	}

bool IsConstructionScript(const UEdGraph* Graph){
		return Graph && Graph->GetFName() == UEdGraphSchema_K2::FN_UserConstructionScript;
	}

bool IsK2Schema(const UEdGraph* Graph){
		const UEdGraphSchema* Schema = Graph ? Graph->GetSchema() : nullptr;
		// Widget 蓝图函数图用 UWidgetGraphSchema（K2 子类），严格相等会漏掉，按派生判定
		return Schema && Schema->GetClass()->IsChildOf(UEdGraphSchema_K2::StaticClass());
	}

FString AccessToString(int32 Flags){
		const int32 Access = Flags & FUNC_AccessSpecifiers;
		if (Access & FUNC_Private)
		{
			return TEXT("private");
		}
		if (Access & FUNC_Protected)
		{
			return TEXT("protected");
		}
		return TEXT("public");
	}

FString NetToString(uint32 Flags){
		if (Flags & FUNC_NetMulticast)
		{
			return TEXT("multicast");
		}
		if (Flags & FUNC_NetServer)
		{
			return TEXT("server");
		}
		if (Flags & FUNC_NetClient)
		{
			return TEXT("client");
		}
		return TEXT("none");
	}

bool ParseAccess(const FString& Text, int32& OutFlag, FString& OutError){
		const FString Lower = Text.ToLower();
		if (Lower == TEXT("public"))
		{
			OutFlag = FUNC_Public;
			return true;
		}
		if (Lower == TEXT("protected"))
		{
			OutFlag = FUNC_Protected;
			return true;
		}
		if (Lower == TEXT("private"))
		{
			OutFlag = FUNC_Private;
			return true;
		}
		OutError = FString::Printf(TEXT("Unknown access '%s'"), *Text);
		return false;
	}

bool ParseNet(const FString& Text, int32& OutFlag, FString& OutError){
		const FString Lower = Text.ToLower();
		if (Lower == TEXT("none") || Lower.IsEmpty())
		{
			OutFlag = 0;
			return true;
		}
		if (Lower == TEXT("server"))
		{
			OutFlag = FUNC_NetServer;
			return true;
		}
		if (Lower == TEXT("client"))
		{
			OutFlag = FUNC_NetClient;
			return true;
		}
		if (Lower == TEXT("multicast"))
		{
			OutFlag = FUNC_NetMulticast;
			return true;
		}
		OutError = FString::Printf(TEXT("Unknown net '%s'"), *Text);
		return false;
	}

bool CheckNewName(UBlueprint* Blueprint, const FString& Name, FString& OutCode, FString& OutError){
		const FString Trimmed = Name.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("name is required");
			return false;
		}
		if (Trimmed == UEdGraphSchema_K2::FN_UserConstructionScript.ToString())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("UserConstructionScript is reserved");
			return false;
		}
		if (!FBlueprintEditorUtils::IsGraphNameUnique(Blueprint, *Trimmed))
		{
			OutCode = TEXT("FunctionExists");
			OutError = FString::Printf(TEXT("Name '%s' is already in use"), *Trimmed);
			return false;
		}
		return true;
	}

UK2Node_EditablePinBase* FindGraphEntry(UEdGraph* Graph){
		if (!Graph)
		{
			return nullptr;
		}
		TArray<UK2Node_FunctionEntry*> Entries;
		Graph->GetNodesOfClass(Entries);
		if (Entries.Num() > 0)
		{
			return Entries[0];
		}
		TArray<UK2Node_Tunnel*> Tunnels;
		Graph->GetNodesOfClass(Tunnels);
		for (UK2Node_Tunnel* Tunnel : Tunnels)
		{
			if (Tunnel && Tunnel->GetClass() == UK2Node_Tunnel::StaticClass() && Tunnel->bCanHaveOutputs && !Tunnel->bCanHaveInputs)
			{
				return Tunnel;
			}
		}
		return nullptr;
	}

void FindGraphResults(UEdGraph* Graph, TArray<UK2Node_EditablePinBase*>& OutResults){
		OutResults.Reset();
		if (!Graph)
		{
			return;
		}
		TArray<UK2Node_FunctionResult*> Results;
		Graph->GetNodesOfClass(Results);
		if (Results.Num() > 0)
		{
			for (UK2Node_FunctionResult* Result : Results)
			{
				if (Result)
				{
					OutResults.Add(Result);
				}
			}
			return;
		}
		TArray<UK2Node_Tunnel*> Tunnels;
		Graph->GetNodesOfClass(Tunnels);
		for (UK2Node_Tunnel* Tunnel : Tunnels)
		{
			if (Tunnel && Tunnel->GetClass() == UK2Node_Tunnel::StaticClass() && Tunnel->bCanHaveInputs && !Tunnel->bCanHaveOutputs)
			{
				OutResults.Add(Tunnel);
			}
		}
	}

void AppendDataPins(UK2Node_EditablePinBase* Node, EEdGraphPinDirection Direction, TArray<TSharedPtr<FJsonValue>>& OutPins){
		if (!Node)
		{
			return;
		}
		UEdGraphPin* WorldPin = nullptr;
		if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
		{
			WorldPin = Entry->GetAutoWorldContextPin();
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin == WorldPin || Pin->Direction != Direction || Pin->bOrphanedPin)
			{
				continue;
			}
			if (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UK2Node_Event::DelegateOutputName)
			{
				continue;
			}
			TSharedPtr<FJsonObject> Param = MakeShared<FJsonObject>();
			Param->SetStringField(TEXT("name"), Pin->GetName());
			Param->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(Pin->PinType));
			Param->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(Pin->PinType));
			Param->SetBoolField(TEXT("is_reference"), Pin->PinType.bIsReference);
			if (!Pin->DefaultValue.IsEmpty())
			{
				Param->SetStringField(TEXT("default_value"), Pin->DefaultValue);
			}
			if (Pin->PinType.ContainerType == EPinContainerType::Map)
			{
				Param->SetStringField(TEXT("value_type"), FUnrealMCPUtils::TerminalTypeToString(Pin->PinType.PinValueType));
			}
			OutPins.Add(MakeShareable(new FJsonValueObject(Param)));
		}
	}

TSharedPtr<FJsonObject> DescribeLocalVariable(const FBPVariableDescription& Variable){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Variable.VarName.ToString());
		Json->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(Variable.VarType));
		Json->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(Variable.VarType));
		Json->SetStringField(TEXT("default_value"), Variable.DefaultValue);
		Json->SetStringField(TEXT("guid"), Variable.VarGuid.ToString());
		if (Variable.VarType.ContainerType == EPinContainerType::Map)
		{
			Json->SetStringField(TEXT("value_type"), FUnrealMCPUtils::TerminalTypeToString(Variable.VarType.PinValueType));
		}
		return Json;
	}

TArray<TSharedPtr<FJsonValue>> DescribeLocalVariables(const UK2Node_FunctionEntry* Entry){
		TArray<TSharedPtr<FJsonValue>> Variables;
		if (!Entry)
		{
			return Variables;
		}
		for (const FBPVariableDescription& Variable : Entry->LocalVariables)
		{
			Variables.Add(MakeShareable(new FJsonValueObject(DescribeLocalVariable(Variable))));
		}
		return Variables;
	}

TSharedPtr<FJsonObject> DescribeFunctionGraph(UEdGraph* Graph, const FString& Kind){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Graph)
		{
			return Json;
		}
		Json->SetStringField(TEXT("name"), Graph->GetName());
		Json->SetStringField(TEXT("kind"), Kind);

		UK2Node_EditablePinBase* Entry = FindGraphEntry(Graph);
		TArray<TSharedPtr<FJsonValue>> Parameters;
		AppendDataPins(Entry, EGPD_Output, Parameters);
		Json->SetArrayField(TEXT("parameters"), Parameters);

		TArray<UK2Node_EditablePinBase*> Results;
		FindGraphResults(Graph, Results);
		TArray<TSharedPtr<FJsonValue>> Returns;
		if (Results.Num() > 0)
		{
			AppendDataPins(Results[0], EGPD_Input, Returns);
		}
		Json->SetArrayField(TEXT("returns"), Returns);

		if (UK2Node_FunctionEntry* FuncEntry = Cast<UK2Node_FunctionEntry>(Entry))
		{
			const int32 Flags = FuncEntry->GetFunctionFlags();
			Json->SetBoolField(TEXT("pure"), (Flags & FUNC_BlueprintPure) != 0);
			Json->SetBoolField(TEXT("const"), (Flags & FUNC_Const) != 0);
			Json->SetBoolField(TEXT("static"), (Flags & FUNC_Static) != 0);
			Json->SetStringField(TEXT("access"), AccessToString(Flags));
			Json->SetBoolField(TEXT("editable"), FuncEntry->IsEditable());
			Json->SetArrayField(TEXT("local_variables"), DescribeLocalVariables(FuncEntry));
		}
		else
		{
			Json->SetBoolField(TEXT("editable"), Entry && Entry->IsEditable());
		}

		if (const FKismetUserDeclaredFunctionMetadata* Meta = FBlueprintEditorUtils::GetGraphFunctionMetaData(Graph))
		{
			Json->SetStringField(TEXT("category"), Meta->Category.ToString());
		}
		else
		{
			Json->SetStringField(TEXT("category"), TEXT(""));
		}
		return Json;
	}

TSharedPtr<FJsonObject> DescribeCustomEvent(UK2Node_CustomEvent* Event, UEdGraph* Graph){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Event)
		{
			return Json;
		}
		Json->SetStringField(TEXT("name"), Event->CustomFunctionName.ToString());
		Json->SetStringField(TEXT("kind"), TEXT("custom_event"));
		Json->SetStringField(TEXT("graph"), Graph ? Graph->GetName() : FString());
		Json->SetStringField(TEXT("guid"), Event->NodeGuid.ToString());
		TArray<TSharedPtr<FJsonValue>> Parameters;
		AppendDataPins(Event, EGPD_Output, Parameters);
		Json->SetArrayField(TEXT("parameters"), Parameters);
		const uint32 NetFlags = Event->IsOverride() ? Event->GetNetFlags() : Event->FunctionFlags;
		Json->SetStringField(TEXT("access"), AccessToString(Event->FunctionFlags));
		Json->SetStringField(TEXT("net"), NetToString(NetFlags));
		Json->SetBoolField(TEXT("reliable"), (Event->FunctionFlags & FUNC_NetReliable) != 0);
		Json->SetBoolField(TEXT("call_in_editor"), Event->bCallInEditor);
		Json->SetBoolField(TEXT("editable"), !Event->IsOverride());
		return Json;
	}

bool ParseSignaturePins(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bReturnPins, TArray<SignaturePin>& OutPins, bool& bPresent, FString& OutError){
		bPresent = Params.IsValid() && Params->HasField(Key);
		OutPins.Reset();
		if (!bPresent)
		{
			return true;
		}
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(Key, Values) || !Values)
		{
			OutError = FString::Printf(TEXT("%s must be an array"), Key);
			return false;
		}

		TSet<FName> Seen;
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
			{
				OutError = FString::Printf(TEXT("%s entries must be objects"), Key);
				return false;
			}
			const TSharedPtr<FJsonObject> Item = *ObjectPtr;
			FString Name;
			if (!Item->TryGetStringField(TEXT("name"), Name))
			{
				OutError = FString::Printf(TEXT("%s entry name is required"), Key);
				return false;
			}
			Name = Name.TrimStartAndEnd();
			if (Name.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%s entry name is required"), Key);
				return false;
			}
			if (Name.Equals(TEXT("None"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Self"), ESearchCase::IgnoreCase))
			{
				OutError = FString::Printf(TEXT("'%s' is a reserved pin name"), *Name);
				return false;
			}
			if (Seen.Contains(*Name))
			{
				OutError = FString::Printf(TEXT("Duplicate pin name '%s'"), *Name);
				return false;
			}
			Seen.Add(*Name);

			FString TypeName;
			if (!Item->TryGetStringField(TEXT("type"), TypeName) || TypeName.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Pin '%s' requires a type"), *Name);
				return false;
			}
			FString Container;
			FString ValueType;
			Item->TryGetStringField(TEXT("container"), Container);
			Item->TryGetStringField(TEXT("value_type"), ValueType);
			if (Container.ToLower() == TEXT("map") && ValueType.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Map pin '%s' requires value_type"), *Name);
				return false;
			}

			SignaturePin Spec;
			Spec.Name = *Name;
			if (!FUnrealMCPUtils::ParsePinType(TypeName, Container, ValueType, Spec.PinType, OutError))
			{
				return false;
			}
			bool bReference = false;
			Item->TryGetBoolField(TEXT("is_reference"), bReference);
			Spec.PinType.bIsReference = bReturnPins ? false : bReference;
			Item->TryGetStringField(TEXT("default_value"), Spec.DefaultValue);
			OutPins.Add(Spec);
		}
		return true;
	}

bool ApplySignaturePins(UK2Node_EditablePinBase* Node, const TArray<SignaturePin>& Pins, EEdGraphPinDirection Direction, FString& OutError){
		if (!Node)
		{
			OutError = TEXT("Graph is missing an entry or result node");
			return false;
		}
		Node->Modify();
		while (Node->UserDefinedPins.Num() > 0)
		{
			Node->RemoveUserDefinedPin(Node->UserDefinedPins.Last());
		}
		for (const SignaturePin& Spec : Pins)
		{
			FEdGraphPinType PinType = Spec.PinType;
			if (Direction == EGPD_Input)
			{
				PinType.bIsReference = false;
			}
			UEdGraphPin* Pin = Node->CreateUserDefinedPin(Spec.Name, PinType, Direction, false);
			if (!Pin)
			{
				OutError = FString::Printf(TEXT("Failed to add pin '%s'"), *Spec.Name.ToString());
				return false;
			}
			if (!Spec.DefaultValue.IsEmpty())
			{
				for (const TSharedPtr<FUserPinInfo>& Info : Node->UserDefinedPins)
				{
					if (Info.IsValid() && Info->PinName == Spec.Name)
					{
						Node->ModifyUserDefinedPinDefaultValue(Info, Spec.DefaultValue);
						break;
					}
				}
			}
		}

		const bool bPreviousOrphanSaving = Node->bDisableOrphanPinSaving;
		Node->bDisableOrphanPinSaving = true;
		Node->ReconstructNode();
		Node->bDisableOrphanPinSaving = bPreviousOrphanSaving;
		GetDefault<UEdGraphSchema_K2>()->HandleParameterDefaultValueChanged(Node);
		return true;
	}

UK2Node_FunctionResult* EnsureFunctionResult(UEdGraph* Graph, UK2Node_FunctionEntry* Entry){
		TArray<UK2Node_FunctionResult*> Results;
		Graph->GetNodesOfClass(Results);
		if (Results.Num() > 0)
		{
			return Results[0];
		}
		FGraphNodeCreator<UK2Node_FunctionResult> Creator(*Graph);
		UK2Node_FunctionResult* Result = Creator.CreateNode();
		Result->NodePosX = Entry->NodePosX + 400;
		Result->NodePosY = Entry->NodePosY;
		Result->bIsEditable = true;
		Creator.Finalize();
		if (const UEdGraphSchema_K2* Schema = Cast<const UEdGraphSchema_K2>(Graph->GetSchema()))
		{
			UEdGraphPin* ThenPin = Schema->FindExecutionPin(*Entry, EGPD_Output);
			UEdGraphPin* ExecIn = Schema->FindExecutionPin(*Result, EGPD_Input);
			if (ThenPin && ExecIn && ThenPin->LinkedTo.Num() == 0)
			{
				ThenPin->MakeLinkTo(ExecIn);
			}
		}
		return Result;
	}

bool ApplyFunctionSignature(UEdGraph* Graph, const TSharedPtr<FJsonObject>& Params, bool bIsMacro, FString& OutError){
		TArray<SignaturePin> Parameters;
		TArray<SignaturePin> Returns;
		bool bHasParameters = false;
		bool bHasReturns = false;
		if (!ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, OutError)
			|| !ParseSignaturePins(Params, TEXT("returns"), true, Returns, bHasReturns, OutError))
		{
			return false;
		}
		if (!bHasParameters && !bHasReturns)
		{
			return true;
		}

		UK2Node_EditablePinBase* Entry = FindGraphEntry(Graph);
		if (bHasParameters)
		{
			if (!ApplySignaturePins(Entry, Parameters, EGPD_Output, OutError))
			{
				return false;
			}
		}
		if (bHasReturns)
		{
			TArray<UK2Node_EditablePinBase*> Results;
			FindGraphResults(Graph, Results);
			if (Results.Num() == 0 && Returns.Num() > 0 && !bIsMacro)
			{
				UK2Node_FunctionEntry* FuncEntry = Cast<UK2Node_FunctionEntry>(Entry);
				if (!FuncEntry)
				{
					OutError = TEXT("Graph has no function entry");
					return false;
				}
				if (UK2Node_FunctionResult* Created = EnsureFunctionResult(Graph, FuncEntry))
				{
					Results.Add(Created);
				}
			}
			if (Results.Num() == 0 && Returns.Num() > 0)
			{
				OutError = TEXT("Graph has no result node");
				return false;
			}
			for (UK2Node_EditablePinBase* Result : Results)
			{
				if (!ApplySignaturePins(Result, Returns, EGPD_Input, OutError))
				{
					return false;
				}
			}
		}
		return true;
	}

UFunction* FindGraphFunction(UK2Node_FunctionEntry* Entry){
		if (!Entry)
		{
			return nullptr;
		}
		UBlueprint* Blueprint = Entry->GetBlueprint();
		UEdGraph* Graph = Entry->GetGraph();
		UClass* Class = Blueprint ? (Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass) : nullptr;
		if (!Class || !Graph)
		{
			return nullptr;
		}
		return Class->FindFunctionByName(Graph->GetFName());
	}

void SetEntryFlag(UK2Node_FunctionEntry* Entry, int32 Flag, bool bEnable){
		Entry->Modify();
		if (bEnable)
		{
			Entry->AddExtraFlags(Flag);
		}
		else
		{
			Entry->ClearExtraFlags(Flag);
		}
		if (UFunction* Function = FindGraphFunction(Entry))
		{
			Function->Modify();
			uint32 Flags = static_cast<uint32>(Function->FunctionFlags);
			if (bEnable)
			{
				Flags |= static_cast<uint32>(Flag);
			}
			else
			{
				Flags &= ~static_cast<uint32>(Flag);
			}
			Function->FunctionFlags = static_cast<EFunctionFlags>(Flags);
		}
	}

bool ApplyEntryFlags(UK2Node_FunctionEntry* Entry, const TSharedPtr<FJsonObject>& Params, FString& OutError){
		if (!Entry || !Params.IsValid())
		{
			return true;
		}
		if (Params->HasField(TEXT("pure")))
		{
			bool bPure = false;
			if (!Params->TryGetBoolField(TEXT("pure"), bPure))
			{
				OutError = TEXT("pure must be a bool");
				return false;
			}
			SetEntryFlag(Entry, FUNC_BlueprintPure, bPure);
		}
		if (Params->HasField(TEXT("const")))
		{
			bool bConst = false;
			if (!Params->TryGetBoolField(TEXT("const"), bConst))
			{
				OutError = TEXT("const must be a bool");
				return false;
			}
			SetEntryFlag(Entry, FUNC_Const, bConst);
		}
		if (Params->HasField(TEXT("access")))
		{
			FString Access;
			if (!Params->TryGetStringField(TEXT("access"), Access))
			{
				OutError = TEXT("access must be a string");
				return false;
			}
			int32 Flag = FUNC_Public;
			if (!ParseAccess(Access, Flag, OutError))
			{
				return false;
			}
			Entry->Modify();
			int32 Extra = Entry->GetExtraFlags();
			Extra &= ~FUNC_AccessSpecifiers;
			Extra |= Flag;
			Entry->SetExtraFlags(Extra);
			if (UFunction* Function = FindGraphFunction(Entry))
			{
				Function->Modify();
				uint32 Flags = static_cast<uint32>(Function->FunctionFlags);
				Flags &= ~static_cast<uint32>(FUNC_AccessSpecifiers);
				Flags |= static_cast<uint32>(Flag);
				Function->FunctionFlags = static_cast<EFunctionFlags>(Flags);
			}
		}
		return true;
	}

void ApplyGraphMeta(UEdGraph* Graph, const TSharedPtr<FJsonObject>& Params){
		if (!Graph || !Params.IsValid())
		{
			return;
		}
		if (Params->HasField(TEXT("category")))
		{
			FString Category;
			Params->TryGetStringField(TEXT("category"), Category);
			FBlueprintEditorUtils::SetBlueprintFunctionOrMacroCategory(Graph, FText::FromString(Category), true);
		}
		const bool bTooltip = Params->HasField(TEXT("tooltip"));
		const bool bCallInEditor = Params->HasField(TEXT("call_in_editor"));
		if (!bTooltip && !bCallInEditor)
		{
			return;
		}
		FBlueprintEditorUtils::ModifyFunctionMetaData(Graph);
		if (FKismetUserDeclaredFunctionMetadata* Meta = FBlueprintEditorUtils::GetGraphFunctionMetaData(Graph))
		{
			if (bTooltip)
			{
				FString Tooltip;
				Params->TryGetStringField(TEXT("tooltip"), Tooltip);
				Meta->ToolTip = FText::FromString(Tooltip);
			}
			if (bCallInEditor)
			{
				bool bValue = false;
				if (Params->TryGetBoolField(TEXT("call_in_editor"), bValue))
				{
					Meta->bCallInEditor = bValue;
				}
			}
		}
	}

bool ApplyEventFlags(UK2Node_CustomEvent* Event, const TSharedPtr<FJsonObject>& Params, FString& OutError){
		if (!Event || !Params.IsValid())
		{
			return true;
		}
		Event->Modify();
		if (Params->HasField(TEXT("access")))
		{
			FString Access;
			if (!Params->TryGetStringField(TEXT("access"), Access))
			{
				OutError = TEXT("access must be a string");
				return false;
			}
			int32 Flag = FUNC_Public;
			if (!ParseAccess(Access, Flag, OutError))
			{
				return false;
			}
			Event->FunctionFlags &= ~FUNC_AccessSpecifiers;
			Event->FunctionFlags |= Flag;
		}
		if (Params->HasField(TEXT("net")))
		{
			FString Net;
			if (!Params->TryGetStringField(TEXT("net"), Net))
			{
				OutError = TEXT("net must be a string");
				return false;
			}
			int32 NetFlag = 0;
			if (!ParseNet(Net, NetFlag, OutError))
			{
				return false;
			}
			const int32 FlagsToClear = FUNC_Net | FUNC_NetMulticast | FUNC_NetServer | FUNC_NetClient;
			Event->FunctionFlags &= ~FlagsToClear;
			if (NetFlag != 0)
			{
				Event->FunctionFlags |= FUNC_Net | NetFlag;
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
			if (bReliable)
			{
				Event->FunctionFlags |= FUNC_NetReliable;
			}
			else
			{
				Event->FunctionFlags &= ~FUNC_NetReliable;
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
			Event->bCallInEditor = bCallInEditor;
		}
		return true;
	}

UEdGraph* FindNamedGraph(const TArray<UEdGraph*>& Graphs, const FString& Name){
		for (UEdGraph* Graph : Graphs)
		{
			if (Graph && Graph->GetName() == Name)
			{
				return Graph;
			}
		}
		return nullptr;
	}

TArray<FString> GraphCandidates(const TArray<UEdGraph*>& Graphs){
		TArray<FString> Names;
		for (const UEdGraph* Graph : Graphs)
		{
			if (Graph)
			{
				Names.AddUnique(Graph->GetName());
			}
		}
		return Names;
	}

FUnrealMCPResult GraphNotFoundError(
		UBlueprint* Blueprint, const FString& GraphName, const FString& Message){
		return FUnrealMCPUtils::NotFoundError(
			TEXT("GraphNotFound"),
			TEXT("graph"),
			GraphName,
			Message,
			FUnrealMCPUtils::BlueprintGraphNames(Blueprint));
	}

UEdGraph* FindGraphByName(UBlueprint* Blueprint, const FString& GraphName, FString& OutError){
		TArray<UEdGraph*> AllGraphs;
		if (Blueprint)
		{
			AllGraphs.Append(Blueprint->UbergraphPages);
			AllGraphs.Append(Blueprint->FunctionGraphs);
			AllGraphs.Append(Blueprint->MacroGraphs);
		}
		UEdGraph* Target = nullptr;
		for (UEdGraph* Graph : AllGraphs)
		{
			if (!Graph)
			{
				continue;
			}
			if (GraphName.IsEmpty() || Graph->GetName() == GraphName)
			{
				Target = Graph;
				if (!GraphName.IsEmpty() || Blueprint->UbergraphPages.Contains(Graph))
				{
					break;
				}
			}
		}
		if (!Target)
		{
			OutError = GraphName.IsEmpty()
				? TEXT("No graphs found")
				: FString::Printf(TEXT("Graph '%s' not found"), *GraphName);
		}
		return Target;
	}

UK2Node_CustomEvent* FindCustomEvent(UBlueprint* Blueprint, const FString& Name, UEdGraph*& OutGraph){
		OutGraph = nullptr;
		if (!Blueprint)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			if (!Graph)
			{
				continue;
			}
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
				if (Event && Event->CustomFunctionName.ToString() == Name)
				{
					OutGraph = Graph;
					return Event;
				}
			}
		}
		return nullptr;
	}

FString PinDefaultString(const UEdGraphPin* Pin){
		if (!Pin)
		{
			return FString();
		}
		if (Pin->DefaultObject)
		{
			return Pin->DefaultObject->GetPathName();
		}
		if (!Pin->DefaultTextValue.IsEmpty())
		{
			return Pin->DefaultTextValue.ToString();
		}
		return Pin->DefaultValue;
	}

TSharedPtr<FJsonObject> DescribeNode(
		UEdGraphNode* Node,
		bool bResolveLinks,
		const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Node)
		{
			return Json;
		}
		const auto Wants = [Fields](const TCHAR* Field)
		{
			return !Fields || Fields->Matches(Field);
		};

		if (Wants(TEXT("guid")))
		{
			Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		}
		if (Wants(TEXT("class")))
		{
			Json->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		}
		if (Wants(TEXT("title")))
		{
			Json->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		}
		if (const UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node))
		{
			if (Wants(TEXT("variable")))
			{
				Json->SetStringField(TEXT("variable"), VariableNode->VariableReference.GetMemberName().ToString());
			}
			if (Wants(TEXT("local")))
			{
				Json->SetBoolField(TEXT("local"), VariableNode->VariableReference.IsLocalScope());
			}
		}
		if (const UK2Node_ComponentBoundEvent* BoundEvent = Cast<UK2Node_ComponentBoundEvent>(Node))
		{
			if (Wants(TEXT("component")))
			{
				Json->SetStringField(TEXT("component"), BoundEvent->ComponentPropertyName.ToString());
			}
			if (Wants(TEXT("delegate")))
			{
				Json->SetStringField(TEXT("delegate"), BoundEvent->DelegatePropertyName.ToString());
			}
		}
		else if (const UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
		{
			if (Wants(TEXT("delegate")))
			{
				Json->SetStringField(TEXT("delegate"), DelegateNode->GetPropertyName().ToString());
			}
		}
		if (const UK2Node_CreateDelegate* CreateDelegate = Cast<UK2Node_CreateDelegate>(Node))
		{
			if (Wants(TEXT("function")))
			{
				Json->SetStringField(TEXT("function"), CreateDelegate->GetFunctionName().ToString());
			}
		}
		if (const UK2Node_Timeline* TimelineNode = Cast<UK2Node_Timeline>(Node))
		{
			if (Wants(TEXT("timeline")))
			{
				Json->SetStringField(TEXT("timeline"), TimelineNode->TimelineName.ToString());
			}
		}
		if (const UK2Node_InputAction* InputAction = Cast<UK2Node_InputAction>(Node))
		{
			if (Wants(TEXT("input_action")))
			{
				Json->SetStringField(TEXT("input_action"), InputAction->InputActionName.ToString());
			}
		}
		if (const UK2Node_InputAxisEvent* InputAxis = Cast<UK2Node_InputAxisEvent>(Node))
		{
			if (Wants(TEXT("input_axis")))
			{
				Json->SetStringField(TEXT("input_axis"), InputAxis->InputAxisName.ToString());
			}
		}
		if (const UK2Node_InputKey* InputKey = Cast<UK2Node_InputKey>(Node))
		{
			if (Wants(TEXT("input_key")))
			{
				Json->SetStringField(TEXT("input_key"), InputKey->InputKey.GetFName().ToString());
			}
			if (Wants(TEXT("control")))
			{
				Json->SetBoolField(TEXT("control"), InputKey->bControl);
			}
			if (Wants(TEXT("alt")))
			{
				Json->SetBoolField(TEXT("alt"), InputKey->bAlt);
			}
			if (Wants(TEXT("shift")))
			{
				Json->SetBoolField(TEXT("shift"), InputKey->bShift);
			}
			if (Wants(TEXT("command")))
			{
				Json->SetBoolField(TEXT("command"), InputKey->bCommand);
			}
		}
		if (const UK2Node_InputTouch* InputTouch = Cast<UK2Node_InputTouch>(Node))
		{
			if (Wants(TEXT("input_touch")))
			{
				Json->SetBoolField(TEXT("input_touch"), true);
			}
		}
		if (const UK2Node_AddComponent* AddComponent = Cast<UK2Node_AddComponent>(Node))
		{
			if (Wants(TEXT("template")))
			{
				if (const UActorComponent* Template = AddComponent->GetTemplateFromNode())
				{
					Json->SetStringField(TEXT("template"), Template->GetName());
				}
			}
			if (Wants(TEXT("bound_class")) && AddComponent->TemplateType)
			{
				Json->SetStringField(TEXT("bound_class"), AddComponent->TemplateType->GetPathName());
			}
		}
		else if (const UK2Node_ConstructObjectFromClass* ConstructNode = Cast<UK2Node_ConstructObjectFromClass>(Node))
		{
			if (Wants(TEXT("bound_class")))
			{
				if (const UClass* SpawnClass = ConstructNode->GetClassToSpawn())
				{
					Json->SetStringField(TEXT("bound_class"), SpawnClass->GetPathName());
				}
			}
		}
		if (const UK2Node_GetSubsystem* SubsystemNode = Cast<UK2Node_GetSubsystem>(Node))
		{
			if (Wants(TEXT("bound_class")))
			{
				if (const UEdGraphPin* ResultPin = SubsystemNode->GetResultPin())
				{
					if (const UClass* SubsystemClass = Cast<UClass>(ResultPin->PinType.PinSubCategoryObject.Get()))
					{
						Json->SetStringField(TEXT("bound_class"), SubsystemClass->GetPathName());
					}
				}
			}
		}
		if (const UK2Node_ActorBoundEvent* ActorEvent = Cast<UK2Node_ActorBoundEvent>(Node))
		{
			if (Wants(TEXT("actor")))
			{
				Json->SetStringField(TEXT("actor"), ActorEvent->EventOwner ? ActorEvent->EventOwner->GetName() : FString());
			}
			if (Wants(TEXT("label")))
			{
				Json->SetStringField(TEXT("label"), ActorEvent->EventOwner ? ActorEvent->EventOwner->GetActorLabel() : FString());
			}
			if (Wants(TEXT("delegate")))
			{
				Json->SetStringField(TEXT("delegate"), ActorEvent->DelegatePropertyName.ToString());
			}
		}
		if (const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
		{
			if (Wants(TEXT("text")))
			{
				Json->SetStringField(TEXT("text"), Comment->NodeComment);
			}
			if (Wants(TEXT("width")))
			{
				Json->SetNumberField(TEXT("width"), Comment->NodeWidth);
			}
			if (Wants(TEXT("height")))
			{
				Json->SetNumberField(TEXT("height"), Comment->NodeHeight);
			}
			if (Wants(TEXT("color")))
			{
				TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
				Color->SetNumberField(TEXT("r"), Comment->CommentColor.R);
				Color->SetNumberField(TEXT("g"), Comment->CommentColor.G);
				Color->SetNumberField(TEXT("b"), Comment->CommentColor.B);
				Color->SetNumberField(TEXT("a"), Comment->CommentColor.A);
				Json->SetObjectField(TEXT("color"), Color);
			}
		}
		if (Wants(TEXT("x")))
		{
			Json->SetNumberField(TEXT("x"), Node->NodePosX);
		}
		if (Wants(TEXT("y")))
		{
			Json->SetNumberField(TEXT("y"), Node->NodePosY);
		}
		if (!Node->NodeComment.IsEmpty())
		{
			if (Wants(TEXT("comment")))
			{
				Json->SetStringField(TEXT("comment"), Node->NodeComment);
			}
			if (Wants(TEXT("bubble")))
			{
				Json->SetBoolField(TEXT("bubble"), Node->bCommentBubbleVisible);
			}
		}

		if (Wants(TEXT("pins")))
		{
			TArray<TSharedPtr<FJsonValue>> Pins;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin)
				{
					continue;
				}
				TSharedPtr<FJsonObject> PinJson = MakeShared<FJsonObject>();
				PinJson->SetStringField(TEXT("name"), Pin->GetName());
				PinJson->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
				PinJson->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(Pin->PinType));
				PinJson->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(Pin->PinType));
				PinJson->SetStringField(TEXT("default_value"), PinDefaultString(Pin));
				PinJson->SetBoolField(TEXT("hidden"), Pin->bHidden);
				if (Pin->ParentPin)
				{
					PinJson->SetStringField(TEXT("parent_pin"), Pin->ParentPin->GetName());
				}
				if (Pin->SubPins.Num() > 0)
				{
					PinJson->SetBoolField(TEXT("split"), true);
					TArray<TSharedPtr<FJsonValue>> SubPins;
					for (const UEdGraphPin* SubPin : Pin->SubPins)
					{
						if (SubPin)
						{
							SubPins.Add(MakeShareable(new FJsonValueString(SubPin->GetName())));
						}
					}
					PinJson->SetArrayField(TEXT("sub_pins"), SubPins);
				}

				TArray<TSharedPtr<FJsonValue>> Links;
				for (UEdGraphPin* Linked : Pin->LinkedTo)
				{
					if (!Linked || !Linked->GetOwningNode())
					{
						continue;
					}
					TSharedPtr<FJsonObject> Link = MakeShared<FJsonObject>();
					Link->SetStringField(TEXT("node_guid"), Linked->GetOwningNode()->NodeGuid.ToString());
					Link->SetStringField(TEXT("pin"), Linked->GetName());
					if (bResolveLinks)
					{
						Link->SetStringField(TEXT("node_class"), Linked->GetOwningNode()->GetClass()->GetName());
						Link->SetStringField(TEXT("node_title"), Linked->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).ToString());
					}
					Links.Add(MakeShareable(new FJsonValueObject(Link)));
				}
				PinJson->SetArrayField(TEXT("linked_to"), Links);
				Pins.Add(MakeShareable(new FJsonValueObject(PinJson)));
			}
			Json->SetArrayField(TEXT("pins"), Pins);
		}
		return Json;
	}

UEdGraphNode* FindNodeByGuid(UEdGraph* Graph, const FString& GuidText, FString& OutError){
		FGuid Guid;
		if (!FGuid::Parse(GuidText, Guid))
		{
			OutError = TEXT("node guid is invalid");
			return nullptr;
		}
		if (!Graph)
		{
			OutError = TEXT("Graph not found");
			return nullptr;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node && Node->NodeGuid == Guid)
			{
				return Node;
			}
		}
		OutError = FString::Printf(TEXT("Node '%s' not found"), *GuidText);
		return nullptr;
	}

bool IsExecPin(const UEdGraphPin* Pin){
		return Pin && (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UK2Node_Event::DelegateOutputName);
	}

FString PinKind(const UEdGraphPin* Pin){
		return IsExecPin(Pin) ? TEXT("exec") : TEXT("data");
	}

TSharedPtr<FJsonObject> DescribeNodeSummary(UEdGraphNode* Node){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Node)
		{
			return Json;
		}
		Json->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Json->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		Json->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		Json->SetNumberField(TEXT("x"), Node->NodePosX);
		Json->SetNumberField(TEXT("y"), Node->NodePosY);
		return Json;
	}

TSharedPtr<FJsonObject> DescribePinEndpoint(const UEdGraphPin* Pin){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Pin || !Pin->GetOwningNode())
		{
			return Json;
		}
		Json->SetStringField(TEXT("node_guid"), Pin->GetOwningNode()->NodeGuid.ToString());
		Json->SetStringField(TEXT("node_class"), Pin->GetOwningNode()->GetClass()->GetName());
		Json->SetStringField(TEXT("node_title"), Pin->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).ToString());
		Json->SetStringField(TEXT("pin"), Pin->GetName());
		Json->SetStringField(TEXT("pin_kind"), PinKind(Pin));
		Json->SetStringField(TEXT("pin_type"), FUnrealMCPUtils::PinTypeToString(Pin->PinType));
		return Json;
	}

FUnrealMCPResult NodeLookupError(
		const FString& Error,
		const TArray<UEdGraphNode*>& Candidates,
		const FString& Requested){
		if (Candidates.Num() > 1)
		{
			TArray<TSharedPtr<FJsonValue>> CandidateJson;
			for (UEdGraphNode* Candidate : Candidates)
			{
				CandidateJson.Add(MakeShareable(new FJsonValueObject(DescribeNodeSummary(Candidate))));
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("kind"), TEXT("node"));
			Details->SetStringField(TEXT("requested"), Requested);
			Details->SetArrayField(TEXT("candidates"), CandidateJson);
			return FUnrealMCPResult::Error(TEXT("AmbiguousGuid"), Error, Details);
		}
		return FUnrealMCPResult::Error(
			TEXT("NodeNotFound"),
			Error,
			FUnrealMCPUtils::NotFoundDetails(TEXT("node"), Requested, TArray<FString>()));
	}

TArray<UEdGraphNode*> NodeGuidCandidates(UEdGraph* Graph, const FString& GuidText, int32 MaxItems){
		TArray<UEdGraphNode*> Matches;
		if (!Graph || MaxItems <= 0)
		{
			return Matches;
		}
		const FString Trimmed = GuidText.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return Matches;
		}
		const FString Upper = Trimmed.ToUpper();
		FGuid Parsed;
		const bool bIsGuid = FGuid::Parse(Trimmed, Parsed);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node)
			{
				continue;
			}
			const bool bGuidMatch = Node->NodeGuid.ToString().ToUpper().StartsWith(Upper);
			const bool bTitleMatch = !bIsGuid
				&& Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Contains(Trimmed, ESearchCase::IgnoreCase);
			if (bGuidMatch || bTitleMatch)
			{
				Matches.Add(Node);
				if (Matches.Num() >= MaxItems)
				{
					break;
				}
			}
		}
		return Matches;
	}

FUnrealMCPResult NodeGuidError(
		UEdGraph* Graph,
		const FString& GuidText,
		const FString& Error,
		bool bInvalidGuidAsRequest){
		const TArray<UEdGraphNode*> Matches = NodeGuidCandidates(Graph, GuidText, 5);
		if (Matches.Num() == 0)
		{
			const bool bInvalidGuid = Error == TEXT("node guid is invalid");
			if (bInvalidGuid && bInvalidGuidAsRequest)
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
			}
			return FUnrealMCPResult::Error(
				TEXT("NodeNotFound"),
				Error,
				FUnrealMCPUtils::NotFoundDetails(TEXT("node"), GuidText, TArray<FString>()));
		}
		TArray<TSharedPtr<FJsonValue>> CandidateJson;
		TArray<FString> Labels;
		for (UEdGraphNode* Candidate : Matches)
		{
			CandidateJson.Add(MakeShareable(new FJsonValueObject(DescribeNodeSummary(Candidate))));
			Labels.Add(Candidate->GetNodeTitle(ENodeTitleType::ListView).ToString());
		}
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("kind"), TEXT("node"));
		Details->SetStringField(TEXT("requested"), GuidText);
		Details->SetArrayField(TEXT("candidates"), CandidateJson);
		return FUnrealMCPResult::Error(
			TEXT("NodeNotFound"),
			FString::Printf(TEXT("%s Did you mean: %s?"), *Error, *FString::Join(Labels, TEXT(", "))),
			Details);
	}

UEdGraphPin* FindPinByName(UEdGraphNode* Node, const FString& PinName, EEdGraphPinDirection Direction){
		if (!Node)
		{
			return nullptr;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction && Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				return Pin;
			}
		}
		return nullptr;
	}

TSharedPtr<FJsonObject> PinNameList(UEdGraphNode* Node){
		TArray<TSharedPtr<FJsonValue>> Pins;
		if (Node)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin)
				{
					Pins.Add(MakeShareable(new FJsonValueString(Pin->GetName())));
				}
			}
		}
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetArrayField(TEXT("available_pins"), Pins);
		return Details;
	}

TSharedPtr<FJsonObject> MakeTraceVia(UEdGraphNode* FromNode, UEdGraphPin* FromPin, UEdGraphNode* ToNode, UEdGraphPin* ToPin){
		TSharedPtr<FJsonObject> Via = MakeShared<FJsonObject>();
		Via->SetStringField(TEXT("from_guid"), FromNode ? FromNode->NodeGuid.ToString() : FString());
		Via->SetStringField(TEXT("from_pin"), FromPin ? FromPin->GetName() : FString());
		Via->SetStringField(TEXT("to_guid"), ToNode ? ToNode->NodeGuid.ToString() : FString());
		Via->SetStringField(TEXT("to_pin"), ToPin ? ToPin->GetName() : FString());
		return Via;
	}

void AddStopReason(TraceContext& Context, const FString& Reason, UEdGraphNode* Node, int32 Count){
		const FString Guid = Node ? Node->NodeGuid.ToString() : FString();
		const FString Key = Reason + TEXT("|") + Guid;
		if (Context.StopKeys.Contains(Key))
		{
			return;
		}
		Context.StopKeys.Add(Key);
		TSharedPtr<FJsonObject> Stop = MakeShared<FJsonObject>();
		Stop->SetStringField(TEXT("reason"), Reason);
		Stop->SetStringField(TEXT("guid"), Guid);
		Stop->SetStringField(TEXT("title"), Node ? Node->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
		if (Count > 0)
		{
			Stop->SetNumberField(TEXT("count"), Count);
		}
		Context.StopReasons.Add(MakeShareable(new FJsonValueObject(Stop)));
	}

void TraceVisit(TraceContext& Context, UEdGraphNode* Node, const TSharedPtr<FJsonObject>& Via, int32 Depth, TMap<FGuid, int32> PathCounts){
		if (!Node)
		{
			return;
		}
		++Context.ScannedNodes;
		if (Context.Deadline > 0.0 && FPlatformTime::Seconds() > Context.Deadline)
		{
			Context.bTruncated = true;
			if (Context.StoppedReason.IsEmpty())
			{
				Context.StoppedReason = TEXT("time");
			}
			AddStopReason(Context, TEXT("max_seconds"), Node);
			return;
		}
		if (Context.Steps.Num() >= Context.MaxNodes)
		{
			Context.bTruncated = true;
			if (Context.StoppedReason.IsEmpty())
			{
				Context.StoppedReason = TEXT("max_nodes");
			}
			AddStopReason(Context, TEXT("max_nodes"), Node);
			return;
		}

		TSharedPtr<FJsonObject> Step = MakeShared<FJsonObject>();
		Step->SetNumberField(TEXT("index"), Context.Steps.Num());
		Step->SetNumberField(TEXT("depth"), Depth);
		Step->SetStringField(TEXT("guid"), Node->NodeGuid.ToString());
		Step->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		Step->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		Step->SetNumberField(TEXT("x"), Node->NodePosX);
		Step->SetNumberField(TEXT("y"), Node->NodePosY);
		if (Via.IsValid())
		{
			Step->SetObjectField(TEXT("via"), Via);
		}
		Context.Steps.Add(MakeShareable(new FJsonValueObject(Step)));

		if (Depth >= Context.MaxDepth)
		{
			Context.bTruncated = true;
			if (Context.StoppedReason.IsEmpty())
			{
				Context.StoppedReason = TEXT("max_depth");
			}
			AddStopReason(Context, TEXT("max_depth"), Node);
			return;
		}

		int32& Count = PathCounts.FindOrAdd(Node->NodeGuid);
		if (Count >= 2)
		{
			AddStopReason(Context, TEXT("revisit_limit"), Node, Count);
			return;
		}
		++Count;

		const bool bFilterStartPin = Node == Context.StartNode && Context.StartPin;
		const EEdGraphPinDirection WalkDirection = Context.bDown ? EGPD_Output : EGPD_Input;
		bool bHasWalkPin = false;
		bool bFollowedAny = false;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != WalkDirection || !IsExecPin(Pin))
			{
				continue;
			}
			if (bFilterStartPin && Pin != Context.StartPin)
			{
				continue;
			}
			bHasWalkPin = true;
			if (bFilterStartPin && Context.StartPin->LinkedTo.Num() == 0)
			{
				AddStopReason(Context, TEXT("start_pin_unlinked"), Node);
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (!Linked || !Linked->GetOwningNode())
				{
					continue;
				}
				bFollowedAny = true;
				const TSharedPtr<FJsonObject> NextVia = Context.bDown
					? MakeTraceVia(Node, Pin, Linked->GetOwningNode(), Linked)
					: MakeTraceVia(Linked->GetOwningNode(), Linked, Node, Pin);
				TraceVisit(Context, Linked->GetOwningNode(), NextVia, Depth + 1, PathCounts);
			}
		}
		if (!bHasWalkPin || !bFollowedAny)
		{
			AddStopReason(Context, TEXT("end"), Node);
		}
	}

extern const TCHAR* const KnownNodeFields[] = {
		TEXT("guid"), TEXT("class"), TEXT("title"), TEXT("variable"), TEXT("local"),
		TEXT("component"), TEXT("delegate"), TEXT("function"), TEXT("timeline"),
		TEXT("input_action"), TEXT("input_axis"), TEXT("input_key"), TEXT("control"),
		TEXT("alt"), TEXT("shift"), TEXT("command"), TEXT("input_touch"), TEXT("template"),
		TEXT("bound_class"), TEXT("actor"), TEXT("label"), TEXT("text"), TEXT("width"),
		TEXT("height"), TEXT("color"), TEXT("x"), TEXT("y"), TEXT("comment"), TEXT("bubble"),
		TEXT("pins")
	};

;

const TArray<FString>& NodeFieldNames(){
		static const TArray<FString> Names = []()
		{
			TArray<FString> Result;
			for (const TCHAR* Field : KnownNodeFields)
			{
				Result.Add(Field);
			}
			return Result;
		}();
		return Names;
	}

bool ApplyNodePaging(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<TSharedPtr<FJsonValue>>& AllNodes,
		TArray<TSharedPtr<FJsonValue>>& OutNodes,
		int32& OutOffset,
		int32& OutLimit,
		bool& OutTruncated,
		FString& OutError){
		const int32 Total = AllNodes.Num();
		OutOffset = FMath::Clamp(FUnrealMCPUtils::GetIntParam(Params, TEXT("offset"), 0), 0, Total);
		OutLimit = FMath::Clamp(FUnrealMCPUtils::GetIntParam(Params, TEXT("limit"), 0), 0, 2000);
		const TArray<FString> Fields = FUnrealMCPUtils::GetStringArrayParam(Params, TEXT("node_fields"));
		for (const FString& Field : Fields)
		{
			bool bKnown = false;
			for (const TCHAR* Known : KnownNodeFields)
			{
				if (Field == Known)
				{
					bKnown = true;
					break;
				}
			}
			if (!bKnown)
			{
				FString Allowed;
				for (const TCHAR* Known : KnownNodeFields)
				{
					if (!Allowed.IsEmpty())
					{
						Allowed += TEXT(", ");
					}
					Allowed += Known;
				}
				OutError = FString::Printf(TEXT("Unknown node field '%s'. Allowed: %s"), *Field, *Allowed);
				return false;
			}
		}
		const int32 Count = OutLimit > 0 ? FMath::Min(OutLimit, Total - OutOffset) : Total - OutOffset;
		OutTruncated = OutOffset + Count < Total;
		OutNodes.Reset();
		for (int32 Index = OutOffset; Index < OutOffset + Count; ++Index)
		{
			TSharedPtr<FJsonObject> Node = AllNodes[Index].IsValid() ? AllNodes[Index]->AsObject() : nullptr;
			if (Fields.Num() > 0 && Node.IsValid())
			{
				TSharedPtr<FJsonObject> Projected = MakeShared<FJsonObject>();
				for (const FString& Field : Fields)
				{
					if (Node->HasField(Field))
					{
						Projected->SetField(Field, Node->TryGetField(Field));
					}
				}
				Node = Projected;
			}
			OutNodes.Add(MakeShareable(new FJsonValueObject(Node.IsValid() ? Node : MakeShared<FJsonObject>())));
		}
		return true;
	}

UEdGraphPin* FindPinOnNode(UEdGraphNode* Node, const FString& PinName, EEdGraphPinDirection Preferred){
		if (!Node)
		{
			return nullptr;
		}
		UEdGraphPin* Fallback = nullptr;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || !Pin->GetName().Equals(PinName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (Pin->Direction == Preferred)
			{
				return Pin;
			}
			if (!Fallback)
			{
				Fallback = Pin;
			}
		}
		return Fallback;
	}

UClass* ResolveNodeClass(const FString& Name, FString& OutError){
		UClass* Class = nullptr;
		if (Name.Contains(TEXT("/")) || Name.Contains(TEXT(".")))
		{
			Class = LoadObject<UClass>(nullptr, *Name);
			if (!Class)
			{
				Class = StaticLoadClass(UObject::StaticClass(), nullptr, *Name);
			}
		}
		else
		{
			Class = FindObject<UClass>(ANY_PACKAGE, *Name);
		}
		if (!Class || !Class->IsChildOf(UK2Node::StaticClass()))
		{
			OutError = FString::Printf(TEXT("Unknown node class '%s'"), *Name);
			return nullptr;
		}
		if (Class->HasAnyClassFlags(CLASS_Abstract))
		{
			OutError = FString::Printf(TEXT("Node class '%s' is abstract"), *Name);
			return nullptr;
		}
		return Class;
	}

UFunction* ResolveFunctionSpec(
		UBlueprint* Blueprint,
		const FString& Spec,
		FString& OutError,
		TArray<FString>* OutCandidates){
		FString ClassPart;
		FString FunctionPart;
		if (!Spec.Split(TEXT(":"), &ClassPart, &FunctionPart) || FunctionPart.IsEmpty())
		{
			OutError = TEXT("function must be ClassPath:FunctionName or self:FunctionName");
			return nullptr;
		}
		UClass* Class = nullptr;
		if (ClassPart.Equals(TEXT("self"), ESearchCase::IgnoreCase))
		{
			Class = Blueprint ? (Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass) : nullptr;
			if (!Class)
			{
				OutError = TEXT("Blueprint has no generated class");
				return nullptr;
			}
		}
		else
		{
			Class = FUnrealMCPUtils::ResolveClass(ClassPart, OutError);
			if (!Class)
			{
				return nullptr;
			}
		}
		if (!Class)
		{
			return nullptr;
		}
		if (UFunction* Function = Class->FindFunctionByName(*FunctionPart))
		{
			return Function;
		}
		if (OutCandidates)
		{
			for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				OutCandidates->Add(It->GetName());
			}
			OutCandidates->Sort();
		}
		OutError = FString::Printf(TEXT("Function '%s' was not found on '%s'"), *FunctionPart, *Class->GetPathName());
		return nullptr;
	}

UEdGraph* FindEventGraph(UBlueprint* Blueprint, const FString& GraphName, FString& OutError){
		if (!Blueprint || Blueprint->UbergraphPages.Num() == 0)
		{
			OutError = TEXT("Blueprint has no event graph");
			return nullptr;
		}
		if (GraphName.IsEmpty())
		{
			return Blueprint->UbergraphPages[0];
		}
		if (UEdGraph* Graph = FindNamedGraph(Blueprint->UbergraphPages, GraphName))
		{
			return Graph;
		}
		OutError = FString::Printf(TEXT("Event graph '%s' not found"), *GraphName);
		return nullptr;
	}

bool ResolveFunctionLocalScope(
		UBlueprint* Blueprint,
		const FString& FunctionName,
		UEdGraph*& OutGraph,
		UK2Node_FunctionEntry*& OutEntry,
		FString& OutCode,
		FString& OutError){
		OutGraph = nullptr;
		OutEntry = nullptr;
		if (!Blueprint)
		{
			OutCode = TEXT("AssetNotFound");
			OutError = TEXT("Blueprint is missing");
			return false;
		}
		const FString Trimmed = FunctionName.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("function is required");
			return false;
		}
		OutGraph = FindNamedGraph(Blueprint->FunctionGraphs, Trimmed);
		if (!OutGraph)
		{
			OutCode = TEXT("FunctionNotFound");
			OutError = FString::Printf(TEXT("Function '%s' not found"), *Trimmed);
			return false;
		}
		if (!FBlueprintEditorUtils::DoesSupportLocalVariables(OutGraph))
		{
			OutCode = TEXT("LocalVariablesNotSupported");
			OutError = FString::Printf(TEXT("Function '%s' cannot have local variables"), *Trimmed);
			return false;
		}
		OutEntry = Cast<UK2Node_FunctionEntry>(FindGraphEntry(OutGraph));
		if (!OutEntry)
		{
			OutCode = TEXT("FunctionNotFound");
			OutError = FString::Printf(TEXT("Function '%s' has no entry node"), *Trimmed);
			return false;
		}
		return true;
	}

bool IsLocalVariableNameFree(
		UBlueprint* Blueprint,
		UEdGraph* Graph,
		UK2Node_FunctionEntry* Entry,
		const FString& Name,
		const FName ExistingName,
		FString& OutCode,
		FString& OutError){
		UStruct* NameScope = FindGraphFunction(Entry);
		if (!NameScope && Blueprint)
		{
			NameScope = Blueprint->SkeletonGeneratedClass ? static_cast<UStruct*>(Blueprint->SkeletonGeneratedClass) : Blueprint->GeneratedClass;
		}
		if (NameScope)
		{
			FKismetNameValidator Validator(Blueprint, ExistingName, NameScope);
			const EValidatorResult Result = Validator.IsValid(Name);
			if (Result != EValidatorResult::Ok)
			{
				const bool bInUse = Result == EValidatorResult::AlreadyInUse
					|| Result == EValidatorResult::LocallyInUse
					|| Result == EValidatorResult::ExistingName;
				OutCode = bInUse ? TEXT("NameInUse") : TEXT("InvalidRequest");
				OutError = INameValidatorInterface::GetErrorString(Name, Result);
				return false;
			}
		}
		else
		{
			if (Name.IsEmpty() || !FName::IsValidXName(Name, UE_BLUEPRINT_INVALID_NAME_CHARACTERS))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = Name.IsEmpty() ? TEXT("name is required") : TEXT("Name cannot contain invalid characters.");
				return false;
			}
			TSet<FName> UsedNames;
			if (Blueprint)
			{
				FBlueprintEditorUtils::GetClassVariableList(Blueprint, UsedNames, true);
				FBlueprintEditorUtils::GetFunctionNameList(Blueprint, UsedNames);
				FBlueprintEditorUtils::GetAllGraphNames(Blueprint, UsedNames);
				FBlueprintEditorUtils::GetSCSVariableNameList(Blueprint, UsedNames);
			}
			const FName Candidate(*Name);
			if (UsedNames.Contains(Candidate) && Candidate != ExistingName)
			{
				OutCode = TEXT("NameInUse");
				OutError = TEXT("Name is already in use.");
				return false;
			}
		}

		const FName Candidate(*Name);
		if (Candidate == NAME_None)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("name is required");
			return false;
		}
		if (!Entry)
		{
			return true;
		}
		for (const FBPVariableDescription& Variable : Entry->LocalVariables)
		{
			if (Variable.VarName == Candidate && Variable.VarName != ExistingName)
			{
				OutCode = TEXT("NameInUse");
				OutError = FString::Printf(TEXT("Name '%s' is already in use"), *Name);
				return false;
			}
		}
		UEdGraphPin* WorldPin = Entry->GetAutoWorldContextPin();
		for (UEdGraphPin* Pin : Entry->Pins)
		{
			if (!Pin || Pin == WorldPin || Pin->Direction != EGPD_Output || Pin->bOrphanedPin)
			{
				continue;
			}
			if (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UK2Node_Event::DelegateOutputName)
			{
				continue;
			}
			if (Pin->PinName == Candidate && Pin->PinName != ExistingName)
			{
				OutCode = TEXT("NameInUse");
				OutError = FString::Printf(TEXT("Name '%s' is already in use"), *Name);
				return false;
			}
		}
		TArray<UK2Node_EditablePinBase*> Results;
		FindGraphResults(Graph, Results);
		for (UK2Node_EditablePinBase* Result : Results)
		{
			if (!Result)
			{
				continue;
			}
			for (UEdGraphPin* Pin : Result->Pins)
			{
				if (!Pin || Pin->Direction != EGPD_Input || Pin->bOrphanedPin)
				{
					continue;
				}
				if (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
				{
					continue;
				}
				if (Pin->PinName == Candidate && Pin->PinName != ExistingName)
				{
					OutCode = TEXT("NameInUse");
					OutError = FString::Printf(TEXT("Name '%s' is already in use"), *Name);
					return false;
				}
			}
		}
		return true;
	}

void ReconstructLocalVariableNodes(UEdGraph* Graph, const FName VarName){
		if (!Graph)
		{
			return;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node);
			if (VariableNode
				&& VariableNode->VariableReference.IsLocalScope()
				&& VariableNode->VariableReference.GetMemberName() == VarName)
			{
				Schema->ReconstructNode(*VariableNode, true);
			}
		}
		for (UEdGraph* SubGraph : Graph->SubGraphs)
		{
			ReconstructLocalVariableNodes(SubGraph, VarName);
		}
	}

void ApplyLocalVariableType(
		UBlueprint* Blueprint,
		UEdGraph* Graph,
		UK2Node_FunctionEntry* Entry,
		FBPVariableDescription& Variable,
		const FEdGraphPinType& NewPinType){
		// ChangeLocalVariableType opens a modal dialog when nodes already reference the variable.
		if (Variable.VarType == NewPinType)
		{
			return;
		}
		Blueprint->Modify();
		Entry->Modify();
		Variable.VarType = NewPinType;
		Variable.DefaultValue.Empty();

		const bool bObjectLike = NewPinType.PinCategory == UEdGraphSchema_K2::PC_Object
			|| NewPinType.PinCategory == UEdGraphSchema_K2::PC_Interface
			|| NewPinType.PinCategory == UEdGraphSchema_K2::PC_SoftObject;
		if (bObjectLike && NewPinType.PinSubCategoryObject.IsValid())
		{
			if (const UClass* ClassObject = Cast<UClass>(NewPinType.PinSubCategoryObject.Get()))
			{
				if (ClassObject->IsChildOf(AActor::StaticClass()))
				{
					Variable.PropertyFlags |= CPF_DisableEditOnTemplate;
				}
				else
				{
					Variable.PropertyFlags &= ~CPF_DisableEditOnTemplate;
				}
			}
		}
		ReconstructLocalVariableNodes(Graph, Variable.VarName);
	}

FString ReplicationToString(const FBPVariableDescription& Variable){
		const bool bReplicated = (Variable.PropertyFlags & CPF_Net) != 0;
		if (!bReplicated)
		{
			return TEXT("none");
		}
		if (Variable.RepNotifyFunc != NAME_None || (Variable.PropertyFlags & CPF_RepNotify) != 0)
		{
			return TEXT("rep_notify");
		}
		return TEXT("replicated");
	}

TSharedPtr<FJsonObject> DescribeMemberVariable(UBlueprint* Blueprint, const FBPVariableDescription& Variable, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		const auto Wants = [Fields](const TCHAR* Field) { return !Fields || Fields->Matches(Field); };
		if (Wants(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Variable.VarName.ToString());
		}
		if (Wants(TEXT("type")))
		{
			Json->SetStringField(TEXT("type"), FUnrealMCPUtils::PinTypeToString(Variable.VarType));
		}
		if (Wants(TEXT("container")))
		{
			Json->SetStringField(TEXT("container"), FUnrealMCPUtils::ContainerTypeToString(Variable.VarType));
		}
		if (Variable.VarType.IsMap() && Wants(TEXT("value_type")))
		{
			Json->SetStringField(TEXT("value_type"), FUnrealMCPUtils::TerminalTypeToString(Variable.VarType.PinValueType));
		}
		if (Wants(TEXT("inherited")))
		{
			Json->SetBoolField(TEXT("inherited"), false);
		}
		if (Wants(TEXT("default_value")))
		{
			Json->SetStringField(TEXT("default_value"), Variable.DefaultValue);
		}
		if (Wants(TEXT("category")))
		{
			Json->SetStringField(TEXT("category"), Variable.Category.ToString());
		}
		if (Wants(TEXT("tooltip")))
		{
			FString Tooltip;
			if (Variable.HasMetaData(FBlueprintMetadata::MD_Tooltip))
			{
				Tooltip = Variable.GetMetaData(FBlueprintMetadata::MD_Tooltip);
			}
			Json->SetStringField(TEXT("tooltip"), Tooltip);
		}
		if (Wants(TEXT("instance_editable")))
		{
			Json->SetBoolField(TEXT("instance_editable"), (Variable.PropertyFlags & CPF_DisableEditOnInstance) == 0);
		}
		if (Wants(TEXT("blueprint_read_only")))
		{
			Json->SetBoolField(TEXT("blueprint_read_only"), (Variable.PropertyFlags & CPF_BlueprintReadOnly) != 0);
		}
		if (Wants(TEXT("replication")))
		{
			Json->SetStringField(TEXT("replication"), ReplicationToString(Variable));
		}
		if (Wants(TEXT("rep_notify")))
		{
			Json->SetStringField(TEXT("rep_notify"), Variable.RepNotifyFunc.IsNone() ? FString() : Variable.RepNotifyFunc.ToString());
		}

		if (!Wants(TEXT("cdo_value")))
		{
			return Json;
		}
		UClass* GeneratedClass = nullptr;
		if (Blueprint)
		{
			GeneratedClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
		}
		UObject* CDO = GeneratedClass ? GeneratedClass->GetDefaultObject() : nullptr;
		if (CDO)
		{
			TSharedPtr<FJsonValue> Value;
			FString PropError;
			if (FUnrealMCPUtils::EditablePropertyToJson(CDO, Variable.VarName.ToString(), Value, PropError) && Value.IsValid())
			{
				Json->SetField(TEXT("cdo_value"), Value);
			}
		}
		return Json;
	}

FBPVariableDescription* FindMemberVariable(UBlueprint* Blueprint, const FName Name){
		if (!Blueprint || Name.IsNone())
		{
			return nullptr;
		}
		const int32 Index = FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, Name);
		return Index == INDEX_NONE ? nullptr : &Blueprint->NewVariables[Index];
	}

TArray<FString> VariableCandidates(UBlueprint* Blueprint, UEdGraph* Graph){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
		{
			Names.AddUnique(Variable.VarName.ToString());
		}
		if (Graph)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (const UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					for (const FBPVariableDescription& Variable : Entry->LocalVariables)
					{
						Names.AddUnique(Variable.VarName.ToString());
					}
				}
			}
		}
		if (UClass* Parent = Blueprint->ParentClass)
		{
			for (TFieldIterator<FProperty> It(Parent); It; ++It)
			{
				Names.AddUnique(It->GetName());
			}
		}
		return Names;
	}

TArray<FString> CustomEventCandidates(UBlueprint* Blueprint);

TArray<FString> CallableCandidates(UBlueprint* Blueprint){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (const FString& Name : GraphCandidates(Blueprint->FunctionGraphs))
		{
			Names.AddUnique(Name);
		}
		for (const FString& Name : GraphCandidates(Blueprint->MacroGraphs))
		{
			Names.AddUnique(Name);
		}
		for (const FString& Name : CustomEventCandidates(Blueprint))
		{
			Names.AddUnique(Name);
		}
		return Names;
	}

TArray<FString> CustomEventCandidates(UBlueprint* Blueprint){
		TArray<FString> Names;
		if (!Blueprint)
		{
			return Names;
		}
		for (UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			if (!Graph)
			{
				continue;
			}
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (const UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node))
				{
					Names.AddUnique(Event->CustomFunctionName.ToString());
				}
			}
		}
		return Names;
	}

void ApplyMemberVariableType(UBlueprint* Blueprint, FBPVariableDescription& Variable, const FEdGraphPinType& NewPinType){
		if (!Blueprint || Variable.VarType == NewPinType)
		{
			return;
		}
		Blueprint->Modify();
		const bool bBecameBoolean = Variable.VarType.PinCategory != UEdGraphSchema_K2::PC_Boolean && NewPinType.PinCategory == UEdGraphSchema_K2::PC_Boolean;
		const bool bBecameNotBoolean = Variable.VarType.PinCategory == UEdGraphSchema_K2::PC_Boolean && NewPinType.PinCategory != UEdGraphSchema_K2::PC_Boolean;
		const bool bObjectLike = NewPinType.PinCategory == UEdGraphSchema_K2::PC_Object
			|| NewPinType.PinCategory == UEdGraphSchema_K2::PC_Interface
			|| NewPinType.PinCategory == UEdGraphSchema_K2::PC_SoftObject;
		if (bObjectLike)
		{
			if (const UClass* ClassObject = Cast<UClass>(NewPinType.PinSubCategoryObject.Get()))
			{
				if (ClassObject->IsChildOf(AActor::StaticClass()))
				{
					Variable.PropertyFlags |= CPF_DisableEditOnTemplate;
				}
				else
				{
					Variable.PropertyFlags &= ~CPF_DisableEditOnTemplate;
				}
			}
		}
		else
		{
			Variable.PropertyFlags &= ~CPF_DisableEditOnTemplate;
		}
		if (bBecameBoolean || bBecameNotBoolean)
		{
			Variable.FriendlyName = FName::NameToDisplayString(Variable.VarName.ToString(), bBecameBoolean);
		}
		Variable.VarType = NewPinType;
		Variable.DefaultValue.Empty();
		if (Variable.VarType.IsSet() || Variable.VarType.IsMap())
		{
			Variable.PropertyFlags &= ~CPF_Net;
			Variable.PropertyFlags &= ~CPF_RepNotify;
			Variable.RepNotifyFunc = NAME_None;
			Variable.ReplicationCondition = COND_None;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		TArray<UEdGraph*> Graphs;
		Graphs.Append(Blueprint->UbergraphPages);
		Graphs.Append(Blueprint->FunctionGraphs);
		Graphs.Append(Blueprint->MacroGraphs);
		for (UEdGraph* Graph : Graphs)
		{
			if (!Graph)
			{
				continue;
			}
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node);
				if (VariableNode
					&& !VariableNode->VariableReference.IsLocalScope()
					&& VariableNode->VariableReference.GetMemberName() == Variable.VarName)
				{
					Schema->ReconstructNode(*VariableNode, true);
				}
			}
		}
	}

bool GraphHasDataPins(UK2Node_EditablePinBase* Node, EEdGraphPinDirection Direction){
		if (!Node)
		{
			return false;
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != Direction || Pin->bOrphanedPin)
			{
				continue;
			}
			if (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UK2Node_Event::DelegateOutputName)
			{
				continue;
			}
			return true;
		}
		return false;
	}

bool FunctionGraphHasDataPins(UEdGraph* Graph){
		if (GraphHasDataPins(FindGraphEntry(Graph), EGPD_Output))
		{
			return true;
		}
		TArray<UK2Node_EditablePinBase*> Results;
		FindGraphResults(Graph, Results);
		for (UK2Node_EditablePinBase* Result : Results)
		{
			if (GraphHasDataPins(Result, EGPD_Input))
			{
				return true;
			}
		}
		return false;
	}

FString RepNotifyName(const FName VarName){
		return FString::Printf(TEXT("OnRep_%s"), *VarName.ToString());
	}
}
