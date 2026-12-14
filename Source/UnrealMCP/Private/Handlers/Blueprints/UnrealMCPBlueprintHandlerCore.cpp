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

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	const FString ParentClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parent_class"), TEXT("/Script/Engine.Actor"));
	if (Path.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
	}

	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (!FUnrealMCPUtils::ParseAssetPath(Path, Parsed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidPath"), Error);
	}

	UClass* ParentClass = FUnrealMCPUtils::ResolveClass(ParentClassName, Error);
	if (!ParentClass)
	{
		return FUnrealMCPUtils::ClassNotFoundError(ParentClassName, Error);
	}
	if (!FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidParentClass"), FString::Printf(TEXT("Cannot create Blueprint of class %s"), *ParentClass->GetName()));
	}
	if (FPackageName::DoesPackageExist(Parsed.PackageName))
	{
		return FUnrealMCPResult::Error(TEXT("AlreadyExists"), FString::Printf(TEXT("Package already exists: %s"), *Parsed.PackageName));
	}

	UPackage* Package = CreatePackage(*Parsed.PackageName);
	if (!Package)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create package"));
	}

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
		ParentClass,
		Package,
		*Parsed.AssetName,
		_BlueprintHandler::ParseBlueprintType(FUnrealMCPUtils::GetStringParam(Params, TEXT("blueprint_type"))),
		UBlueprint::StaticClass(),
		UBlueprintGeneratedClass::StaticClass());
	if (!Blueprint)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("FKismetEditorUtilities::CreateBlueprint failed"));
	}

	FAssetRegistryModule::AssetCreated(Blueprint);
	return FinishBlueprintWrite(Blueprint, Params, nullptr, true);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), Blueprint->GetName());
	Payload->SetStringField(TEXT("blueprint_class"), Blueprint->GetClass()->GetName());
	Payload->SetStringField(TEXT("blueprint_type"), FUnrealMCPUtils::BlueprintTypeToString(static_cast<EBlueprintType>(Blueprint->BlueprintType)));
	if (const ULevelScriptBlueprint* LevelBlueprint = Cast<ULevelScriptBlueprint>(Blueprint))
	{
		const ULevel* Level = LevelBlueprint->GetTypedOuter<ULevel>();
		const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
		Payload->SetStringField(TEXT("level"), Package ? Package->GetName() : FString());
	}
	Payload->SetStringField(TEXT("parent_class"), Blueprint->ParentClass ? Blueprint->ParentClass->GetPathName() : FString());
	Payload->SetStringField(TEXT("generated_class"), Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetPathName() : FString());
	Payload->SetBoolField(TEXT("is_interface"), Blueprint->BlueprintType == BPTYPE_Interface);

	TArray<TSharedPtr<FJsonValue>> VariableNames;
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		VariableNames.Add(MakeShareable(new FJsonValueString(Variable.VarName.ToString())));
	}
	Payload->SetArrayField(TEXT("variables"), VariableNames);
	Payload->SetNumberField(TEXT("variables_total"), VariableNames.Num());

	TArray<TSharedPtr<FJsonValue>> Components;
	CollectScsNodes(Blueprint, false, Components);
	Payload->SetArrayField(TEXT("components"), Components);
	Payload->SetNumberField(TEXT("components_total"), Components.Num());

	TArray<TSharedPtr<FJsonValue>> FunctionNames;
	for (UEdGraph* Graph : Blueprint->FunctionGraphs)
	{
		if (Graph)
		{
			FunctionNames.Add(MakeShareable(new FJsonValueString(Graph->GetName())));
		}
	}
	Payload->SetArrayField(TEXT("functions"), FunctionNames);
	Payload->SetNumberField(TEXT("functions_total"), FunctionNames.Num());

	TArray<TSharedPtr<FJsonValue>> GraphNames;
	for (UEdGraph* Graph : Blueprint->UbergraphPages)
	{
		if (Graph)
		{
			GraphNames.Add(MakeShareable(new FJsonValueString(Graph->GetName())));
		}
	}
	Payload->SetArrayField(TEXT("graphs"), GraphNames);
	Payload->SetNumberField(TEXT("graphs_total"), GraphNames.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleCompile(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(Blueprint));
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	FString SaveCode = TEXT("SaveFailed");
	if (!FUnrealMCPUtils::CheckoutAndSave(Blueprint, bSave, Error, &SaveCode))
	{
		return FUnrealMCPResult::Error(SaveCode, Error);
	}
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), bSave);
	Payload->SetBoolField(TEXT("dirty"), Blueprint->GetOutermost() && Blueprint->GetOutermost()->IsDirty());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleDelete(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact Blueprint path is required"));
	}

	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (Blueprint->IsA<ULevelScriptBlueprint>())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("Level Blueprints are part of the map and cannot be deleted"));
	}
	return FUnrealMCPUtils::DeleteAssetObject(Blueprint);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString TargetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"), TEXT("Default"));
	const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	if (_BlueprintHandler::NeedsActorClass(Blueprint, TargetName) && !_BlueprintHandler::CompileForActorClass(Blueprint, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
	}
	bool bInherited = false;
	bool bNative = false;
	bool bConstruction = false;
	FString Code;
	UObject* Target = nullptr;
	if (TargetName.Equals(TEXT("Default"), ESearchCase::IgnoreCase) || TargetName.Equals(TEXT("CDO"), ESearchCase::IgnoreCase) || TargetName.IsEmpty())
	{
		UClass* GeneratedClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
		Target = GeneratedClass ? GeneratedClass->GetDefaultObject() : nullptr;
	}
	else
	{
		Target = ResolvePropertyTarget(Blueprint, TargetName, false, bInherited, Error, &bNative, &Code, &bConstruction);
	}
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("TargetNotFound") : Code, Error.IsEmpty() ? TEXT("Failed to resolve property target") : Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("target"), TargetName);
	Payload->SetBoolField(TEXT("inherited"), bInherited);
	Payload->SetBoolField(TEXT("native"), bNative);
	Payload->SetBoolField(TEXT("construction"), bConstruction);
	if (PropertyName.IsEmpty())
	{
		TSharedPtr<FJsonObject> Values;
		if (!FUnrealMCPUtils::EditableObjectToJson(Target, Values, Error))
		{
			return _BlueprintHandler::FailProperty(Error, TEXT("InvalidRequest"));
		}
		Payload->SetObjectField(TEXT("values"), Values);
	}
	else
	{
		TSharedPtr<FJsonValue> Value;
		if (!FUnrealMCPUtils::EditablePropertyToJson(Target, PropertyName, Value, Error))
		{
			return _BlueprintHandler::FailProperty(Error, TEXT("PropertyNotFound"));
		}
		Payload->SetField(TEXT("value"), Value);
		Payload->SetStringField(TEXT("property"), PropertyName);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetProperty(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString TargetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"), TEXT("Default"));
	TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (!Values.IsValid())
	{
		const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
		if (PropertyName.IsEmpty() || !Params->HasField(TEXT("value")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("values object, or property+value, is required"));
		}
		Values = MakeShared<FJsonObject>();
		Values->SetField(PropertyName, Params->Values.FindRef(TEXT("value")));
	}

	if (_BlueprintHandler::NeedsActorClass(Blueprint, TargetName))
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

	bool bInherited = false;
	bool bNative = false;
	bool bConstruction = false;
	FString Code;
	UObject* Target = nullptr;
	if (TargetName.Equals(TEXT("Default"), ESearchCase::IgnoreCase) || TargetName.Equals(TEXT("CDO"), ESearchCase::IgnoreCase) || TargetName.IsEmpty())
	{
		UClass* GeneratedClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
		Target = GeneratedClass ? GeneratedClass->GetDefaultObject() : nullptr;
		if (!Target)
		{
			Error = TEXT("Blueprint has no generated class; compile it first");
		}
	}
	else
	{
		Target = ResolvePropertyTarget(Blueprint, TargetName, true, bInherited, Error, &bNative, &Code, &bConstruction);
	}
	if (!Target)
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("TargetNotFound") : Code, Error);
	}

	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Target, Values, Error, nullptr, true))
	{
		return _BlueprintHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FUnrealMCPUtils::PatchEditableObjectProperties(Target, Values, Error, nullptr))
	{
		return _BlueprintHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
	}

	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("target"), TargetName);
	Payload->SetBoolField(TEXT("inherited"), bInherited);
	Payload->SetBoolField(TEXT("native"), bNative);
	Payload->SetBoolField(TEXT("construction"), bConstruction);
	const bool bCompile = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
	if (bCompile)
	{
		Payload->SetObjectField(TEXT("compile"), FUnrealMCPUtils::CompileBlueprint(Blueprint));
	}
	Payload->SetStringField(TEXT("path"), Blueprint->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetVariable(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString VarName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (VarName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	FBPVariableDescription* Variable = _BlueprintHandler::FindMemberVariable(Blueprint, *VarName);
	if (!Variable)
	{
		return FUnrealMCPResult::Error(
			TEXT("VariableNotFound"),
			FString::Printf(TEXT("Variable '%s' is not declared on this Blueprint"), *VarName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("variable"),
				VarName,
				FUnrealMCPUtils::SuggestNameMatches(
					_BlueprintHandler::VariableCandidates(Blueprint),
					VarName,
					5)));
	}

	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	const bool bHasType = Params->HasField(TEXT("type"));
	const bool bHasDefault = Params->HasField(TEXT("default_value"));
	const bool bHasCategory = Params->HasField(TEXT("category"));
	const bool bHasTooltip = Params->HasField(TEXT("tooltip"));
	const bool bHasReplication = Params->HasField(TEXT("replication"));
	bool bHasInstanceEditable = false;
	bool bInstanceEditable = false;
	bool bHasReadOnly = false;
	bool bReadOnly = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("instance_editable"), bHasInstanceEditable, bInstanceEditable, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("blueprint_read_only"), bHasReadOnly, bReadOnly, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasNewName && !bHasType && !bHasDefault && !bHasCategory && !bHasTooltip && !bHasReplication && !bHasInstanceEditable && !bHasReadOnly)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one field is required"));
	}

	FString NewName = VarName;
	if (bHasNewName)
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
		if (NewName != VarName)
		{
			FString Code;
			if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
			FKismetNameValidator Validator(Blueprint, *VarName);
			const EValidatorResult Result = Validator.IsValid(NewName);
			if (Result != EValidatorResult::Ok && Result != EValidatorResult::ExistingName)
			{
				const bool bInUse = Result == EValidatorResult::AlreadyInUse || Result == EValidatorResult::LocallyInUse;
				return FUnrealMCPResult::Error(
					bInUse ? TEXT("NameInUse") : TEXT("InvalidRequest"),
					INameValidatorInterface::GetErrorString(NewName, Result));
			}
		}
	}

	FEdGraphPinType NewPinType;
	bool bTypeChanges = false;
	if (bHasType)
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
		bTypeChanges = Variable->VarType != NewPinType;
	}

	FString DefaultValue;
	if (bHasDefault && !Params->TryGetStringField(TEXT("default_value"), DefaultValue))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("default_value must be a string"));
	}
	FString Category;
	if (bHasCategory && !Params->TryGetStringField(TEXT("category"), Category))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("category must be a string"));
	}
	FString Tooltip;
	if (bHasTooltip && !Params->TryGetStringField(TEXT("tooltip"), Tooltip))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tooltip must be a string"));
	}

	FString Replication;
	if (bHasReplication)
	{
		if (!Params->TryGetStringField(TEXT("replication"), Replication))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("replication must be a string"));
		}
		Replication = Replication.ToLower();
		if (Replication != TEXT("none") && Replication != TEXT("replicated") && Replication != TEXT("rep_notify"))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("replication must be none, replicated, or rep_notify"));
		}
	}

	const FEdGraphPinType& EffectiveType = bHasType ? NewPinType : Variable->VarType;
	if (bHasReplication && Replication != TEXT("none") && (EffectiveType.IsSet() || EffectiveType.IsMap()))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Maps and sets cannot be replicated"));
	}
	if (bHasReplication && Replication == TEXT("rep_notify"))
	{
		if (!_BlueprintHandler::ValidateRepNotify(Blueprint, *NewName, Error))
		{
			return FUnrealMCPResult::Error(TEXT("RepNotifyInvalid"), Error);
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bTypeChanges)
	{
		Variable = _BlueprintHandler::FindMemberVariable(Blueprint, *VarName);
		_BlueprintHandler::ApplyMemberVariableType(Blueprint, *Variable, NewPinType);
	}
	if (bHasDefault)
	{
		Variable = _BlueprintHandler::FindMemberVariable(Blueprint, *VarName);
		if (Variable)
		{
			Blueprint->Modify();
			Variable->DefaultValue = DefaultValue;
		}
	}
	if (NewName != VarName)
	{
		FBlueprintEditorUtils::RenameMemberVariable(Blueprint, *VarName, *NewName);
	}

	const FName FinalName(*NewName);
	if (bHasCategory)
	{
		const FText CategoryText = Category.IsEmpty() ? UEdGraphSchema_K2::VR_DefaultCategory : FText::FromString(Category);
		FBlueprintEditorUtils::SetBlueprintVariableCategory(Blueprint, FinalName, nullptr, CategoryText, true);
		if (FBPVariableDescription* Updated = _BlueprintHandler::FindMemberVariable(Blueprint, FinalName))
		{
			if (!Updated->Category.EqualTo(CategoryText))
			{
				Updated->Category = CategoryText;
			}
		}
	}
	if (bHasTooltip)
	{
		if (Tooltip.IsEmpty())
		{
			FBlueprintEditorUtils::RemoveBlueprintVariableMetaData(Blueprint, FinalName, nullptr, FBlueprintMetadata::MD_Tooltip);
		}
		else
		{
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Blueprint, FinalName, nullptr, FBlueprintMetadata::MD_Tooltip, Tooltip);
		}
	}
	if (bHasInstanceEditable)
	{
		FBlueprintEditorUtils::SetBlueprintOnlyEditableFlag(Blueprint, FinalName, !bInstanceEditable);
	}
	if (bHasReadOnly)
	{
		FBlueprintEditorUtils::SetBlueprintPropertyReadOnlyFlag(Blueprint, FinalName, bReadOnly);
	}
	if (bHasReplication)
	{
		if (Replication == TEXT("rep_notify") && !_BlueprintHandler::EnsureRepNotify(Blueprint, FinalName, Error))
		{
			return FUnrealMCPResult::Error(TEXT("RepNotifyInvalid"), Error);
		}
		_BlueprintHandler::SetMemberReplication(Blueprint, FinalName, Replication);
	}

	Variable = _BlueprintHandler::FindMemberVariable(Blueprint, FinalName);
	TSharedPtr<FJsonObject> Payload = Variable ? _BlueprintHandler::DescribeMemberVariable(Blueprint, *Variable) : MakeShared<FJsonObject>();
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetComponent(const TSharedPtr<FJsonObject>& Params) const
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

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (ComponentName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
	USCS_Node* Node = SCS->FindSCSNode(*ComponentName);
	if (!Node)
	{
		if (_BlueprintHandler::FindScsNodeInParents(Blueprint, *ComponentName) || _BlueprintHandler::FindNativeComponent(Blueprint, *ComponentName))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotEditable"), TEXT("Inherited components cannot be renamed or reparented"));
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("ComponentNotFound"),
			TEXT("component"),
			ComponentName,
			FString::Printf(TEXT("Component '%s' not found"), *ComponentName),
			_BlueprintHandler::ComponentNames(Blueprint));
	}

	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	const bool bHasAttach = Params->HasField(TEXT("attach_to"));
	const bool bHasSocket = Params->HasField(TEXT("socket"));
	const bool bHasCategory = Params->HasField(TEXT("category"));
	bool bMakeRootPresent = false;
	bool bMakeRoot = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("make_root"), bMakeRootPresent, bMakeRoot, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FString NewName;
	FString AttachTo;
	FString Socket;
	FString Category;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	if (bHasAttach && !Params->TryGetStringField(TEXT("attach_to"), AttachTo))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attach_to must be a string"));
	}
	if (bHasSocket && !Params->TryGetStringField(TEXT("socket"), Socket))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("socket must be a string"));
	}
	if (bHasCategory && !Params->TryGetStringField(TEXT("category"), Category))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("category must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	AttachTo = AttachTo.TrimStartAndEnd();
	Socket = Socket.TrimStartAndEnd();
	Category = Category.TrimStartAndEnd();
	if (NewName.IsEmpty() && AttachTo.IsEmpty() && !bHasSocket && !bMakeRoot && !bHasCategory)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name, attach_to, socket, make_root, or category is required"));
	}
	if (bHasNewName && NewName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is empty"));
	}
	if (bHasAttach && AttachTo.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("attach_to is empty"));
	}
	if (bMakeRoot && bHasAttach)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("make_root and attach_to cannot both be set"));
	}
	if (bMakeRoot && bHasSocket)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("make_root and socket cannot both be set"));
	}

	FString NameCode;
	if (!_BlueprintHandler::CheckComponentName(Blueprint, Node, NewName, NameCode, Error))
	{
		return FUnrealMCPResult::Error(NameCode, Error);
	}

	USCS_Node* ParentScs = nullptr;
	UActorComponent* NativeParent = nullptr;
	if (!AttachTo.IsEmpty())
	{
		if (!Node->ComponentClass || !Node->ComponentClass->IsChildOf(USceneComponent::StaticClass()) || Node == SCS->GetDefaultSceneRootNode())
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotMovable"), TEXT("This component cannot be reparented"));
		}
		if (AttachTo == ComponentName || (!NewName.IsEmpty() && AttachTo == NewName))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentCycle"), TEXT("A component cannot be attached to itself"));
		}
		ParentScs = SCS->FindSCSNode(*AttachTo);
		bool bParentInherited = false;
		if (!ParentScs)
		{
			ParentScs = _BlueprintHandler::FindScsNodeInParents(Blueprint, *AttachTo);
			bParentInherited = ParentScs != nullptr;
		}
		if (!ParentScs)
		{
			NativeParent = _BlueprintHandler::FindNativeComponent(Blueprint, *AttachTo);
		}
		if (!ParentScs && !NativeParent)
		{
			return FUnrealMCPUtils::NotFoundError(
				TEXT("ComponentNotFound"),
				TEXT("component"),
				AttachTo,
				FString::Printf(TEXT("Parent component '%s' not found"), *AttachTo),
				_BlueprintHandler::ComponentNames(Blueprint));
		}
		UClass* ParentClass = ParentScs ? ParentScs->ComponentClass : NativeParent->GetClass();
		if (!ParentClass || !ParentClass->IsChildOf(USceneComponent::StaticClass()))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotMovable"), TEXT("Parent component is not a scene component"));
		}
		if (ParentScs && !bParentInherited && (ParentScs == Node || _BlueprintHandler::IsScsDescendant(Node, ParentScs)))
		{
			return FUnrealMCPResult::Error(TEXT("ComponentCycle"), TEXT("A component cannot be attached to itself or one of its children"));
		}
	}
	if (bHasSocket && !Socket.IsEmpty())
	{
		USceneComponent* SocketParent = bHasAttach
			? _BlueprintHandler::ResolveParentScene(Blueprint, ParentScs, NativeParent)
			: Node->GetParentComponentTemplate(Blueprint);
		if (!SocketParent)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotMovable"), TEXT("This component has no parent scene component"));
		}
		if (!SocketParent->DoesSocketExist(FName(*Socket)))
		{
			TArray<FString> SocketNames;
			for (const FName& SocketName : SocketParent->GetAllSocketNames())
			{
				SocketNames.Add(SocketName.ToString());
			}
			return FUnrealMCPUtils::NotFoundError(
				TEXT("SocketNotFound"),
				TEXT("socket"),
				Socket,
				FString::Printf(TEXT("Socket '%s' was not found on '%s'"), *Socket, *SocketParent->GetName()),
				SocketNames);
		}
	}

	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (!NewName.IsEmpty() && NewName != Node->GetVariableName().ToString())
	{
		FBlueprintEditorUtils::RenameComponentMemberVariable(Blueprint, Node, *NewName);
	}
	if (!AttachTo.IsEmpty())
	{
		Blueprint->Modify();
		SCS->RemoveNode(Node, false);
		if (ParentScs && ParentScs->GetSCS() == SCS)
		{
			ParentScs->AddChildNode(Node);
		}
		else if (ParentScs)
		{
			SCS->AddNode(Node);
			Node->SetParent(ParentScs);
		}
		else if (const USceneComponent* NativeScene = Cast<USceneComponent>(NativeParent))
		{
			SCS->AddNode(Node);
			Node->SetParent(NativeScene);
		}
		SCS->ValidateSceneRootNodes();
		if (!bHasSocket)
		{
			Node->AttachToName = NAME_None;
		}
	}
	if (bMakeRoot)
	{
		FString RootCode;
		if (!_BlueprintHandler::MakeSceneRoot(Blueprint, Node, RootCode, Error))
		{
			return FUnrealMCPResult::Error(RootCode, Error);
		}
	}
	if (bHasSocket)
	{
		FString SocketCode;
		if (!_BlueprintHandler::SetAttachSocket(Blueprint, Node, Socket, SocketCode, Error))
		{
			return FUnrealMCPResult::Error(SocketCode, Error);
		}
	}
	if (bHasCategory)
	{
		FBlueprintEditorUtils::SetBlueprintVariableCategory(Blueprint, Node->GetVariableName(), nullptr, FText::FromString(Category), true);
	}

	USCS_Node* ParentNode = SCS->FindParentNode(Node);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::ComponentNodeToJson(Node, ParentNode, false);
	const bool bStructural = (!NewName.IsEmpty() && NewName != ComponentName) || !AttachTo.IsEmpty() || bMakeRoot;
	if (!bStructural)
	{
		return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, Payload);
	}
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetChildActor(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	if (_BlueprintHandler::IsActorBlueprint(Blueprint) && !_BlueprintHandler::HasGeneratedClass(Blueprint))
	{
		if (!_BlueprintHandler::CompileForActorClass(Blueprint, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CompileFailed"), Error);
		}
	}
	FString Code;
	bool bInherited = false;
	UObject* Target = ResolvePropertyTarget(Blueprint, Name, false, bInherited, Error, nullptr, &Code);
	UChildActorComponent* Child = _BlueprintHandler::AsChildActor(Target, Name, Code, Error);
	if (!Child)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("component"), Name);
	Payload->SetStringField(TEXT("class"), Child->GetChildActorClass() ? Child->GetChildActorClass()->GetPathName() : FString());
	if (AActor* Template = Child->GetChildActorTemplate())
	{
		TSharedPtr<FJsonObject> Values;
		if (!FUnrealMCPUtils::EditableObjectToJson(Template, Values, Error))
		{
			return _BlueprintHandler::FailProperty(Error, TEXT("InvalidRequest"));
		}
		Payload->SetObjectField(TEXT("values"), Values);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetChildActor(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	const bool bHasClass = Params->HasField(TEXT("class"));
	FString ClassName;
	if (bHasClass && !Params->TryGetStringField(TEXT("class"), ClassName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class must be a string"));
	}
	ClassName = ClassName.TrimStartAndEnd();
	const TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("values"));
	if (!bHasClass && !Values.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class or values is required"));
	}
	UClass* ChildClass = nullptr;
	if (!ClassName.IsEmpty())
	{
		ChildClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
		if (!_BlueprintHandler::IsPlaceableActor(ChildClass)
			|| ChildClass == Blueprint->GeneratedClass
			|| ChildClass == Blueprint->SkeletonGeneratedClass)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidClass"), Error.IsEmpty() ? FString::Printf(TEXT("'%s' is not a placeable Actor class"), *ClassName) : Error);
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
	FString Code;
	bool bInherited = false;
	UObject* Target = ResolvePropertyTarget(Blueprint, Name, true, bInherited, Error, nullptr, &Code);
	UChildActorComponent* Child = _BlueprintHandler::AsChildActor(Target, Name, Code, Error);
	if (!Child)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const bool bClassChange = bHasClass && Child->GetChildActorClass() != ChildClass;
	if (bClassChange)
	{
		Child->SetChildActorClass(ChildClass);
	}
	if (Values.IsValid())
	{
		AActor* Template = Child->GetChildActorTemplate();
		if (!Template)
		{
			return FUnrealMCPResult::Error(TEXT("ChildActorNotSupported"), TEXT("The child actor component has no template"));
		}
		if (!FUnrealMCPUtils::PatchEditableObjectProperties(Template, Values, Error, nullptr))
		{
			return _BlueprintHandler::FailProperty(Error, TEXT("SetPropertyFailed"));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("component"), Name);
	Payload->SetStringField(TEXT("class"), Child->GetChildActorClass() ? Child->GetChildActorClass()->GetPathName() : FString());
	if (bClassChange)
	{
		return FinishBlueprintWrite(Blueprint, Params, Payload);
	}
	return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetCollision(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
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
		return FUnrealMCPResult::Error(Source.Code == TEXT("InvalidRequest") ? TEXT("InvalidRequest") : Source.Code, Source.Error);
	}
	const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Source.Template);
	if (!Primitive)
	{
		return FUnrealMCPResult::Error(TEXT("CollisionNotSupported"), TEXT("The component is not a primitive"));
	}
	return FUnrealMCPResult::Ok(_BlueprintHandler::CollisionToJson(Primitive));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetCollision(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	const bool bProfile = Params.IsValid() && Params->HasField(TEXT("profile"));
	FString Profile;
	if (bProfile && !Params->TryGetStringField(TEXT("profile"), Profile))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("profile must be a string"));
	}
	const bool bEnabledField = Params.IsValid() && Params->HasField(TEXT("enabled"));
	FString EnabledName;
	ECollisionEnabled::Type Enabled = ECollisionEnabled::QueryAndPhysics;
	if (bEnabledField && (!Params->TryGetStringField(TEXT("enabled"), EnabledName) || !FUnrealMCPUtils::ParseCollisionEnabled(EnabledName, Enabled)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("enabled must be no_collision, query, physics, or query_and_physics"));
	}
	const TSharedPtr<FJsonObject> Responses = FUnrealMCPUtils::GetObjectParam(Params, TEXT("responses"));
	if (!bProfile && !bEnabledField && !Responses.IsValid())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("profile, enabled, or responses is required"));
	}
	TArray<TPair<ECollisionChannel, ECollisionResponse>> ParsedResponses;
	if (Responses.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Responses->Values)
		{
			ECollisionChannel Channel = ECC_Visibility;
			ECollisionResponse Response = ECR_Ignore;
			FString ResponseName;
			if (!FUnrealMCPUtils::ParseCollisionChannel(Field.Key, Channel) || !Field.Value.IsValid() || !Field.Value->TryGetString(ResponseName) || !FUnrealMCPUtils::ParseCollisionResponse(ResponseName, Response))
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("responses.%s is not a supported channel or response"), *Field.Key));
			}
			ParsedResponses.Emplace(Channel, Response);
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
	bool bInherited = false;
	FString Code;
	UObject* Target = ResolvePropertyTarget(Blueprint, Name, true, bInherited, Error, nullptr, &Code);
	UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Target);
	if (!Primitive)
	{
		if (!Target)
		{
			return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("ComponentNotFound") : Code, Error);
		}
		return FUnrealMCPResult::Error(TEXT("CollisionNotSupported"), TEXT("The component is not a primitive"));
	}
	Primitive->Modify();
	if (bProfile)
	{
		Primitive->SetCollisionProfileName(FName(*Profile));
	}
	if (bEnabledField)
	{
		Primitive->SetCollisionEnabled(Enabled);
	}
	for (const TPair<ECollisionChannel, ECollisionResponse>& Response : ParsedResponses)
	{
		Primitive->SetCollisionResponseToChannel(Response.Key, Response.Value);
	}
	return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, _BlueprintHandler::CollisionToJson(Primitive));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleGetSpline(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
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
	const USplineComponent* Spline = Cast<USplineComponent>(Source.Template);
	if (!Spline)
	{
		return FUnrealMCPResult::Error(TEXT("SplineNotFound"), TEXT("The component is not a spline"));
	}
	return FUnrealMCPResult::Ok(_BlueprintHandler::SplineToJson(Spline));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetSpline(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("component")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("component is required"));
	}
	const bool bHasPoints = Params.IsValid() && Params->HasField(TEXT("points"));
	bool bClosedPresent = false;
	bool bClosed = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("closed"), bClosedPresent, bClosed, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bHasPoints && !bClosedPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("points or closed is required"));
	}
	TArray<_BlueprintHandler::SplineEdit> Edits;
	if (bHasPoints)
	{
		FString Code;
		if (!_BlueprintHandler::ReadSplineEdits(Params, Edits, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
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
	bool bInherited = false;
	FString Code;
	UObject* Target = ResolvePropertyTarget(Blueprint, Name, true, bInherited, Error, nullptr, &Code);
	USplineComponent* Spline = Cast<USplineComponent>(Target);
	if (!Spline)
	{
		if (!Target)
		{
			return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("SplineNotFound") : Code, Error);
		}
		return FUnrealMCPResult::Error(TEXT("SplineNotFound"), TEXT("The component is not a spline"));
	}
	Spline->Modify();
	if (bHasPoints)
	{
		TArray<FVector> Locations;
		Locations.Reserve(Edits.Num());
		for (const _BlueprintHandler::SplineEdit& Edit : Edits)
		{
			Locations.Add(Edit.Location);
		}
		Spline->SetSplinePoints(Locations, ESplineCoordinateSpace::Local, false);
		for (int32 Index = 0; Index < Edits.Num(); ++Index)
		{
			Spline->SetSplinePointType(Index, Edits[Index].Type, false);
			Spline->SetTangentsAtSplinePoint(Index, Edits[Index].Arrive, Edits[Index].Leave, ESplineCoordinateSpace::Local, false);
		}
		Spline->UpdateSpline();
	}
	if (bClosedPresent)
	{
		Spline->SetClosedLoop(bClosed, true);
	}
	return _BlueprintHandler::FinishModifiedWrite(Blueprint, Params, _BlueprintHandler::SplineToJson(Spline));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListOverrides(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	int32 Offset = 0;
	int32 Limit = 100;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 100, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	static const TArray<FString> OverrideFields = {
		TEXT("name"),
		TEXT("class"),
		TEXT("category"),
		TEXT("as_event"),
		TEXT("parameters"),
		TEXT("returns"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), OverrideFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TSet<FName> ImplementedNames;
	_BlueprintHandler::CollectImplementedOverrideNames(Blueprint, ImplementedNames);
	TSet<FName> Listed;
	TArray<const UFunction*> Matched;
	auto Consider = [&](const UFunction* Function, const UClass* HiddenFrom)
	{
		if (!_BlueprintHandler::IsListableOverride(Function, HiddenFrom) || _BlueprintHandler::IsOverrideImplemented(Blueprint, Function, ImplementedNames))
		{
			return;
		}
		if (Listed.Contains(Function->GetFName()))
		{
			return;
		}
		Listed.Add(Function->GetFName());
		Matched.Add(Function);
	};

	if (UClass* ParentClass = _BlueprintHandler::OverrideParentClass(Blueprint))
	{
		for (TFieldIterator<UFunction> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			Consider(*It, ParentClass);
		}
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
				Consider(*It, nullptr);
			}
		}
	}

	Matched.Sort([](const UFunction& Left, const UFunction& Right)
	{
		return Left.GetName() < Right.GetName();
	});

	TArray<TSharedPtr<FJsonValue>> Overrides;
	const int32 End = Limit > 0 ? FMath::Min(Matched.Num(), Offset + Limit) : Matched.Num();
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Overrides.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeOverride(Blueprint, Matched[Index], &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("overrides"), Overrides);
	Payload->SetNumberField(TEXT("overrides_total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("count"), Overrides.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Matched.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddOverride(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	bool bImplemented = false;
	const UFunction* Function = _BlueprintHandler::FindOverrideCandidate(Blueprint, *Name, bImplemented);
	if (!Function)
	{
		if (bImplemented)
		{
			return FUnrealMCPResult::Error(TEXT("OverrideExists"), FString::Printf(TEXT("Override '%s' already exists"), *Name));
		}
		return FUnrealMCPResult::Error(TEXT("FunctionNotOverridable"), FString::Printf(TEXT("Function '%s' cannot be overridden"), *Name));
	}
	UClass* OverrideClass = Cast<UClass>(Function->GetOuter());
	if (!OverrideClass)
	{
		return FUnrealMCPResult::Error(TEXT("FunctionNotOverridable"), FString::Printf(TEXT("Function '%s' cannot be overridden"), *Name));
	}

	const bool bAsEvent = Blueprint->UbergraphPages.Num() > 0 && UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(Function);
	UEdGraph* EventGraph = nullptr;
	if (bAsEvent)
	{
		EventGraph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
		if (!EventGraph)
		{
			return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
		}
		if (!_BlueprintHandler::IsK2Schema(EventGraph))
		{
			return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Event graph is not a K2 graph"));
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
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bAsEvent)
	{
		FVector2D Location = EventGraph->GetGoodPlaceForNewNode();
		if (bHasX || bHasY)
		{
			Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
		}
		const FName EventName = Function->GetFName();
		UK2Node_Event* Event = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Event>(
			EventGraph,
			Location,
			EK2NewNodeFlags::None,
			[EventName, OverrideClass](UK2Node_Event* NewInstance)
			{
				NewInstance->EventReference.SetExternalMember(EventName, OverrideClass);
				NewInstance->bOverrideFunction = true;
			});
		if (!Event)
		{
			return FUnrealMCPResult::Error(TEXT("AddOverrideFailed"), FString::Printf(TEXT("Failed to add override '%s'"), *Name));
		}
		TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Event);
		Payload->SetStringField(TEXT("name"), Event->GetFunctionName().ToString());
		Payload->SetStringField(TEXT("kind"), TEXT("event"));
		Payload->SetStringField(TEXT("graph"), EventGraph->GetName());
		Payload->SetStringField(TEXT("class"), OverrideClass->GetPathName());
		return FinishBlueprintWrite(Blueprint, Params, Payload);
	}

	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, Function->GetFName(), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		return FUnrealMCPResult::Error(TEXT("AddOverrideFailed"), FString::Printf(TEXT("Failed to add override '%s'"), *Name));
	}
	Blueprint->Modify();
	FBlueprintEditorUtils::AddFunctionGraph(Blueprint, Graph, false, OverrideClass);
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeFunctionGraph(Graph, TEXT("function"));
	Payload->SetStringField(TEXT("class"), OverrideClass->GetPathName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListInterfaces(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TArray<TSharedPtr<FJsonValue>> Interfaces;
	for (const FBPInterfaceDescription& Description : Blueprint->ImplementedInterfaces)
	{
		if (Description.Interface)
		{
			Interfaces.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeInterface(Description.Interface, false, &Description.Graphs))));
		}
	}
	for (UClass* Class = Blueprint->ParentClass; Class; Class = Class->GetSuperClass())
	{
		for (const FImplementedInterface& Interface : Class->Interfaces)
		{
			if (Interface.Class)
			{
				Interfaces.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeInterface(Interface.Class, true, nullptr))));
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("interfaces"), Interfaces);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("interfaces"), Params);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddInterface(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!FBlueprintEditorUtils::DoesSupportImplementingInterfaces(Blueprint))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("This Blueprint cannot implement interfaces"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	UClass* InterfaceClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!InterfaceClass)
	{
		return FUnrealMCPResult::Error(TEXT("InterfaceNotFound"), Error);
	}
	if (!InterfaceClass->HasAnyClassFlags(CLASS_Interface) || InterfaceClass->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		return FUnrealMCPResult::Error(TEXT("CannotImplementInterface"), FString::Printf(TEXT("'%s' is not an interface"), *ClassName));
	}
	if (InterfaceClass->HasMetaData(FBlueprintMetadata::MD_CannotImplementInterfaceInBlueprint))
	{
		return FUnrealMCPResult::Error(TEXT("CannotImplementInterface"), FString::Printf(TEXT("'%s' cannot be implemented in a Blueprint"), *InterfaceClass->GetName()));
	}
	if (InterfaceClass == Blueprint->GeneratedClass || InterfaceClass == Blueprint->SkeletonGeneratedClass)
	{
		return FUnrealMCPResult::Error(TEXT("CannotImplementInterface"), TEXT("A Blueprint cannot implement itself"));
	}
	for (const FBPInterfaceDescription& Description : Blueprint->ImplementedInterfaces)
	{
		if (Description.Interface == InterfaceClass)
		{
			return FUnrealMCPResult::Error(TEXT("InterfaceAlreadyImplemented"), FString::Printf(TEXT("Interface '%s' is already implemented"), *InterfaceClass->GetName()));
		}
	}
	for (UClass* Class = Blueprint->ParentClass; Class; Class = Class->GetSuperClass())
	{
		if (_BlueprintHandler::ClassImplementsInterface(Class, InterfaceClass))
		{
			return FUnrealMCPResult::Error(TEXT("InterfaceAlreadyImplemented"), FString::Printf(TEXT("Interface '%s' is already implemented"), *InterfaceClass->GetName()));
		}
	}
	if (_BlueprintHandler::InterfaceFunctionConflicts(Blueprint, InterfaceClass))
	{
		return FUnrealMCPResult::Error(TEXT("CannotImplementInterface"), TEXT("An existing function conflicts with this interface"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FBlueprintEditorUtils::ImplementNewInterface(Blueprint, InterfaceClass->GetFName()))
	{
		return FUnrealMCPResult::Error(TEXT("CannotImplementInterface"), FString::Printf(TEXT("Failed to implement '%s'"), *InterfaceClass->GetName()));
	}

	const TArray<UEdGraph*>* Graphs = nullptr;
	for (const FBPInterfaceDescription& Description : Blueprint->ImplementedInterfaces)
	{
		if (Description.Interface == InterfaceClass)
		{
			Graphs = &Description.Graphs;
			break;
		}
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeInterface(InterfaceClass, false, Graphs));
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveInterface(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!FBlueprintEditorUtils::DoesSupportImplementingInterfaces(Blueprint))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("This Blueprint cannot implement interfaces"));
	}

	const FString ClassName = FUnrealMCPUtils::GetStringParam(Params, TEXT("class"));
	if (ClassName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("class is required"));
	}
	UClass* InterfaceClass = FUnrealMCPUtils::ResolveClass(ClassName, Error);
	if (!InterfaceClass)
	{
		return FUnrealMCPResult::Error(TEXT("InterfaceNotFound"), Error);
	}

	bool bImplemented = false;
	for (const FBPInterfaceDescription& Description : Blueprint->ImplementedInterfaces)
	{
		if (Description.Interface == InterfaceClass)
		{
			bImplemented = true;
			break;
		}
	}
	if (!bImplemented)
	{
		return FUnrealMCPResult::Error(TEXT("InterfaceNotImplemented"), FString::Printf(TEXT("Interface '%s' is not implemented by this Blueprint"), *InterfaceClass->GetName()));
	}

	bool bPreservePresent = false;
	bool bPreserve = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("preserve"), bPreservePresent, bPreserve, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FString RemovedName = InterfaceClass->GetName();
	const FString RemovedClass = InterfaceClass->GetPathName();
	FBlueprintEditorUtils::RemoveInterface(Blueprint, InterfaceClass->GetFName(), bPreserve);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), RemovedName);
	Payload->SetStringField(TEXT("class"), RemovedClass);
	Payload->SetBoolField(TEXT("preserve"), bPreserve);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListCallables(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	const FString NameFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class")).TrimStartAndEnd();
	int32 Offset = 0;
	int32 Limit = 1000;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 1000, 1000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	static const TArray<FString> CallableFields = {
		TEXT("name"),
		TEXT("class"),
		TEXT("spec"),
		TEXT("category"),
		TEXT("pure"),
		TEXT("const"),
		TEXT("static"),
		TEXT("inherited"),
		TEXT("parameters"),
		TEXT("returns"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), CallableFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	TSet<FString> Seen;
	TArray<const UFunction*> Matched;
	auto Consider = [&](const UFunction* Function)
	{
		if (!_BlueprintHandler::IsCallableFunction(Function))
		{
			return;
		}
		const UClass* Owner = Function->GetOwnerClass();
		const UClass* Authoritative = Owner ? Owner->GetAuthoritativeClass() : nullptr;
		if (!ClassFilter.IsEmpty())
		{
			const FString ClassPath = Authoritative ? Authoritative->GetPathName() : FString();
			const FString ClassName = Authoritative ? Authoritative->GetName() : FString();
			if (!ClassPath.Equals(ClassFilter, ESearchCase::IgnoreCase) && !ClassName.Equals(ClassFilter, ESearchCase::IgnoreCase))
			{
				return;
			}
		}
		if (!NameFilter.IsEmpty() && !Function->GetName().Contains(NameFilter, ESearchCase::IgnoreCase))
		{
			return;
		}
		const UClass* SelfClass = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass;
		const UClass* SelfAuthoritative = SelfClass ? SelfClass->GetAuthoritativeClass() : nullptr;
		const bool bSelf = Authoritative && SelfAuthoritative && Authoritative == SelfAuthoritative;
		const FString Spec = _BlueprintHandler::CallableSpec(Function, bSelf);
		if (Seen.Contains(Spec))
		{
			return;
		}
		Seen.Add(Spec);
		Matched.Add(Function);
	};

	if (UClass* Class = Blueprint->GeneratedClass ? Blueprint->GeneratedClass : Blueprint->SkeletonGeneratedClass)
	{
		for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			Consider(*It);
		}
	}
	for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
	{
		if (!Interface.Interface)
		{
			continue;
		}
		for (TFieldIterator<UFunction> It(Interface.Interface, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			Consider(*It);
		}
	}

	Matched.Sort([](const UFunction& Left, const UFunction& Right)
	{
		return Left.GetName() < Right.GetName();
	});

	TArray<TSharedPtr<FJsonValue>> Functions;
	const int32 End = Limit > 0 ? FMath::Min(Matched.Num(), Offset + Limit) : Matched.Num();
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Functions.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeCallable(Blueprint, Matched[Index], &Fields))));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("functions"), Functions);
	Payload->SetNumberField(TEXT("functions_total"), Matched.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("count"), Functions.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Matched.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListComponentEvents(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TMap<FName, UClass*> ComponentClasses;
	_BlueprintHandler::CollectComponentClasses(Blueprint, ComponentClasses);
	TArray<TSharedPtr<FJsonValue>> Events;
	for (const TPair<FName, UClass*>& Pair : ComponentClasses)
	{
		if (!Pair.Value)
		{
			continue;
		}
		for (TFieldIterator<FMulticastDelegateProperty> It(Pair.Value, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FMulticastDelegateProperty* Delegate = *It;
			if (!Delegate || !Delegate->HasAnyPropertyFlags(CPF_BlueprintAssignable) || !Delegate->SignatureFunction)
			{
				continue;
			}
			const UK2Node_ComponentBoundEvent* Bound = FKismetEditorUtilities::FindBoundEventForComponent(Blueprint, Delegate->GetFName(), Pair.Key);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("component"), Pair.Key.ToString());
			Json->SetStringField(TEXT("delegate"), Delegate->GetName());
			const UClass* Owner = Delegate->GetOwnerClass();
			Json->SetStringField(TEXT("class"), Owner ? Owner->GetPathName() : Pair.Value->GetPathName());
			TArray<TSharedPtr<FJsonValue>> Parameters;
			TArray<TSharedPtr<FJsonValue>> Returns;
			_BlueprintHandler::AppendFunctionParms(Delegate->SignatureFunction, Parameters, Returns);
			Json->SetArrayField(TEXT("parameters"), Parameters);
			Json->SetBoolField(TEXT("bound"), Bound != nullptr);
			Json->SetStringField(TEXT("guid"), Bound ? Bound->NodeGuid.ToString() : FString());
			Events.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("events"), Events);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("events"), Params);
	return FUnrealMCPResult::Ok(Payload);
}
