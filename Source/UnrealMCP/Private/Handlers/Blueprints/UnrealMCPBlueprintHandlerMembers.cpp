// Methods split out of UnrealMCPBlueprintHandler.cpp as an independent translation unit.
#include "Handlers/Blueprints/UnrealMCPBlueprintHandler.h"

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
#include "Handlers/Blueprints/UnrealMCPBlueprintHandlerShared.h"

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListVariables(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	int32 Offset = 0;
	int32 Limit = 200;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 200, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	static const TArray<FString> VariableFields = {
		TEXT("name"),
		TEXT("type"),
		TEXT("container"),
		TEXT("value_type"),
		TEXT("inherited"),
		TEXT("default_value"),
		TEXT("category"),
		TEXT("tooltip"),
		TEXT("instance_editable"),
		TEXT("blueprint_read_only"),
		TEXT("replication"),
		TEXT("rep_notify"),
		TEXT("cdo_value"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), VariableFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TArray<TSharedPtr<FJsonValue>> Variables;
	const int32 End = Limit > 0 ? FMath::Min(Blueprint->NewVariables.Num(), Offset + Limit) : Blueprint->NewVariables.Num();
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Variables.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeMemberVariable(Blueprint, Blueprint->NewVariables[Index], &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("variables"), Variables);
	Payload->SetNumberField(TEXT("variables_total"), Blueprint->NewVariables.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("count"), Variables.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Blueprint->NewVariables.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FString TypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (VarName.IsEmpty() || TypeName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name and type are required"));
	}

	FEdGraphPinType PinType;
	if (!FUnrealMCPUtils::ParsePinType(
		TypeName,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("container")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("value_type")),
		PinType,
		Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FString DefaultValue = FUnrealMCPUtils::GetStringParam(Params, TEXT("default_value"));
	if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, *VarName, PinType, DefaultValue))
	{
		return FUnrealMCPResult::Error(TEXT("AddVariableFailed"), TEXT("Failed to add variable; it may already exist or mask a parent property"));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), VarName);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (VarName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	bool bFound = false;
	bool bIsDispatcher = false;
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		if (Variable.VarName == *VarName)
		{
			bFound = true;
			bIsDispatcher = Variable.VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate;
			break;
		}
	}
	if (!bFound)
	{
		return FUnrealMCPResult::Error(
			TEXT("VariableNotFound"),
			FString::Printf(TEXT("Variable '%s' is not declared on this Blueprint (inherited variables cannot be removed)"), *VarName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("variable"),
				VarName,
				FUnrealMCPUtils::SuggestNameMatches(
					_BlueprintHandler::VariableCandidates(Blueprint),
					VarName,
					5)));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bIsDispatcher)
	{
		_BlueprintHandler::RemoveDispatcherNodes(Blueprint, *VarName);
		if (UEdGraph* Graph = FBlueprintEditorUtils::GetDelegateSignatureGraphByName(Blueprint, *VarName))
		{
			FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
		}
	}
	FBlueprintEditorUtils::RemoveMemberVariable(Blueprint, *VarName);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("removed"), VarName);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetVariableDefault(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (VarName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	UClass* GeneratedClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
	UObject* CDO = GeneratedClass ? GeneratedClass->GetDefaultObject() : nullptr;
	if (!CDO)
	{
		return FUnrealMCPResult::Error(TEXT("NotCompiled"), TEXT("Blueprint has no generated class; compile it first"));
	}

	TSharedPtr<FJsonObject> Values = MakeShared<FJsonObject>();
	if (Params->HasTypedField<EJson::String>(TEXT("value")))
	{
		Values->SetStringField(VarName, FUnrealMCPUtils::GetStringParam(Params, TEXT("value")));
	}
	else if (Params->HasField(TEXT("value")))
	{
		Values->SetField(VarName, Params->Values.FindRef(TEXT("value")));
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("value is required"));
	}

	if (!FUnrealMCPUtils::PatchEditableObjectProperties(CDO, Values, Error, nullptr, true))
	{
		return _BlueprintHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(CDO, Values, Error, nullptr))
	{
		return _BlueprintHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
	}

	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), VarName);
	const bool bCompile = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
	if (bCompile)
	{
		Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(Blueprint));
	}
	return FUnrealMCPUtils::FinishAssetWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListLocalVariables(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	UEdGraph* Graph = nullptr;
	UK2Node_FunctionEntry* Entry = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveFunctionLocalScope(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("function")), Graph, Entry, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("function"), Graph->GetName());
	Payload->SetArrayField(TEXT("variables"), _BlueprintHandler::DescribeLocalVariables(Entry));
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("variables"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddLocalVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	UEdGraph* Graph = nullptr;
	UK2Node_FunctionEntry* Entry = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveFunctionLocalScope(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("function")), Graph, Entry, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const FString TypeName = FUnrealMCPUtils::GetStringParam(Params, TEXT("type"));
	if (VarName.IsEmpty() || TypeName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name and type are required"));
	}
	if (!_BlueprintHandler::IsLocalVariableNameFree(Blueprint, Graph, Entry, VarName, NAME_None, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FEdGraphPinType PinType;
	if (!FUnrealMCPUtils::ParsePinType(
		TypeName,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("container")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("value_type")),
		PinType,
		Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FString DefaultValue = FUnrealMCPUtils::GetStringParam(Params, TEXT("default_value"));
	if (!FBlueprintEditorUtils::AddLocalVariable(Blueprint, Graph, *VarName, PinType, DefaultValue))
	{
		return FUnrealMCPResult::Error(TEXT("AddVariableFailed"), TEXT("Failed to add local variable"));
	}

	FBPVariableDescription* Added = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, *VarName);
	if (!Added)
	{
		return FUnrealMCPResult::Error(TEXT("AddVariableFailed"), TEXT("Failed to add local variable"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeLocalVariable(*Added);
	Payload->SetStringField(TEXT("function"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetLocalVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	UEdGraph* Graph = nullptr;
	UK2Node_FunctionEntry* Entry = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveFunctionLocalScope(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("function")), Graph, Entry, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (VarName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	FBPVariableDescription* Variable = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, *VarName, &Entry);
	if (!Variable || !Entry)
	{
		return FUnrealMCPResult::Error(
			TEXT("VariableNotFound"),
			FString::Printf(TEXT("Local variable '%s' not found"), *VarName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("variable"),
				VarName,
				FUnrealMCPUtils::SuggestNameMatches(
					_BlueprintHandler::VariableCandidates(Blueprint, Graph),
					VarName,
					5)));
	}

	const bool bHasNewNameField = Params->HasField(TEXT("new_name"));
	const bool bHasTypeField = Params->HasField(TEXT("type"));
	const bool bHasDefault = Params->HasField(TEXT("default_value"));
	if (!bHasNewNameField && !bHasTypeField && !bHasDefault)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name, type, or default_value is required"));
	}

	bool bRename = false;
	FString NewName;
	if (bHasNewNameField)
	{
		if (!Params->TryGetStringField(TEXT("new_name"), NewName))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
		}
		NewName = NewName.TrimStartAndEnd();
		if (NewName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
		}
		if (NewName != Variable->VarName.ToString())
		{
			if (!_BlueprintHandler::IsLocalVariableNameFree(Blueprint, Graph, Entry, NewName, Variable->VarName, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
			bRename = true;
		}
	}

	bool bChangeType = false;
	FEdGraphPinType NewPinType;
	if (bHasTypeField)
	{
		FString TypeName;
		if (!Params->TryGetStringField(TEXT("type"), TypeName) || TypeName.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type must be a non-empty string"));
		}
		if (!FUnrealMCPUtils::ParsePinType(
			TypeName,
			FUnrealMCPUtils::GetStringParam(Params, TEXT("container")),
			FUnrealMCPUtils::GetStringParam(Params, TEXT("value_type")),
			NewPinType,
			Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidType"), Error);
		}
		bChangeType = Variable->VarType != NewPinType;
	}

	FString DefaultValue;
	if (bHasDefault && !Params->TryGetStringField(TEXT("default_value"), DefaultValue))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("default_value must be a string"));
	}

	if (!bRename && !bChangeType && !bHasDefault)
	{
		TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeLocalVariable(*Variable);
		Payload->SetStringField(TEXT("function"), Graph->GetName());
		return FUnrealMCPResult::Ok(Payload);
	}

	UFunction* Function = nullptr;
	if (bRename || bChangeType)
	{
		Function = _BlueprintHandler::FindGraphFunction(Entry);
		if (!Function)
		{
			return FUnrealMCPResult::Error(TEXT("NotCompiled"), TEXT("Function is not on the skeleton class; compile the Blueprint first"));
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FName CurrentName = Variable->VarName;
	if (bRename)
	{
		FBlueprintEditorUtils::RenameLocalVariable(Blueprint, Function, CurrentName, *NewName);
		CurrentName = *NewName;
		Variable = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, CurrentName, &Entry);
		if (!Variable || !Entry)
		{
			return FUnrealMCPResult::Error(TEXT("RenameFailed"), FString::Printf(TEXT("Failed to rename local variable to '%s'"), *NewName));
		}
	}
	if (bChangeType)
	{
		_BlueprintHandler::ApplyLocalVariableType(Blueprint, Graph, Entry, *Variable, NewPinType);
	}
	if (bHasDefault)
	{
		Blueprint->Modify();
		Entry->Modify();
		Variable->DefaultValue = DefaultValue;
	}

	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeLocalVariable(*Variable);
	Payload->SetStringField(TEXT("function"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveLocalVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	UEdGraph* Graph = nullptr;
	UK2Node_FunctionEntry* Entry = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveFunctionLocalScope(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("function")), Graph, Entry, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (VarName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (!FBlueprintEditorUtils::FindLocalVariable(Blueprint, Graph, *VarName, &Entry) || !Entry)
	{
		return FUnrealMCPResult::Error(
			TEXT("VariableNotFound"),
			FString::Printf(TEXT("Local variable '%s' not found"), *VarName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("variable"),
				VarName,
				FUnrealMCPUtils::SuggestNameMatches(
					_BlueprintHandler::VariableCandidates(Blueprint, Graph),
					VarName,
					5)));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FName Name(*VarName);
	Blueprint->Modify();
	Entry->Modify();
	Entry->LocalVariables.RemoveAll([&Name](const FBPVariableDescription& Item)
	{
		return Item.VarName == Name;
	});
	FBlueprintEditorUtils::RemoveVariableNodes(Blueprint, Name, true, Graph);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("function"), Graph->GetName());
	Payload->SetStringField(TEXT("removed"), VarName);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListComponents(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TArray<TSharedPtr<FJsonValue>> Components;
	CollectScsNodes(Blueprint, false, Components);

	UBlueprint* ParentBP = UBlueprint::GetBlueprintFromClass(Blueprint->ParentClass);
	while (ParentBP)
	{
		CollectScsNodes(ParentBP, true, Components);
		ParentBP = UBlueprint::GetBlueprintFromClass(ParentBP->ParentClass);
	}
	if (_BlueprintHandler::IsActorBlueprint(Blueprint) && !_BlueprintHandler::HasGeneratedClass(Blueprint))
	{
		if (!_BlueprintHandler::CompileForActorClass(Blueprint, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
		}
	}
	_BlueprintHandler::CollectNativeComponents(Blueprint, Components);
	for (UActorComponent* Template : Blueprint->ComponentTemplates)
	{
		if (!Template)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Template->GetName());
		Json->SetStringField(TEXT("class"), Template->GetClass() ? Template->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("parent"), FString());
		Json->SetBoolField(TEXT("inherited"), false);
		Json->SetBoolField(TEXT("native"), false);
		Json->SetBoolField(TEXT("construction"), true);
		Json->SetBoolField(TEXT("is_root"), false);
		Json->SetBoolField(TEXT("is_default_root"), false);
		Json->SetStringField(TEXT("socket"), FString());
		Json->SetStringField(TEXT("category"), FString());
		Components.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Page = FUnrealMCPUtils::PageJsonValues(Components, Offset, Limit, &Total);
	const int32 EffectiveOffset = FMath::Min(Offset, Total);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("components"), Page);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddComponent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->SimpleConstructionScript)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("Blueprint has no SimpleConstructionScript (not an Actor Blueprint)"));
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	UClass* ComponentClass = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveComponentAsset(Params, ComponentClass, Asset, false, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	USCS_Node* NewNode = Blueprint->SimpleConstructionScript->CreateNode(ComponentClass, ComponentName.IsEmpty() ? NAME_None : FName(*ComponentName));
	if (!NewNode)
	{
		return FUnrealMCPResult::Error(TEXT("AddComponentFailed"), TEXT("Failed to create SCS node"));
	}

	const FString AttachTo = FUnrealMCPUtils::GetStringParam(Params, TEXT("attach_to"));
	if (!AttachTo.IsEmpty())
	{
		if (USCS_Node* ParentNode = Blueprint->SimpleConstructionScript->FindSCSNode(*AttachTo))
		{
			ParentNode->AddChildNode(NewNode);
		}
		else
		{
			Blueprint->SimpleConstructionScript->AddNode(NewNode);
			bool bInherited = false;
			if (UActorComponent* ParentTarget = Cast<UActorComponent>(ResolvePropertyTarget(Blueprint, AttachTo, false, bInherited, Error)))
			{
				if (USceneComponent* SceneParent = Cast<USceneComponent>(ParentTarget))
				{
					NewNode->SetParent(SceneParent);
				}
			}
		}
	}
	else
	{
		Blueprint->SimpleConstructionScript->AddNode(NewNode);
	}
	if (!_BlueprintHandler::AssignComponentAsset(NewNode->ComponentTemplate, Asset, Code, Error))
	{
		Blueprint->SimpleConstructionScript->RemoveNode(NewNode);
		return FUnrealMCPResult::Error(Code, Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), NewNode->GetVariableName().ToString());
	Payload->SetStringField(TEXT("class"), ComponentClass->GetPathName());
	if (Asset)
	{
		Payload->SetStringField(TEXT("asset"), Asset->GetPathName());
	}
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveComponent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->SimpleConstructionScript)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("Blueprint has no SimpleConstructionScript"));
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	USCS_Node* Node = Blueprint->SimpleConstructionScript->FindSCSNode(*ComponentName);
	if (!Node)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), TEXT("Component is inherited or missing; inherited components cannot be deleted"));
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->SimpleConstructionScript->RemoveNode(Node);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("removed"), ComponentName);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListComponentSockets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (_BlueprintHandler::IsActorBlueprint(Blueprint) && !_BlueprintHandler::HasGeneratedClass(Blueprint))
	{
		if (!_BlueprintHandler::CompileForActorClass(Blueprint, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
		}
	}
	_BlueprintHandler::ComponentSource Source;
	if (!_BlueprintHandler::ResolveComponentSource(Blueprint, Name, Source))
	{
		return FUnrealMCPResult::Error(Source.Code, Source.Error);
	}
	const USceneComponent* Scene = Cast<USceneComponent>(Source.Template);
	if (!Scene)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotMovable"), TEXT("Only a scene component has sockets"));
	}
	TArray<TSharedPtr<FJsonValue>> Sockets;
	_BlueprintHandler::AppendSockets(Scene, Sockets);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetArrayField(TEXT("sockets"), Sockets);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("sockets"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleDuplicateComponent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->SimpleConstructionScript)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("Blueprint has no SimpleConstructionScript (not an Actor Blueprint)"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	FString NewName;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	if (bHasNewName && NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
	}
	if (!NewName.IsEmpty())
	{
		FKismetNameValidator Validator(Blueprint);
		const EValidatorResult Result = Validator.IsValid(NewName);
		if (Result != EValidatorResult::Ok)
		{
			const bool bInUse = Result == EValidatorResult::AlreadyInUse || Result == EValidatorResult::LocallyInUse;
			return FUnrealMCPResult::Error(bInUse ? TEXT("NameInUse") : TEXT("InvalidRequest"), INameValidatorInterface::GetErrorString(NewName, Result));
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (_BlueprintHandler::NeedsActorClass(Blueprint, Name) && !_BlueprintHandler::CompileForActorClass(Blueprint, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	_BlueprintHandler::ComponentSource Source;
	if (!_BlueprintHandler::ResolveComponentSource(Blueprint, Name, Source))
	{
		return FUnrealMCPResult::Error(Source.Code, Source.Error);
	}

	USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
	USCS_Node* ParentScs = nullptr;
	UActorComponent* NativeParent = nullptr;
	bool bResetScale = false;
	if (Source.LocalNode)
	{
		if (Source.LocalNode == _BlueprintHandler::FindLocalSceneRoot(SCS))
		{
			ParentScs = Source.LocalNode;
			bResetScale = true;
		}
		else
		{
			ParentScs = SCS->FindParentNode(Source.LocalNode);
		}
	}
	else if (Source.InheritedNode)
	{
		const FName ParentName = Source.InheritedNode->ParentComponentOrVariableName;
		if (!ParentName.IsNone())
		{
			ParentScs = SCS->FindSCSNode(ParentName);
			if (!ParentScs)
			{
				ParentScs = _BlueprintHandler::FindScsNodeInParents(Blueprint, ParentName);
			}
			if (!ParentScs)
			{
				NativeParent = _BlueprintHandler::FindNativeComponent(Blueprint, ParentName);
			}
		}
	}

	TArray<_BlueprintHandler::CloneSpec> Specs;
	FString CloneCode;
	if (!_BlueprintHandler::CollectCloneSpecs(Blueprint, Source, Specs, CloneCode, Error))
	{
		return FUnrealMCPResult::Error(CloneCode, Error);
	}
	const bool bClearRootSocket = bResetScale;
	TArray<USCS_Node*> Created;
	if (!_BlueprintHandler::CreateCloneNodes(SCS, Specs, NewName, ParentScs, Cast<USceneComponent>(NativeParent), bResetScale, bClearRootSocket, Created, CloneCode, Error))
	{
		return FUnrealMCPResult::Error(CloneCode, Error);
	}
	USCS_Node* ParentNode = SCS->FindParentNode(Created[0]);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::ComponentNodeToJson(Created[0], ParentNode, false);
	_BlueprintHandler::AddCloneNames(Created, Payload);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleCopyComponent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const FString TargetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("target")).TrimStartAndEnd();
	if (TargetPath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("target is required"));
	}
	TSharedPtr<FJsonObject> TargetParams = MakeShared<FJsonObject>();
	TargetParams->SetStringField(TEXT("path"), TargetPath);
	UBlueprint* TargetBlueprint = LoadBlueprint(TargetParams, Error);
	if (!TargetBlueprint)
	{
		return LoadFailed(Error);
	}
	if (TargetBlueprint == Blueprint)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Use blueprint_duplicate_component to copy a component inside the same Blueprint"));
	}
	if (!TargetBlueprint->SimpleConstructionScript)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("Target Blueprint has no SimpleConstructionScript"));
	}
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	const bool bHasAttach = Params->HasField(TEXT("attach_to"));
	FString NewName;
	FString AttachTo;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	if (bHasAttach && !Params->TryGetStringField(TEXT("attach_to"), AttachTo))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attach_to must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	AttachTo = AttachTo.TrimStartAndEnd();
	if (bHasNewName && NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
	}
	if (bHasAttach && AttachTo.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attach_to is empty"));
	}
	if (!NewName.IsEmpty())
	{
		FKismetNameValidator Validator(TargetBlueprint);
		const EValidatorResult Result = Validator.IsValid(NewName);
		if (Result != EValidatorResult::Ok)
		{
			const bool bInUse = Result == EValidatorResult::AlreadyInUse || Result == EValidatorResult::LocallyInUse;
			return FUnrealMCPResult::Error(bInUse ? TEXT("NameInUse") : TEXT("InvalidRequest"), INameValidatorInterface::GetErrorString(NewName, Result));
		}
	}

	USCS_Node* ParentScs = nullptr;
	UActorComponent* NativeParent = nullptr;
	if (!AttachTo.IsEmpty())
	{
		USimpleConstructionScript* TargetSCS = TargetBlueprint->SimpleConstructionScript;
		ParentScs = TargetSCS->FindSCSNode(*AttachTo);
		if (!ParentScs)
		{
			ParentScs = _BlueprintHandler::FindScsNodeInParents(TargetBlueprint, *AttachTo);
		}
		if (!ParentScs)
		{
			NativeParent = _BlueprintHandler::FindNativeComponent(TargetBlueprint, *AttachTo);
		}
		if (!ParentScs && !NativeParent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), FString::Printf(TEXT("Parent component '%s' not found"), *AttachTo));
		}
		UClass* ParentClass = ParentScs ? ParentScs->ComponentClass : NativeParent->GetClass();
		if (!ParentClass || !ParentClass->IsChildOf(USceneComponent::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotMovable"), TEXT("Parent component is not a scene component"));
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(TargetBlueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (_BlueprintHandler::NeedsActorClass(Blueprint, Name) && !_BlueprintHandler::CompileForActorClass(Blueprint, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	_BlueprintHandler::ComponentSource Source;
	if (!_BlueprintHandler::ResolveComponentSource(Blueprint, Name, Source))
	{
		return FUnrealMCPResult::Error(Source.Code, Source.Error);
	}

	TArray<_BlueprintHandler::CloneSpec> Specs;
	FString CloneCode;
	if (!_BlueprintHandler::CollectCloneSpecs(Blueprint, Source, Specs, CloneCode, Error))
	{
		return FUnrealMCPResult::Error(CloneCode, Error);
	}
	USimpleConstructionScript* TargetSCS = TargetBlueprint->SimpleConstructionScript;
	TArray<USCS_Node*> Created;
	if (!_BlueprintHandler::CreateCloneNodes(TargetSCS, Specs, NewName, ParentScs, Cast<USceneComponent>(NativeParent), false, true, Created, CloneCode, Error))
	{
		return FUnrealMCPResult::Error(CloneCode, Error);
	}
	USCS_Node* ParentNode = TargetSCS->FindParentNode(Created[0]);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::ComponentNodeToJson(Created[0], ParentNode, false);
	Payload->SetStringField(TEXT("source"), Blueprint->GetPathName());
	_BlueprintHandler::AddCloneNames(Created, Payload);
	return FinishBlueprintWrite(TargetBlueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddConstructionComponent(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UClass* ComponentClass = nullptr;
	UObject* Asset = nullptr;
	FString Code;
	if (!_BlueprintHandler::ResolveComponentAsset(Params, ComponentClass, Asset, true, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString GraphName = FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")).TrimStartAndEnd();
	UEdGraph* Graph = nullptr;
	if (GraphName.IsEmpty())
	{
		Graph = _BlueprintHandler::FindConstructionScriptGraph(Blueprint);
		if (!Graph)
		{
			return _BlueprintHandler::GraphNotFoundError(
				Blueprint, TEXT("UserConstructionScript"), TEXT("Construction script was not found"));
		}
	}
	else
	{
		Graph = _BlueprintHandler::FindGraphByName(Blueprint, GraphName, Error);
		if (!Graph)
		{
			return _BlueprintHandler::GraphNotFoundError(Blueprint, GraphName, Error);
		}
		if (!_BlueprintHandler::IsConstructionScript(Graph))
		{
			return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Add Component can only be placed in the construction script"));
		}
	}
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!Blueprint->GeneratedClass && !_BlueprintHandler::CompileForActorClass(Blueprint, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	if (!Blueprint->GeneratedClass)
	{
		return FUnrealMCPResult::Error(TEXT("AddComponentFailed"), TEXT("Blueprint has no generated class"));
	}

	UK2Node_AddComponent* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_AddComponent>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[ComponentClass, Blueprint](UK2Node_AddComponent* Node)
		{
			if (!Node)
			{
				return;
			}
			UFunction* AddComponentFunc = FindFieldChecked<UFunction>(AActor::StaticClass(), UK2Node_AddComponent::GetAddComponentFunctionName());
			Node->FunctionReference.SetFromField<UFunction>(AddComponentFunc, FBlueprintEditorUtils::IsActorBased(Blueprint));
			Node->TemplateType = ComponentClass;
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddComponentFailed"), TEXT("Failed to create Add Component node"));
	}
	if (Created->Pins.Num() == 0)
	{
		Created->AllocateDefaultPins();
	}
	const FName TemplateName = _BlueprintHandler::MakeComponentTemplateName(Blueprint, Blueprint->GeneratedClass, ComponentClass);
	UActorComponent* Template = NewObject<UActorComponent>(Blueprint->GeneratedClass, ComponentClass, TemplateName, RF_ArchetypeObject | RF_Public | RF_Transactional);
	if (!Template)
	{
		FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
		return FUnrealMCPResult::Error(TEXT("AddComponentFailed"), TEXT("Failed to create component template"));
	}
	Blueprint->Modify();
	Blueprint->ComponentTemplates.Add(Template);
	UEdGraphPin* TemplatePin = Created->FindPin(TEXT("TemplateName"));
	if (!TemplatePin)
	{
		Blueprint->ComponentTemplates.Remove(Template);
		FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
		return FUnrealMCPResult::Error(TEXT("AddComponentFailed"), TEXT("Add Component node has no template pin"));
	}
	TemplatePin->DefaultValue = Template->GetName();
	if (!_BlueprintHandler::AssignComponentAsset(Template, Asset, Code, Error))
	{
		Blueprint->ComponentTemplates.Remove(Template);
		FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
		return FUnrealMCPResult::Error(Code, Error);
	}
	Created->ReconstructNode();

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("guid"), Created->NodeGuid.ToString());
	Payload->SetStringField(TEXT("template"), Template->GetName());
	Payload->SetStringField(TEXT("class"), ComponentClass->GetPathName());
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	if (Asset)
	{
		Payload->SetStringField(TEXT("asset"), Asset->GetPathName());
	}
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListComponentOverrides(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (_BlueprintHandler::IsActorBlueprint(Blueprint) && !_BlueprintHandler::HasGeneratedClass(Blueprint))
	{
		if (!_BlueprintHandler::CompileForActorClass(Blueprint, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
		}
	}
	_BlueprintHandler::ComponentSource Source;
	if (!_BlueprintHandler::ResolveComponentSource(Blueprint, Name, Source))
	{
		return FUnrealMCPResult::Error(Source.Code, Source.Error);
	}
	if (Source.LocalNode || Source.bConstruction)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotInherited"), TEXT("Only an inherited component has overrides"));
	}
	TArray<FString> Names;
	_BlueprintHandler::CollectDifferentProperties(Source.Template, Source.Archetype, Names);
	TArray<TSharedPtr<FJsonValue>> Properties;
	for (const FString& PropertyName : Names)
	{
		Properties.Add(MakeShareable(new FJsonValueString(PropertyName)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("native"), Source.bNative);
	Payload->SetArrayField(TEXT("properties"), Properties);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("properties"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleResetComponentOverride(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const bool bHasProperty = Params->HasField(TEXT("property"));
	FString PropertyName;
	if (bHasProperty && !Params->TryGetStringField(TEXT("property"), PropertyName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property must be a string"));
	}
	PropertyName = PropertyName.TrimStartAndEnd();
	if (bHasProperty && PropertyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is empty"));
	}
	if (_BlueprintHandler::NeedsActorClass(Blueprint, Name))
	{
		if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		if (!_BlueprintHandler::CompileForActorClass(Blueprint, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
		}
	}
	_BlueprintHandler::ComponentSource Source;
	if (!_BlueprintHandler::ResolveComponentSource(Blueprint, Name, Source))
	{
		return FUnrealMCPResult::Error(Source.Code, Source.Error);
	}
	if (Source.LocalNode || Source.bConstruction)
	{
		return FUnrealMCPResult::Error(TEXT("ComponentNotInherited"), TEXT("Only an inherited component has overrides"));
	}

	TArray<FString> Different;
	_BlueprintHandler::CollectDifferentProperties(Source.Template, Source.Archetype, Different);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("native"), Source.bNative);
	if (PropertyName.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> Properties;
		for (const FString& Item : Different)
		{
			Properties.Add(MakeShareable(new FJsonValueString(Item)));
		}
		Payload->SetArrayField(TEXT("properties"), Properties);
		if (Different.Num() == 0)
		{
			return FUnrealMCPResult::Ok(Payload);
		}
		if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		if (!Source.bNative && Source.bHasScsOverride && Source.InheritedNode)
		{
			if (UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(false))
			{
				Handler->RemoveOverridenComponentTemplate(FComponentKey(Source.InheritedNode));
			}
			return FinishBlueprintWrite(Blueprint, Params, Payload);
		}
		Source.Template->Modify();
		for (TFieldIterator<FProperty> It(Source.Template->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (Different.Contains((*It)->GetName()))
			{
				(*It)->CopyCompleteValue_InContainer(Source.Template, Source.Archetype);
			}
		}
		return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, Payload);
	}

	FString PropertyError;
	FProperty* Property = _BlueprintHandler::FindEditableProperty(Source.Template->GetClass(), PropertyName, PropertyError);
	if (!Property)
	{
		return FUnrealMCPResult::Error(PropertyError.Contains(TEXT("ambiguous")) ? TEXT("InvalidRequest") : TEXT("PropertyNotFound"), PropertyError);
	}
	if (!Different.Contains(Property->GetName()))
	{
		return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' is not overridden"), *Property->GetName()));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Source.Template->Modify();
	Property->CopyCompleteValue_InContainer(Source.Template, Source.Archetype);
	Payload->SetStringField(TEXT("property"), Property->GetName());
	TArray<FString> Remaining;
	_BlueprintHandler::CollectDifferentProperties(Source.Template, Source.Archetype, Remaining);
	if (Remaining.Num() == 0 && !Source.bNative && Source.bHasScsOverride && Source.InheritedNode)
	{
		if (UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(false))
		{
			Handler->RemoveOverridenComponentTemplate(FComponentKey(Source.InheritedNode));
		}
		return FinishBlueprintWrite(Blueprint, Params, Payload);
	}
	return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetClassSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	return FUnrealMCPResult::Ok(_BlueprintHandler::DescribeClassSettings(Blueprint));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetClassSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const bool bHasParent = Params->HasField(TEXT("parent_class"));
	const bool bHasDescription = Params->HasField(TEXT("description"));
	const bool bHasCategory = Params->HasField(TEXT("category"));
	const bool bHasDisplayName = Params->HasField(TEXT("display_name"));
	const bool bHasNamespace = Params->HasField(TEXT("namespace"));
	const bool bHasHideCategories = Params->HasField(TEXT("hide_categories"));
	const bool bHasCompileMode = Params->HasField(TEXT("compile_mode"));
	bool bHasAbstract = false;
	bool bAbstract = false;
	bool bHasDeprecated = false;
	bool bDeprecated = false;
	bool bHasConst = false;
	bool bConstClass = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("abstract"), bHasAbstract, bAbstract, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("deprecated"), bHasDeprecated, bDeprecated, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("const_class"), bHasConst, bConstClass, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	FString Description;
	FString Category;
	FString DisplayName;
	FString Namespace;
	FString CompileModeText;
	if ((bHasDescription && !Params->TryGetStringField(TEXT("description"), Description))
		|| (bHasCategory && !Params->TryGetStringField(TEXT("category"), Category))
		|| (bHasDisplayName && !Params->TryGetStringField(TEXT("display_name"), DisplayName))
		|| (bHasNamespace && !Params->TryGetStringField(TEXT("namespace"), Namespace))
		|| (bHasCompileMode && !Params->TryGetStringField(TEXT("compile_mode"), CompileModeText)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("description, category, display_name, namespace, and compile_mode must be strings"));
	}
	TArray<FString> HideCategories;
	if (bHasHideCategories)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(TEXT("hide_categories"), Values) || !Values)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("hide_categories must be an array of strings"));
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString CategoryName;
			if (!Value.IsValid() || !Value->TryGetString(CategoryName))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("hide_categories entries must be strings"));
			}
			CategoryName = CategoryName.TrimStartAndEnd();
			if (CategoryName.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("hide_categories entries cannot be empty"));
			}
			HideCategories.Add(CategoryName);
		}
	}
	EBlueprintCompileMode CompileMode = Blueprint->CompileMode;
	if (bHasCompileMode && !_BlueprintHandler::ParseCompileMode(CompileModeText, CompileMode, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UClass* NewParent = nullptr;
	bool bChangeParent = false;
	if (bHasParent)
	{
		if (!_BlueprintHandler::CanReparent(Blueprint))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("This Blueprint cannot change its parent class"));
		}
		FString ParentPath;
		if (!Params->TryGetStringField(TEXT("parent_class"), ParentPath) || ParentPath.TrimStartAndEnd().IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("parent_class cannot be empty"));
		}
		NewParent = FUnrealMCPUtils::ResolveClass(ParentPath.TrimStartAndEnd(), Error);
		if (!NewParent)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidParentClass"), Error);
		}
		bChangeParent = Blueprint->ParentClass != NewParent;
		if (bChangeParent)
		{
			if (!FKismetEditorUtilities::CanCreateBlueprintOfClass(NewParent))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidParentClass"), FString::Printf(TEXT("Cannot reparent to '%s'"), *NewParent->GetPathName()));
			}
			if (Blueprint->IsA<UWidgetBlueprint>() && !NewParent->IsChildOf(UUserWidget::StaticClass()))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidParentClass"), TEXT("A Widget Blueprint parent must be a UserWidget subclass"));
			}
			if (_BlueprintHandler::IsParentCycle(Blueprint, NewParent))
			{
				return FUnrealMCPResult::Error(TEXT("ParentCycle"), TEXT("The new parent is this Blueprint or one of its children"));
			}
			TArray<FString> SharedInterfaces;
			for (const FBPInterfaceDescription& DescriptionEntry : Blueprint->ImplementedInterfaces)
			{
				if (DescriptionEntry.Interface && NewParent->ImplementsInterface(DescriptionEntry.Interface))
				{
					SharedInterfaces.Add(DescriptionEntry.Interface->GetName());
				}
			}
			if (SharedInterfaces.Num() > 0)
			{
				return FUnrealMCPResult::Error(
					TEXT("ParentImplementsInterface"),
					FString::Printf(TEXT("The new parent already implements: %s"), *FString::Join(SharedInterfaces, TEXT(", "))));
			}
		}
	}

	const bool bChangeSettings = bHasDescription || bHasCategory || bHasDisplayName || bHasNamespace || bHasHideCategories || bHasCompileMode || bHasAbstract || bHasDeprecated || bHasConst;
	if (!bChangeParent && !bChangeSettings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one class setting is required"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Blueprint->Modify();
	if (bHasDescription)
	{
		Blueprint->BlueprintDescription = Description;
	}
	if (bHasCategory)
	{
		Blueprint->BlueprintCategory = Category;
	}
	if (bHasDisplayName)
	{
		Blueprint->BlueprintDisplayName = DisplayName;
	}
	if (bHasNamespace)
	{
		Blueprint->BlueprintNamespace = Namespace;
	}
	if (bHasHideCategories)
	{
		Blueprint->HideCategories = HideCategories;
	}
	if (bHasCompileMode)
	{
		Blueprint->CompileMode = CompileMode;
	}
	if (bHasAbstract)
	{
		Blueprint->bGenerateAbstractClass = bAbstract ? 1 : 0;
	}
	if (bHasDeprecated)
	{
		Blueprint->bDeprecate = bDeprecated ? 1 : 0;
	}
	if (bHasConst)
	{
		Blueprint->bGenerateConstClass = bConstClass ? 1 : 0;
	}
	if (bChangeParent)
	{
		if (USimpleConstructionScript* ConstructionScript = Blueprint->SimpleConstructionScript)
		{
			ConstructionScript->Modify();
			for (USCS_Node* Node : ConstructionScript->GetAllNodes())
			{
				if (Node)
				{
					Node->Modify();
				}
			}
		}
		Blueprint->ParentClass = NewParent;
		_BlueprintHandler::RefreshAfterReparent(Blueprint);
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeClassSettings(Blueprint));
}
